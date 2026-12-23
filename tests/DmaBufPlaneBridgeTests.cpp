#include "DmaBufPlaneBridge.hpp"
#include "PlaceboRenderer.hpp"

#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QSurfaceFormat>
#include <EGL/egl.h>
#include <libplacebo/opengl.h>

extern "C"
{
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
}

#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <vector>

namespace
{
	struct TestGpu final
	{
		QOpenGLContext _context;
		QOffscreenSurface _surface;
		pl_log _log {};
		pl_opengl _gl {};
		pl_dispatch _dispatch {};
		AVBufferRef* _device {};

		bool initialize()
		{
			if (qEnvironmentVariableIsSet("OPENTV_TEST_DESKTOP_GL"))
			{
				QSurfaceFormat format;
				format.setRenderableType(QSurfaceFormat::OpenGL);
				format.setVersion(3, 3);
				format.setProfile(QSurfaceFormat::CoreProfile);
				_context.setFormat(format);
			}
			if (!_context.create())
			{
				return false;
			}
			_surface.setFormat(_context.format());
			_surface.create();
			if (!_context.makeCurrent(&_surface))
			{
				return false;
			}
			qInfo("OpenGL version: %s, GLES: %d, EGL image storage: %d, external image: %d",
				_context.functions()->glGetString(GL_VERSION), _context.isOpenGLES(),
				_context.hasExtension("GL_EXT_EGL_image_storage"),
				_context.hasExtension("GL_OES_EGL_image_external"));
			const auto importDisplay = eglGetCurrentDisplay();
			if (importDisplay == EGL_NO_DISPLAY)
			{
				return false;
			}
			qInfo("Import display vendor: %s", eglQueryString(importDisplay, EGL_VENDOR));
			pl_log_params logging {};
			logging.log_level = PL_LOG_WARN;
			logging.log_cb = [](void*, pl_log_level, const char* message)
			{
				qWarning("%s", message);
			};
			_log = pl_log_create(PL_API_VER, &logging);
			pl_opengl_params parameters {};
			parameters.egl_display = importDisplay;
			parameters.egl_context = eglGetCurrentContext();
			parameters.get_proc_addr = [](const char* name) -> pl_voidfunc_t
			{
				if (std::strncmp(name, "egl", 3) == 0)
				{
					return eglGetProcAddress(name);
				}
				return QOpenGLContext::currentContext()->getProcAddress(name);
			};
			_gl = pl_opengl_create(_log, &parameters);
			if (!_gl || !(_gl->gpu->import_caps.tex & PL_HANDLE_DMA_BUF))
			{
				return false;
			}
			const auto path = qEnvironmentVariable("OPENTV_TEST_VAAPI_DEVICE", "/dev/dri/renderD128").toUtf8();
			if (av_hwdevice_ctx_create(&_device, AV_HWDEVICE_TYPE_VAAPI, path.constData(), nullptr, 0) < 0)
			{
				return false;
			}
			_dispatch = pl_dispatch_create(_log, _gl->gpu);
			assert(_dispatch);
			qInfo("VAAPI %s -> OpenGL %s", path.constData(),
				_context.functions()->glGetString(GL_RENDERER));
			return true;
		}

		~TestGpu()
		{
			av_buffer_unref(&_device);
			pl_dispatch_destroy(&_dispatch);
			pl_opengl_destroy(&_gl);
			pl_log_destroy(&_log);
		}
	};

	struct TestFrames final
	{
		AVBufferRef* _pool {};
		AVFrame* _software {};
		AVFrame* _hardware {};

		TestFrames(AVBufferRef* device, AVPixelFormat format, QSize size, int seed)
		{
			_pool = av_hwframe_ctx_alloc(device);
			assert(_pool);
			auto* description = reinterpret_cast<AVHWFramesContext*>(_pool->data);
			description->format = AV_PIX_FMT_VAAPI;
			description->sw_format = format;
			description->width = size.width();
			description->height = size.height();
			assert(av_hwframe_ctx_init(_pool) >= 0);
			_software = av_frame_alloc();
			assert(_software);
			_software->format = format;
			_software->width = size.width();
			_software->height = size.height();
			_software->color_trc = AVCOL_TRC_ARIB_STD_B67;
			_software->color_primaries = AVCOL_PRI_BT2020;
			_software->colorspace = AVCOL_SPC_BT2020_NCL;
			_software->color_range = AVCOL_RANGE_MPEG;
			_software->chroma_location = AVCHROMA_LOC_LEFT;
			assert(av_frame_get_buffer(_software, 64) >= 0);
			for (int plane = 0; plane < 2; ++plane)
			{
				for (int y = 0; y < size.height() / (plane == 0 ? 1 : 2); ++y)
				{
					auto* row = _software->data[plane] + y * _software->linesize[plane];
					for (int x = 0; x < size.width(); ++x)
					{
						if (format == AV_PIX_FMT_P010LE)
						{
							reinterpret_cast<std::uint16_t*>(row)[x] =
								((x + y * size.width() + plane * 127 + seed) % 1024) << 6;
						}
						else
						{
							row[x] = (x + y * 31 + plane * 73 + seed) % 256;
						}
					}
				}
			}
			_hardware = av_frame_alloc();
			assert(_hardware);
			assert(av_hwframe_get_buffer(_pool, _hardware, 0) >= 0);
			assert(av_hwframe_transfer_data(_hardware, _software, 0) >= 0);
			assert(av_frame_copy_props(_hardware, _software) >= 0);
		}

		~TestFrames()
		{
			av_frame_free(&_hardware);
			av_frame_free(&_software);
			av_buffer_unref(&_pool);
		}
	};

	void checkPixels(TestGpu& gpu, const pl_frame& mapped, const AVFrame& expected)
	{
		const bool tenBit = expected.format == AV_PIX_FMT_P010LE;
		using GetTexImage = void (*)(unsigned int, int, unsigned int, unsigned int, void*);
		const auto getTexImage = reinterpret_cast<GetTexImage>(gpu._context.getProcAddress("glGetTexImage"));
		assert(getTexImage);
		auto* functions = gpu._context.functions();
		functions->glPixelStorei(GL_PACK_ALIGNMENT, 1);
		functions->glPixelStorei(GL_PACK_ROW_LENGTH, 0);
		for (int plane = 0; plane < 2; ++plane)
		{
			const auto texture = mapped.planes[plane].texture;
			const int height = expected.height / (plane == 0 ? 1 : 2);
			const int stride = expected.width * (tenBit ? 2 : 1);
			std::vector<std::uint8_t> bytes(stride * height);
			functions->glBindTexture(GL_TEXTURE_2D,
				pl_opengl_unwrap(gpu._gl->gpu, texture, nullptr, nullptr, nullptr));
			getTexImage(GL_TEXTURE_2D, 0, plane == 0 ? GL_RED : GL_RG,
				tenBit ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, bytes.data());
			assert(functions->glGetError() == GL_NO_ERROR);
			for (int y = 0; y < height; ++y)
			{
				if (std::memcmp(bytes.data() + y * stride,
					expected.data[plane] + y * expected.linesize[plane], stride) != 0)
				{
					qFatal("%s %dx%d differs in plane %d, row %d",
						av_get_pix_fmt_name(static_cast<AVPixelFormat>(expected.format)),
						expected.width, expected.height, plane, y);
				}
			}
		}
		functions->glBindTexture(GL_TEXTURE_2D, 0);
	}

	void checkMapping(TestGpu& gpu, AVPixelFormat format, QSize size, int seed)
	{
		TestFrames frames(gpu._device, format, size, seed);
		DmaBufPlaneBridge bridge(gpu._gl->gpu);
		pl_frame mapped {};
		assert(bridge.map(*frames._hardware, gpu._dispatch, mapped));
		assert(!bridge.map(*frames._hardware, gpu._dispatch, mapped));
		assert(mapped.repr.bits.sample_depth == (format == AV_PIX_FMT_P010LE ? 16 : 8));
		assert(mapped.repr.bits.color_depth == (format == AV_PIX_FMT_P010LE ? 10 : 8));
		assert(mapped.repr.bits.bit_shift == (format == AV_PIX_FMT_P010LE ? 6 : 0));
		assert(mapped.color.transfer == PL_COLOR_TRC_HLG);
		assert(mapped.color.primaries == PL_COLOR_PRIM_BT_2020);
		assert(mapped.repr.levels == PL_COLOR_LEVELS_LIMITED);
		assert(mapped.planes[0].component_mapping[0] == 0);
		assert(mapped.planes[1].component_mapping[0] == 1);
		assert(mapped.planes[1].component_mapping[1] == 2);
		// The mapping must survive immediate release of the caller's decoder frame.
		av_frame_free(&frames._hardware);
		av_buffer_unref(&frames._pool);
		checkPixels(gpu, mapped, *frames._software);
		pl_gpu_finish(gpu._gl->gpu);
	}

	void checkRejectedInput(TestGpu& gpu)
	{
		TestFrames frames(gpu._device, AV_PIX_FMT_NV12, {64, 32}, 0);
		DmaBufPlaneBridge bridge(gpu._gl->gpu);
		pl_frame output {};
		assert(!bridge.map(*frames._software, gpu._dispatch, output));
		assert(!bridge.map(*frames._hardware, nullptr, output));
		const auto original = *frames._hardware;
		for (const auto size : {QSize(0, 32), QSize(-2, 32), QSize(63, 32), QSize(64, 31),
			QSize(64, 0), QSize(100000, 32)})
		{
			auto invalid = original;
			invalid.width = size.width();
			invalid.height = size.height();
			assert(!bridge.map(invalid, gpu._dispatch, output));
		}
		auto invalid = original;
		invalid.hw_frames_ctx = nullptr;
		assert(!bridge.map(invalid, gpu._dispatch, output));
		assert(output.num_planes == 0);
	}

	void benchmark(TestGpu& gpu)
	{
		TestFrames frames(gpu._device, AV_PIX_FMT_P010LE, {3840, 2160}, 0);
		QOpenGLFramebufferObject target(QSize(1920, 1080));
		assert(target.isValid());
		PlaceboRenderer renderer;
		assert(renderer.initialize());
		auto* download = av_frame_alloc();
		assert(download);
		auto measure = [&](const char* label, auto render)
		{
			for (int index = 0; index < 10; ++index)
			{
				render();
				gpu._context.functions()->glFinish();
			}
			const auto start = std::chrono::steady_clock::now();
			const auto cpuStart = std::clock();
			constexpr int count = 100;
			for (int index = 0; index < count; ++index)
			{
				render();
				gpu._context.functions()->glFinish();
			}
			const auto cpuMs = 1000.0 * (std::clock() - cpuStart) / CLOCKS_PER_SEC / count;
			const auto wallMs = std::chrono::duration<double, std::milli>(
				std::chrono::steady_clock::now() - start).count() / count;
			qInfo("UHD P010 -> 1080p: %s %.3f ms/frame wall, %.3f ms/frame process CPU", label, wallMs, cpuMs);
		};
		measure("packed DMA-BUF", [&]
		{
			assert(renderer.render(*frames._hardware, target.handle(), 1920, 1080, 16.0 / 9.0));
		});
		measure("CPU download + upload", [&]
		{
			assert(av_hwframe_transfer_data(download, frames._hardware, 0) >= 0);
			assert(av_frame_copy_props(download, frames._hardware) >= 0);
			assert(renderer.render(*download, target.handle(), 1920, 1080, 16.0 / 9.0));
		});
		av_frame_free(&download);
	}
}

int main(int argc, char** argv)
{
	QGuiApplication application(argc, argv);
	TestGpu gpu;
	if (!gpu.initialize())
	{
		qInfo("Skipping: an EGL rendering context with DMA-BUF import and a VAAPI decoder device is required");
		return 77;
	}
	checkRejectedInput(gpu);
	for (const auto format : {AV_PIX_FMT_NV12, AV_PIX_FMT_P010LE})
	{
		for (const auto size : {QSize(64, 32), QSize(66, 34), QSize(1920, 1080), QSize(3840, 2160)})
		{
			for (const int seed : {0, 173})
			{
				checkMapping(gpu, format, size, seed);
			}
		}
	}
	qInfo("All NV12/P010 pixel, metadata and lifetime checks passed");
	if (application.arguments().contains(QStringLiteral("--benchmark")))
	{
		// libplacebo permits only one GPU instance per OpenGL context.
		pl_dispatch_destroy(&gpu._dispatch);
		pl_opengl_destroy(&gpu._gl);
		benchmark(gpu);
	}
}
