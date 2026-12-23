#include "DmaBufPlaneBridge.hpp"

#include <libplacebo/shaders/custom.h>
#define PL_LIBAV_IMPLEMENTATION 0
#include <libplacebo/utils/libav.h>

extern "C"
{
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_drm.h>
}

#include <cstdint>
#include <limits>

namespace
{
	constexpr std::uint32_t drmFourcc(char first, char second, char third, char fourth)
	{
		return static_cast<std::uint32_t>(first)
			| (static_cast<std::uint32_t>(second) << 8)
			| (static_cast<std::uint32_t>(third) << 16)
			| (static_cast<std::uint32_t>(fourth) << 24);
	}

	// ARGB8888 exposes the original little-endian bytes as BGRA. Round sampled
	// bytes before assembling P010: normalized 8-bit sampling is not precise
	// enough on every driver to preserve all 16 output bits without this step.
	constexpr const char* p010LumaShader = R"glsl(
		ivec2 position = ivec2(gl_FragCoord.xy);
		vec4 bytes = round(texelFetch(packedPlane,
			ivec2(position.x / 2, position.y), 0).bgra * 255.0);
		vec2 sampleBytes = position.x % 2 == 0 ? bytes.xy : bytes.zw;
		color = vec4(dot(sampleBytes, vec2(1.0, 256.0)) / 65535.0, 0.0, 0.0, 1.0);
	)glsl";
	constexpr const char* p010ChromaShader = R"glsl(
		vec4 bytes = round(texelFetch(packedPlane,
			ivec2(gl_FragCoord.xy), 0).bgra * 255.0);
		color = vec4(dot(bytes.xy, vec2(1.0, 256.0)) / 65535.0,
			dot(bytes.zw, vec2(1.0, 256.0)) / 65535.0, 0.0, 1.0);
	)glsl";
	constexpr const char* nv12LumaShader = R"glsl(
		ivec2 position = ivec2(gl_FragCoord.xy);
		vec4 bytes = texelFetch(packedPlane,
			ivec2(position.x / 4, position.y), 0).bgra;
		color = vec4(bytes[position.x % 4], 0.0, 0.0, 1.0);
	)glsl";
	constexpr const char* nv12ChromaShader = R"glsl(
		ivec2 position = ivec2(gl_FragCoord.xy);
		vec4 bytes = texelFetch(packedPlane,
			ivec2(position.x / 2, position.y), 0).bgra;
		color = vec4(position.x % 2 == 0 ? bytes.xy : bytes.zw, 0.0, 1.0);
	)glsl";
}

DmaBufPlaneBridge::DmaBufPlaneBridge(pl_gpu gpu) : _gpu(gpu)
{
}

DmaBufPlaneBridge::~DmaBufPlaneBridge()
{
	for (auto& texture : _planes)
	{
		pl_tex_destroy(_gpu, &texture);
	}
	for (auto& texture : _packed)
	{
		pl_tex_destroy(_gpu, &texture);
	}
	av_frame_free(&_exported);
}

bool DmaBufPlaneBridge::map(const AVFrame& input, pl_dispatch dispatch, pl_frame& output)
{
	if (_exported || !_gpu || !dispatch || input.format != AV_PIX_FMT_VAAPI
		|| !input.hw_frames_ctx || !(_gpu->import_caps.tex & PL_HANDLE_DMA_BUF)
		|| input.width <= 0 || input.height <= 0 || input.width % 2 || input.height % 2
		|| static_cast<std::uint32_t>(input.width) > _gpu->limits.max_tex_2d_dim
		|| static_cast<std::uint32_t>(input.height) > _gpu->limits.max_tex_2d_dim)
	{
		return false;
	}
	const auto* context = reinterpret_cast<const AVHWFramesContext*>(input.hw_frames_ctx->data);
	const bool tenBit = context->sw_format == AV_PIX_FMT_P010LE;
	if (!tenBit && context->sw_format != AV_PIX_FMT_NV12)
	{
		return false;
	}
	_exported = av_frame_alloc();
	if (!_exported)
	{
		return false;
	}
	_exported->format = AV_PIX_FMT_DRM_PRIME;
	if (av_hwframe_map(_exported, &input, AV_HWFRAME_MAP_READ | AV_HWFRAME_MAP_DIRECT) < 0)
	{
		return false;
	}
	const auto* drm = reinterpret_cast<const AVDRMFrameDescriptor*>(_exported->data[0]);
	if (!drm || drm->nb_layers != 2 || drm->nb_objects <= 0 || drm->nb_objects > AV_DRM_MAX_PLANES)
	{
		return false;
	}
	const auto packedFormat = pl_find_fourcc(_gpu, drmFourcc('A', 'R', '2', '4'));
	if (!packedFormat || !(packedFormat->caps & PL_FMT_CAP_SAMPLEABLE))
	{
		return false;
	}
	// Allocate both planes before submitting work, so a failed import never
	// leaves a partially dispatched frame depending on decoder-owned memory.
	for (int index = 0; index < 2; ++index)
	{
		const auto& layer = drm->layers[index];
		const auto expectedFormat = tenBit
			? (index == 0 ? drmFourcc('R', '1', '6', ' ') : drmFourcc('G', 'R', '3', '2'))
			: (index == 0 ? drmFourcc('R', '8', ' ', ' ') : drmFourcc('G', 'R', '8', '8'));
		if (layer.nb_planes != 1 || layer.format != expectedFormat)
		{
			return false;
		}
		const auto& plane = layer.planes[0];
		if (plane.object_index < 0 || plane.object_index >= drm->nb_objects)
		{
			return false;
		}
		const auto& object = drm->objects[plane.object_index];
		// Only explicitly linear memory may be reinterpreted: a tiled or unknown
		// modifier can use different addressing for RGB and YUV.
		if (object.format_modifier != 0 || object.fd < 0 || plane.offset < 0
			|| plane.pitch <= 0 || plane.pitch % 4
			|| plane.pitch > std::numeric_limits<int>::max()
			|| plane.pitch / 4 > _gpu->limits.max_tex_2d_dim)
		{
			return false;
		}
		const int width = index == 0 ? input.width : input.width / 2;
		const int height = index == 0 ? input.height : input.height / 2;
		const int components = index == 0 ? 1 : 2;
		const auto rowBytes = static_cast<std::size_t>(width) * components * (tenBit ? 2 : 1);
		const auto pitch = static_cast<std::size_t>(plane.pitch);
		const auto offset = static_cast<std::size_t>(plane.offset);
		if (pitch < rowBytes || offset > object.size
			|| static_cast<std::size_t>(height) > (object.size - offset) / pitch)
		{
			return false;
		}
		pl_tex_params packed {};
		// Include row padding in the import width; NVIDIA otherwise reads rows
		// incorrectly for these reinterpreted planes. The unpack pass crops it.
		packed.w = static_cast<int>(pitch / 4);
		packed.h = height;
		packed.format = packedFormat;
		packed.sampleable = true;
		packed.import_handle = PL_HANDLE_DMA_BUF;
		packed.shared_mem.handle.fd = object.fd;
		packed.shared_mem.size = object.size;
		packed.shared_mem.offset = offset;
		packed.shared_mem.stride_w = pitch;
		packed.shared_mem.drm_format_mod = object.format_modifier;
		_packed[index] = pl_tex_create(_gpu, &packed);
		if (!_packed[index])
		{
			return false;
		}
		pl_tex_params unpacked {};
		unpacked.w = width;
		unpacked.h = height;
		unpacked.format = pl_find_fmt(_gpu, PL_FMT_UNORM, components, tenBit ? 16 : 8, tenBit ? 16 : 8,
			static_cast<pl_fmt_caps>(PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_RENDERABLE));
		unpacked.sampleable = true;
		unpacked.renderable = true;
		if (!unpacked.format)
		{
			return false;
		}
		_planes[index] = pl_tex_create(_gpu, &unpacked);
		if (!_planes[index])
		{
			return false;
		}
	}
	for (int index = 0; index < 2; ++index)
	{
		pl_shader_desc texture {};
		texture.desc.name = "packedPlane";
		texture.desc.type = PL_DESC_SAMPLED_TEX;
		texture.binding.object = _packed[index];
		pl_custom_shader shader {};
		shader.output = PL_SHADER_SIG_COLOR;
		shader.descriptors = &texture;
		shader.num_descriptors = 1;
		shader.description = "Lossless cross-GPU YUV plane unpack";
		shader.body = tenBit
			? (index == 0 ? p010LumaShader : p010ChromaShader)
			: (index == 0 ? nv12LumaShader : nv12ChromaShader);
		auto pass = pl_dispatch_begin(dispatch);
		if (!pl_shader_custom(pass, &shader))
		{
			pl_dispatch_abort(dispatch, &pass);
			pl_gpu_finish(_gpu);
			return false;
		}
		pl_dispatch_params run {};
		run.shader = &pass;
		run.target = _planes[index];
		if (!pl_dispatch_finish(dispatch, &run))
		{
			pl_gpu_finish(_gpu);
			return false;
		}
	}
	// The exported frame retains the source's buffers and side data.
	pl_frame_from_avframe(&output, &input);
	output.repr.bits.sample_depth = tenBit ? 16 : 8;
	output.repr.bits.bit_shift = tenBit ? 6 : 0;
	for (int index = 0; index < 2; ++index)
	{
		output.planes[index].texture = _planes[index];
	}
	return true;
}
