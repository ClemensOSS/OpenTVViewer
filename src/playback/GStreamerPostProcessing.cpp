#include "GStreamerPostProcessing.hpp"
#include "PlaceboRenderer.hpp"

#include <gst/gl/gl.h>
#include <gst/gl/gstglfuncs.h>
#include <array>

extern "C"
{
#include <libavutil/frame.h>
#include <libavutil/mastering_display_metadata.h>
}

// GObject allocates instances without invoking C++ constructors.
struct OpenTvPostProcessing
{
	GstGLFilter parent;
	PlaceboRenderer *_renderer;
	const std::atomic_bool *_toneMappingEnabled;
};

struct OpenTvPostProcessingClass
{
	GstGLFilterClass parent;
};

G_DEFINE_TYPE(OpenTvPostProcessing, open_tv_post_processing, GST_TYPE_GL_FILTER)

namespace
{
	constexpr auto inputCaps = "video/x-raw(memory:GLMemory),"
		"format=(string){RGBA,RGBA64_LE,RGBx,NV12,P010_10LE,I420,I420_10LE,Y444,Y444_10LE},texture-target=2D";

	GstCaps *transformCaps(GstGLFilter *, GstPadDirection direction,
		GstCaps *caps, GstCaps *)
	{
		auto *result = gst_caps_copy(caps);
		for (guint index = 0; index < gst_caps_get_size(result); ++index)
		{
			auto *structure = gst_caps_get_structure(result, index);
			gst_structure_remove_fields(structure, "colorimetry", "chroma-site",
				"mastering-display-info", "content-light-level", nullptr);
			if (direction == GST_PAD_SINK)
			{
				gst_structure_set(structure, "format", G_TYPE_STRING, "RGBA",
					"colorimetry", G_TYPE_STRING, "sRGB", nullptr);
			}
			else
			{
				auto *supported = gst_caps_from_string(inputCaps);
				gst_structure_set_value(structure, "format",
					gst_structure_get_value(gst_caps_get_structure(supported, 0), "format"));
				gst_caps_unref(supported);
			}
		}
		return result;
	}

	gboolean startGl(GstGLBaseFilter *base)
	{
		auto *parent = GST_GL_BASE_FILTER_CLASS(open_tv_post_processing_parent_class);
		if (parent->gl_start && !parent->gl_start(base))
		{
			return FALSE;
		}
		auto *self = reinterpret_cast<OpenTvPostProcessing *>(base);
		self->_renderer = new PlaceboRenderer;
		return TRUE;
	}

	void stopGl(GstGLBaseFilter *base)
	{
		auto *self = reinterpret_cast<OpenTvPostProcessing *>(base);
		delete self->_renderer;
		self->_renderer = nullptr;
		auto *parent = GST_GL_BASE_FILTER_CLASS(open_tv_post_processing_parent_class);
		if (parent->gl_stop)
		{
			parent->gl_stop(base);
		}
	}

	AVPixelFormat pixelFormat(GstVideoFormat format)
	{
		switch (format)
		{
		case GST_VIDEO_FORMAT_RGBA: return AV_PIX_FMT_RGBA;
		case GST_VIDEO_FORMAT_RGBA64_LE: return AV_PIX_FMT_RGBA64LE;
		case GST_VIDEO_FORMAT_RGBx: return AV_PIX_FMT_RGB0;
		case GST_VIDEO_FORMAT_NV12: return AV_PIX_FMT_NV12;
		case GST_VIDEO_FORMAT_P010_10LE: return AV_PIX_FMT_P010LE;
		case GST_VIDEO_FORMAT_I420: return AV_PIX_FMT_YUV420P;
		case GST_VIDEO_FORMAT_I420_10LE: return AV_PIX_FMT_YUV420P10LE;
		case GST_VIDEO_FORMAT_Y444: return AV_PIX_FMT_YUV444P;
		case GST_VIDEO_FORMAT_Y444_10LE: return AV_PIX_FMT_YUV444P10LE;
		default: return AV_PIX_FMT_NONE;
		}
	}

	OpenGlVideoTexture videoTexture(GstGLMemory *memory)
	{
		auto format = static_cast<int>(gst_gl_memory_get_texture_format(memory));
		switch (format)
		{
		case GL_RED: format = GL_R8; break;
		case GL_RG: format = GL_RG8; break;
		case GL_RGBA: format = GL_RGBA8; break;
		default: break;
		}
		return {gst_gl_memory_get_texture_id(memory), gst_gl_memory_get_texture_width(memory),
			gst_gl_memory_get_texture_height(memory), format};
	}

	struct RenderFrame
	{
		OpenTvPostProcessing* processing;
		std::span<const OpenGlVideoTexture> inputs;
		OpenGlVideoTexture output;
		const AVFrame* metadata;
	};

	gboolean renderGl(gpointer userData)
	{
		const auto& frame = *static_cast<const RenderFrame*>(userData);
		auto* self = frame.processing;
		auto* filter = GST_GL_FILTER(self);
		const auto resolve = [](void* context, const char* name) -> PlaceboRenderer::GlFunction
		{
			return reinterpret_cast<PlaceboRenderer::GlFunction>(
				gst_gl_context_get_proc_address(static_cast<GstGLContext*>(context), name));
		};
		// GLES capability queries and texture wrapping need a complete read FBO.
		// Initialize lazily, with GStreamer's actual output attached, rather than
		// during gl_start where a surfaceless context has no default framebuffer.
		const auto ready = self->_renderer && self->_renderer->initialize(
			g_getenv("OPENTV_GPU_ALLOW_SOFTWARE") != nullptr,
			resolve, GST_GL_BASE_FILTER(filter)->context);
		const auto success = ready && self->_renderer->renderTextures(frame.inputs,
			frame.output, *frame.metadata, self->_toneMappingEnabled->load());
		gst_gl_framebuffer_bind(filter->fbo);
		return success;
	}

	gboolean renderBuffers(GstGLFilter *filter, GstBuffer *input, GstBuffer *output)
	{
		auto *self = reinterpret_cast<OpenTvPostProcessing *>(filter);
		AVFrame metadata {};
		metadata.format = pixelFormat(GST_VIDEO_INFO_FORMAT(&filter->in_info));
		if (metadata.format == AV_PIX_FMT_NONE)
		{
			return FALSE;
		}
		metadata.width = GST_VIDEO_INFO_WIDTH(&filter->in_info);
		metadata.height = GST_VIDEO_INFO_HEIGHT(&filter->in_info);
		metadata.color_range = filter->in_info.colorimetry.range == GST_VIDEO_COLOR_RANGE_16_235
			? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
		metadata.colorspace = static_cast<AVColorSpace>(
			gst_video_color_matrix_to_iso(filter->in_info.colorimetry.matrix));
		switch (filter->in_info.chroma_site)
		{
		case GST_VIDEO_CHROMA_SITE_NONE: metadata.chroma_location = AVCHROMA_LOC_CENTER; break;
		case GST_VIDEO_CHROMA_SITE_H_COSITED: metadata.chroma_location = AVCHROMA_LOC_LEFT; break;
		case GST_VIDEO_CHROMA_SITE_COSITED: metadata.chroma_location = AVCHROMA_LOC_TOPLEFT; break;
		default: metadata.chroma_location = AVCHROMA_LOC_UNSPECIFIED; break;
		}
		metadata.color_primaries = static_cast<AVColorPrimaries>(
			gst_video_color_primaries_to_iso(filter->in_info.colorimetry.primaries));
		metadata.color_trc = static_cast<AVColorTransferCharacteristic>(
			gst_video_transfer_function_to_iso(filter->in_info.colorimetry.transfer));
		GstVideoMasteringDisplayInfo mastering {};
		auto *caps = GST_GL_BASE_FILTER(filter)->in_caps;
		if (gst_video_mastering_display_info_from_caps(&mastering, caps))
		{
			auto *hdr = av_mastering_display_metadata_create_side_data(&metadata);
			if (hdr)
			{
				for (int index = 0; index < 3; ++index)
				{
					hdr->display_primaries[index][0] = {mastering.display_primaries[index].x, 50000};
					hdr->display_primaries[index][1] = {mastering.display_primaries[index].y, 50000};
				}
				hdr->white_point[0] = {mastering.white_point.x, 50000};
				hdr->white_point[1] = {mastering.white_point.y, 50000};
				hdr->max_luminance = {static_cast<int>(mastering.max_display_mastering_luminance), 10000};
				hdr->min_luminance = {static_cast<int>(mastering.min_display_mastering_luminance), 10000};
				hdr->has_primaries = 1;
				hdr->has_luminance = 1;
			}
		}
		GstVideoContentLightLevel light {};
		if (gst_video_content_light_level_from_caps(&light, caps))
		{
			auto *hdr = av_content_light_metadata_create_side_data(&metadata);
			if (hdr)
			{
				hdr->MaxCLL = light.max_content_light_level;
				hdr->MaxFALL = light.max_frame_average_light_level;
			}
		}
		GstVideoFrame source {};
		GstVideoFrame target {};
		bool success = false;
		if (gst_video_frame_map(&source, &filter->in_info, input,
			static_cast<GstMapFlags>(GST_MAP_READ | GST_MAP_GL)))
		{
			if (gst_video_frame_map(&target, &filter->out_info, output,
				static_cast<GstMapFlags>(GST_MAP_WRITE | GST_MAP_GL)))
			{
				std::array<OpenGlVideoTexture, GST_VIDEO_MAX_PLANES> textures {};
				const auto planes = GST_VIDEO_INFO_N_PLANES(&filter->in_info);
				bool valid = gst_is_gl_memory(target.map[0].memory);
				for (guint index = 0; index < planes; ++index)
				{
					if (!gst_is_gl_memory(source.map[index].memory))
					{
						valid = false;
						break;
					}
					textures[index] = videoTexture(GST_GL_MEMORY_CAST(source.map[index].memory));
				}
				if (valid)
				{
					auto* outputMemory = GST_GL_MEMORY_CAST(target.map[0].memory);
					RenderFrame frame {self, std::span(textures.data(), planes),
						videoTexture(outputMemory), &metadata};
					success = gst_gl_framebuffer_draw_to_texture(filter->fbo,
						outputMemory, renderGl, &frame);
				}
				gst_video_frame_unmap(&target);
			}
			gst_video_frame_unmap(&source);
		}
		av_frame_unref(&metadata);
		return success;
	}

}

static void open_tv_post_processing_class_init(OpenTvPostProcessingClass *type)
{
	auto *element = GST_ELEMENT_CLASS(type);
	gst_element_class_set_static_metadata(element, "OpenTV shared GPU colour processing",
		"Filter/Effect/Video", "libplacebo HDR-to-SDR colour processing", "OpenTVViewer contributors");
	for (const auto direction : {GST_PAD_SINK, GST_PAD_SRC})
	{
		auto *caps = gst_caps_from_string(direction == GST_PAD_SINK
			? inputCaps
			: "video/x-raw(memory:GLMemory),format=RGBA,texture-target=2D,colorimetry=sRGB");
		auto *pad = gst_pad_template_new(direction == GST_PAD_SINK ? "sink" : "src",
			direction, GST_PAD_ALWAYS, caps);
		gst_element_class_add_pad_template(element, pad);
		gst_caps_unref(caps);
	}
	auto *base = GST_GL_BASE_FILTER_CLASS(type);
	base->supported_gl_api = static_cast<GstGLAPI>(
		GST_GL_API_OPENGL | GST_GL_API_OPENGL3 | GST_GL_API_GLES2);
	base->gl_start = startGl;
	base->gl_stop = stopGl;
	auto *filter = GST_GL_FILTER_CLASS(type);
	filter->transform_internal_caps = transformCaps;
	filter->filter = renderBuffers;
}

static void open_tv_post_processing_init(OpenTvPostProcessing *)
{
}

GstElement *createGStreamerPostProcessing(const std::atomic_bool& toneMappingEnabled)
{
	auto *self = reinterpret_cast<OpenTvPostProcessing *>(
		g_object_new(open_tv_post_processing_get_type(), nullptr));
	// The backend stops and releases the pipeline before destroying this setting.
	self->_toneMappingEnabled = &toneMappingEnabled;
	return GST_ELEMENT(self);
}
