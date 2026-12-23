#include "PlaceboRenderer.hpp"
#include "VideoFrameQueue.hpp"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>

extern "C"
{
#include <libavutil/frame.h>
}

#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

int main()
{
	auto display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,
		EGL_DEFAULT_DISPLAY, nullptr);
	if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr))
	{
		std::puts("No surfaceless EGL display available");
		return 77;
	}
	assert(eglBindAPI(EGL_OPENGL_API));
	const EGLint configAttributes[] {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
		EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
	EGLConfig config {};
	EGLint count {};
	assert(eglChooseConfig(display, configAttributes, &config, 1, &count) && count > 0);
	const EGLint surfaceAttributes[] {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
	auto surface = eglCreatePbufferSurface(display, config, surfaceAttributes);
	assert(surface != EGL_NO_SURFACE);
	const EGLint contextAttributes[] {EGL_CONTEXT_MAJOR_VERSION, 3,
		EGL_CONTEXT_MINOR_VERSION, 3, EGL_NONE};
	auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
	assert(context != EGL_NO_CONTEXT);
	assert(eglMakeCurrent(display, surface, surface, context));
	using ReadPixels = void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
	const auto readPixels = reinterpret_cast<ReadPixels>(eglGetProcAddress("glReadPixels"));
	assert(readPixels);
	using Enable = void (*)(GLenum);
	const auto enable = reinterpret_cast<Enable>(eglGetProcAddress("glEnable"));
	assert(enable);
	const auto leaveExternalError = [&]()
	{
		enable(GL_TEXTURE_2D + 1);
	};
	{
		leaveExternalError();
		PlaceboRenderer renderer;
		assert(renderer.initialize(true));
		for (const auto transfer : {AVCOL_TRC_BT709, AVCOL_TRC_SMPTE2084, AVCOL_TRC_ARIB_STD_B67})
		{
			auto *frame = av_frame_alloc();
			assert(frame);
			frame->format = AV_PIX_FMT_YUV420P10LE;
			frame->width = 64;
			frame->height = 64;
			frame->color_trc = transfer;
			frame->color_primaries = transfer == AVCOL_TRC_BT709
				? AVCOL_PRI_BT709 : AVCOL_PRI_BT2020;
			frame->colorspace = transfer == AVCOL_TRC_BT709
				? AVCOL_SPC_BT709 : AVCOL_SPC_BT2020_NCL;
			frame->color_range = AVCOL_RANGE_MPEG;
			assert(av_frame_get_buffer(frame, 64) == 0);
			for (int row = 0; row < 64; ++row)
			{
				auto *pixels = reinterpret_cast<std::uint16_t *>(frame->data[0] + row * frame->linesize[0]);
				for (int column = 0; column < 64; ++column)
				{
					pixels[column] = 64 + column * 876 / 63;
				}
			}
			for (int plane = 1; plane < 3; ++plane)
			{
				for (int row = 0; row < 32; ++row)
				{
					auto *pixels = reinterpret_cast<std::uint16_t *>(frame->data[plane] + row * frame->linesize[plane]);
					std::fill_n(pixels, 32, 512);
				}
			}
			leaveExternalError();
			assert(renderer.render(*frame, 0, 64, 64, 1.0));
			std::array<unsigned char, 64 * 4> pixels {};
			readPixels(0, 32, 64, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
			assert(pixels[0] < 10);
			assert(pixels[63 * 4] > 200);
			for (int index = 1; index < 64; ++index)
			{
				assert(pixels[index * 4] + 2 >= pixels[(index - 1) * 4]);
			}
			assert(frame->color_trc == transfer);
			assert(renderer.render(*frame, 0, 64, 64, 1.0, false));
			std::array<unsigned char, 64 * 4> clipped {};
			readPixels(0, 32, 64, 1, GL_RGBA, GL_UNSIGNED_BYTE, clipped.data());
			if (transfer == AVCOL_TRC_BT709)
			{
				assert(pixels == clipped);
			}
			else
			{
				assert(pixels != clipped);
			}
			assert(renderer.render(*frame, 0, 64, 64, 1.0, true));
			std::array<unsigned char, 64 * 4> restored {};
			readPixels(0, 32, 64, 1, GL_RGBA, GL_UNSIGNED_BYTE, restored.data());
			assert(pixels == restored);
			assert(frame->format == AV_PIX_FMT_YUV420P10LE);
			// Release each caller-owned frame immediately, without a readback to
			// serialize GPU work. Exercise bounded retirement and session teardown.
			for (int index = 0; index < 100; ++index)
			{
				auto *next = av_frame_clone(frame);
				assert(next);
				leaveExternalError();
				assert(renderer.render(*next, 0, 64, 64, 1.0));
				av_frame_free(&next);
			}
			av_frame_free(&frame);
		}
		leaveExternalError();
	}
	eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroyContext(display, context);
	eglDestroySurface(display, surface);
	eglTerminate(display);

	VideoFrameQueue queue;
	const auto active = std::make_shared<std::atomic_bool>(true);
	const auto timestamp = std::chrono::steady_clock::now();
	int released = 0;
	for (int index = 0; index < 100; ++index)
	{
		VideoFrameQueue::Frame pending {{}, 1.0, timestamp, active, active};
		pending.nativeFrame = std::shared_ptr<AVFrame>(av_frame_alloc(), [&released](AVFrame *frame)
		{
			av_frame_free(&frame);
			++released;
		});
		pending.nativeBytes = 1024;
		queue.append(std::move(pending));
	}
	assert(released == 36);
	assert(queue.bufferedBytes() == 64 * 1024);
	{
		auto ready = queue.takeDue(timestamp);
		assert(ready.nativeFrame);
		// Presentation retires skipped frames; producer/clear owns their release.
		assert(released == 36);
	}
	assert(released == 37);
	queue.clear();
	assert(released == 100);
}
