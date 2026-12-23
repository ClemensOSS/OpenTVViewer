#include "PlaceboRenderer.hpp"
#include "DmaBufPlaneBridge.hpp"

#include <QOpenGLContext>
#include <QLoggingCategory>
#include <QtGui/qopenglext.h>

#include <deque>
#include <cstring>

#include <EGL/egl.h>
#include <libplacebo/opengl.h>
#include <libplacebo/renderer.h>
#define PL_LIBAV_IMPLEMENTATION 0
#include <libplacebo/utils/libav.h>

extern "C"
{
#include <libavutil/pixdesc.h>
}

Q_LOGGING_CATEGORY(gpuVideoLog, "opentv.playback.video.gpu", QtWarningMsg)

class PlaceboRenderer::Impl
{
public:
	using GlGetError = GLenum (QOPENGLF_APIENTRYP)();
	GlGetError _getError {};
	bool _externalErrorLogged {};
	pl_log _log {};
	pl_opengl _gl {};
	pl_renderer _renderer {};
	pl_dispatch _bridgeDispatch {};
	AVBufferRef* _rejectedImportContext {};
	bool _bridgeLogged {};
	pl_tex _textures[4] {};
	PFNGLFENCESYNCPROC _fenceSync {};
	PFNGLCLIENTWAITSYNCPROC _clientWaitSync {};
	PFNGLDELETESYNCPROC _deleteSync {};
	struct PendingFrame
	{
		pl_frame source;
		GLsync fence;
		std::unique_ptr<DmaBufPlaneBridge> bridge;
	};
	std::deque<PendingFrame> _pendingFrames;

	void clearExternalErrors()
	{
		if (!_getError)
		{
			return;
		}
		// The context is shared with Qt/GStreamer. In particular, Qt's Wayland
		// decoration FBO can leave GL_INVALID_OPERATION behind. Consume errors
		// only on entry, so libplacebo still detects failures in our own work.
		for (auto error = _getError(); error != GL_NO_ERROR; error = _getError())
		{
			if (!_externalErrorLogged)
			{
				qCInfo(gpuVideoLog) << "Isolating pre-existing external OpenGL error"
					<< Qt::hex << error << "at the video rendering boundary";
				_externalErrorLogged = true;
			}
		}
	}

	void releaseCompletedFrames(bool finish = false)
	{
		if (finish)
		{
			pl_gpu_finish(_gl->gpu);
		}
		while (!_pendingFrames.empty())
		{
			auto& pending = _pendingFrames.front();
			if (!finish)
			{
				const auto status = _clientWaitSync(pending.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
				if (status == GL_TIMEOUT_EXPIRED)
				{
					break;
				}
				if (status == GL_WAIT_FAILED)
				{
					pl_gpu_finish(_gl->gpu);
					finish = true;
				}
			}
			_deleteSync(pending.fence);
			pl_unmap_avframe(_gl->gpu, &pending.source);
			_pendingFrames.pop_front();
		}
	}

	~Impl()
	{
		if (_gl)
		{
			clearExternalErrors();
			releaseCompletedFrames(true);
			pl_renderer_destroy(&_renderer);
			pl_dispatch_destroy(&_bridgeDispatch);
			for (auto& texture : _textures)
			{
				pl_tex_destroy(_gl->gpu, &texture);
			}
			pl_opengl_destroy(&_gl);
		}
		av_buffer_unref(&_rejectedImportContext);
		pl_log_destroy(&_log);
	}
};

PlaceboRenderer::PlaceboRenderer() : _impl(std::make_unique<Impl>())
{
}

PlaceboRenderer::~PlaceboRenderer() = default;

bool PlaceboRenderer::initialize(bool allowSoftware, GlResolver resolver, void *resolverContext)
{
	if (_impl->_renderer)
	{
		return true;
	}
	pl_log_params logging {};
	logging.log_level = PL_LOG_WARN;
	logging.log_cb = [](void *, pl_log_level, const char *message)
	{
		qCWarning(gpuVideoLog).noquote() << message;
	};
	_impl->_log = pl_log_create(PL_API_VER, &logging);
	pl_opengl_params parameters {};
	parameters.debug = qEnvironmentVariableIsSet("OPENTV_GPU_DEBUG");
	parameters.allow_software = allowSoftware;
	parameters.get_proc_addr = [](const char *name) -> pl_voidfunc_t
	{
		if (std::strncmp(name, "egl", 3) == 0)
		{
			return eglGetProcAddress(name);
		}
		if (auto *context = QOpenGLContext::currentContext())
		{
			if (const auto function = context->getProcAddress(name))
			{
				return function;
			}
		}
		return eglGetProcAddress(name);
	};
	parameters.egl_display = eglGetCurrentDisplay();
	parameters.get_proc_addr_ex = resolver;
	parameters.proc_ctx = resolverContext;
	parameters.egl_context = eglGetCurrentContext();
	const auto resolve = [&](const char *name)
	{
		return resolver ? resolver(resolverContext, name) : parameters.get_proc_addr(name);
	};
	_impl->_getError = reinterpret_cast<Impl::GlGetError>(resolve("glGetError"));
	_impl->clearExternalErrors();
	_impl->_gl = pl_opengl_create(_impl->_log, &parameters);
	if (!_impl->_gl)
	{
		return false;
	}
	if (auto* context = QOpenGLContext::currentContext())
	{
		qCInfo(gpuVideoLog) << "libplacebo Qt context" << context->format()
			<< "EGL" << parameters.egl_display
			<< "DMA-BUF imports" << bool(_impl->_gl->gpu->import_caps.tex & PL_HANDLE_DMA_BUF);
	}
	_impl->_renderer = pl_renderer_create(_impl->_log, _impl->_gl->gpu);
	_impl->_fenceSync = reinterpret_cast<PFNGLFENCESYNCPROC>(resolve("glFenceSync"));
	_impl->_clientWaitSync = reinterpret_cast<PFNGLCLIENTWAITSYNCPROC>(resolve("glClientWaitSync"));
	_impl->_deleteSync = reinterpret_cast<PFNGLDELETESYNCPROC>(resolve("glDeleteSync"));
	return _impl->_renderer != nullptr;
}

bool PlaceboRenderer::render(const AVFrame& frame, unsigned int framebuffer,
	int width, int height, double displayAspectRatio, bool toneMappingEnabled)
{
	if (!_impl->_renderer || width <= 0 || height <= 0
		|| frame.width <= 0 || frame.height <= 0
		|| !av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame.format)))
	{
		return false;
	}
	_impl->clearExternalErrors();
	_impl->releaseCompletedFrames();
	// Bound retained decoder surfaces even if the GPU falls behind.
	if (_impl->_pendingFrames.size() >= 3)
	{
		_impl->releaseCompletedFrames(true);
	}
	pl_frame source {};
	pl_avframe_params mapping {};
	mapping.frame = &frame;
	mapping.tex = _impl->_textures;
	std::unique_ptr<DmaBufPlaneBridge> bridge;
	const auto hardware = frame.format == AV_PIX_FMT_VAAPI;
	if (hardware && !frame.hw_frames_ctx)
	{
		return false;
	}
	const auto directImportRejected = hardware && _impl->_rejectedImportContext
		&& _impl->_rejectedImportContext->data == frame.hw_frames_ctx->data;
	if (directImportRejected
		|| !pl_map_avframe_ex(_impl->_gl->gpu, &source, &mapping))
	{
		if (!hardware)
		{
			return false;
		}
		if (!directImportRejected)
		{
			// Retry native import for a new decoder pool/device or pixel format.
			av_buffer_unref(&_impl->_rejectedImportContext);
			_impl->_rejectedImportContext = av_buffer_ref(frame.hw_frames_ctx);
			_impl->_bridgeLogged = false;
		}
		if (!_impl->_bridgeDispatch)
		{
			_impl->_bridgeDispatch = pl_dispatch_create(_impl->_log, _impl->_gl->gpu);
		}
		bridge = std::make_unique<DmaBufPlaneBridge>(_impl->_gl->gpu);
		if (!_impl->_bridgeDispatch || !bridge->map(frame, _impl->_bridgeDispatch, source))
		{
			return false;
		}
		if (!_impl->_bridgeLogged)
		{
			_impl->_bridgeLogged = true;
			qCInfo(gpuVideoLog) << "Using lossless packed DMA-BUF plane bridge (no CPU download)";
		}
	}
	pl_opengl_wrap_params wrapping {};
	wrapping.framebuffer = framebuffer;
	wrapping.width = width;
	wrapping.height = height;
	auto targetTexture = pl_opengl_wrap(_impl->_gl->gpu, &wrapping);
	if (!targetTexture)
	{
		if (bridge)
		{
			pl_gpu_finish(_impl->_gl->gpu);
		}
		pl_unmap_avframe(_impl->_gl->gpu, &source);
		return false;
	}
	pl_frame target {};
	target.num_planes = 1;
	target.planes[0].texture = targetTexture;
	target.planes[0].components = 4;
	for (int component = 0; component < 4; ++component)
	{
		target.planes[0].component_mapping[component] = component;
	}
	target.repr = pl_color_repr_rgb;
	target.color = pl_color_space_srgb;
	const auto aspect = displayAspectRatio > 0 ? displayAspectRatio
		: static_cast<double>(frame.width) / frame.height;
	const auto outputWidth = std::min(static_cast<double>(width), height * aspect);
	const auto outputHeight = outputWidth / aspect;
	target.crop = {static_cast<float>((width - outputWidth) / 2),
		static_cast<float>((height - outputHeight) / 2),
		static_cast<float>((width + outputWidth) / 2),
		static_cast<float>((height + outputHeight) / 2)};
	const auto success = renderMappedFrame(source, target, toneMappingEnabled);
	// Keep mapped frames alive until their GPU work completes, including across
	// decoder restarts. Poll fences on subsequent frames instead of stalling each draw.
	pl_gpu_flush(_impl->_gl->gpu);
	const auto fence = _impl->_fenceSync && _impl->_clientWaitSync && _impl->_deleteSync
		? _impl->_fenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0) : nullptr;
	if (fence)
	{
		_impl->_pendingFrames.push_back({source, fence, std::move(bridge)});
	}
	else
	{
		pl_gpu_finish(_impl->_gl->gpu);
		pl_unmap_avframe(_impl->_gl->gpu, &source);
	}
	pl_tex_destroy(_impl->_gl->gpu, &targetTexture);
	return success;
}

bool PlaceboRenderer::renderTextures(std::span<const OpenGlVideoTexture> inputTextures,
	const OpenGlVideoTexture& outputTexture, const AVFrame& metadata, bool toneMappingEnabled)
{
	if (!_impl->_renderer || metadata.width <= 0 || metadata.height <= 0
		|| inputTextures.empty() || inputTextures.size() > PL_MAX_PLANES)
	{
		return false;
	}
	_impl->clearExternalErrors();
	pl_frame source {};
	pl_frame_from_avframe(&source, &metadata);
	if (source.num_planes != static_cast<int>(inputTextures.size()))
	{
		return false;
	}
	pl_opengl_wrap_params wrapping {};
	wrapping.target = GL_TEXTURE_2D;
	bool mapped = true;
	for (std::size_t index = 0; index < inputTextures.size(); ++index)
	{
		const auto& texture = inputTextures[index];
		wrapping.texture = texture.texture;
		wrapping.iformat = texture.internalFormat;
		wrapping.width = texture.width;
		wrapping.height = texture.height;
		source.planes[index].texture = pl_opengl_wrap(_impl->_gl->gpu, &wrapping);
		mapped = mapped && source.planes[index].texture;
	}
	wrapping.texture = outputTexture.texture;
	wrapping.iformat = outputTexture.internalFormat;
	wrapping.width = outputTexture.width;
	wrapping.height = outputTexture.height;
	auto output = pl_opengl_wrap(_impl->_gl->gpu, &wrapping);
	bool success = false;
	if (mapped && output)
	{
		const auto *descriptor = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(metadata.format));
		source.repr.bits.sample_depth = source.planes[0].texture->params.format->component_depth[0];
		source.repr.bits.bit_shift = descriptor->comp[0].shift;
		pl_frame target {};
		target.num_planes = 1;
		target.planes[0].texture = output;
		target.planes[0].components = 4;
		for (int component = 0; component < 4; ++component)
		{
			target.planes[0].component_mapping[component] = component;
		}
		target.repr = pl_color_repr_rgb;
		target.color = pl_color_space_srgb;
		target.crop = source.crop;
		success = renderMappedFrame(source, target, toneMappingEnabled);
	}
	// The caller owns both textures. Complete writes before GStreamer publishes
	// its cross-context synchronization point and releases the input buffer.
	pl_gpu_finish(_impl->_gl->gpu);
	for (int index = 0; index < source.num_planes; ++index)
	{
		pl_tex_destroy(_impl->_gl->gpu, &source.planes[index].texture);
	}
	pl_tex_destroy(_impl->_gl->gpu, &output);
	return success;
}

bool PlaceboRenderer::renderMappedFrame(const pl_frame& source, pl_frame& target,
	bool toneMappingEnabled)
{
	auto colorMapping = pl_color_map_default_params;
	// Clipping provides an SDR comparison without misinterpreting PQ/HLG
	// samples as SDR or disabling the required gamut/transfer conversion.
	colorMapping.tone_mapping_function = toneMappingEnabled
		? &pl_tone_map_spline : &pl_tone_map_clip;
	auto parameters = pl_render_default_params;
	// Use stream metadata consistently from the first frame. The default
	// preset's GPU peak detection can produce a black initial HDR frame on
	// NVIDIA and would make the on/off comparison depend on frame history.
	parameters.peak_detect_params = nullptr;
	parameters.color_map_params = &colorMapping;
	return pl_render_image(_impl->_renderer, &source, &target,
		&parameters);
}
