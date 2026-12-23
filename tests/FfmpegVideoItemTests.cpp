#include "FfmpegVideoItem.hpp"

#include <QGuiApplication>
#include <QPainter>
#include <QTest>
#include <QQuickWindow>
#include <QSurfaceFormat>
#ifdef OPENTV_HAS_GPU_VIDEO
extern "C"
{
#include <libavutil/frame.h>
}
#endif

#include <cassert>

int main(int argc, char **argv)
{
	if (qEnvironmentVariableIsSet("OPENTV_TEST_DESKTOP_GL"))
	{
		auto format = QSurfaceFormat::defaultFormat();
		format.setRenderableType(QSurfaceFormat::OpenGL);
		format.setVersion(3, 3);
		format.setProfile(QSurfaceFormat::CoreProfile);
		QSurfaceFormat::setDefaultFormat(format);
	}
	QGuiApplication application(argc, argv);
	FfmpegVideoItem item;
	item.setSize(QSizeF(16, 16));
	auto queue = item.frameQueue();
	auto session = std::make_shared<std::atomic_bool>(true);
	auto revision = std::make_shared<std::atomic_bool>(true);
	const auto append = [&](Qt::GlobalColor color)
	{
		QImage image(16, 16, QImage::Format_ARGB32);
		image.fill(color);
		queue->append({std::move(image), 1.0, std::chrono::steady_clock::now(),
			session, revision});
	};
	const auto paint = [&]()
	{
		QImage image(16, 16, QImage::Format_ARGB32);
		QPainter painter(&image);
		item.paint(&painter);
		painter.end();
		return image.pixelColor(8, 8);
	};
	append(Qt::red);
	append(Qt::green);
	QTest::qWait(30);
	assert(queue->renderedFrames() == 0);
	assert(paint() == QColor(Qt::green));
	assert(queue->renderedFrames() == 1);
	paint();
	assert(queue->renderedFrames() == 1);
	append(Qt::red);
	*session = false;
	QTest::qWait(30);
	assert(paint() == QColor(Qt::green));
	item.clearFrame();
	assert(paint() == QColor(Qt::black));
	*session = true;
	item.setVisible(false);
	append(Qt::blue);
	QTest::qWait(30);
	assert(queue->bufferedBytes() == 0);
	item.setVisible(true);
	QTest::qWait(30);
	assert(paint() == QColor(Qt::blue));

	item.clearFrame();
	queue->resetRenderedFrames();
	QImage hdFrame(1920, 1080, QImage::Format_ARGB32);
	hdFrame.fill(Qt::red);
	for (int index = 0; index < 60; ++index)
	{
		queue->append({hdFrame, 1.0,
			std::chrono::steady_clock::now() + std::chrono::milliseconds(700),
			session, revision});
		QTest::qWait(20);
		paint();
	}
	assert(queue->renderedFrames() > 10);
	assert(paint() == QColor(Qt::red));
#ifdef OPENTV_HAS_GPU_VIDEO
	if (qEnvironmentVariableIsSet("OPENTV_TEST_GL_WINDOW"))
	{
		QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
		QQuickWindow window;
		window.resize(128, 128);
		auto *video = new FfmpegVideoItem(window.contentItem());
		video->setSize(QSizeF(128, 128));
		const auto gpuQueue = video->frameQueue();
		window.show();
		assert(QTest::qWaitForWindowExposed(&window));
		for (int attempt = 0; attempt < 100 && !gpuQueue->gpuAvailable(); ++attempt)
		{
			QTest::qWait(20);
		}
		assert(gpuQueue->gpuAvailable());
		auto *native = av_frame_alloc();
		assert(native);
		native->format = AV_PIX_FMT_RGBA;
		native->width = 16;
		native->height = 16;
		native->color_primaries = AVCOL_PRI_BT709;
		native->color_trc = AVCOL_TRC_IEC61966_2_1;
		native->color_range = AVCOL_RANGE_JPEG;
		assert(av_frame_get_buffer(native, 32) == 0);
		for (int row = 0; row < 16; ++row)
		{
			for (int column = 0; column < 16; ++column)
			{
				auto *pixel = native->data[0] + row * native->linesize[0] + column * 4;
				pixel[0] = row < 8 ? 255 : 0;
				pixel[1] = 0;
				pixel[2] = row < 8 ? 0 : 255;
				pixel[3] = 255;
			}
		}
		VideoFrameQueue::Frame pending {{}, 1.0, std::chrono::steady_clock::now(),
			session, revision};
		pending.nativeFrame = std::shared_ptr<AVFrame>(native, [](AVFrame *frame)
		{
			av_frame_free(&frame);
		});
		pending.nativeBytes = 16 * 16 * 4;
		gpuQueue->append(std::move(pending));
		QTest::qWait(500);
		auto captured = window.grabWindow();
		assert(!captured.isNull());
		assert(captured.pixelColor(64, 16).red() > 200);
		assert(captured.pixelColor(64, 112).blue() > 200);
		assert(gpuQueue->renderedFrames() > 0);
		*session = false;
		QTest::qWait(100);
		captured = window.grabWindow();
		assert(captured.pixelColor(64, 64) == QColor(Qt::black));
		*session = true;
		video->clearFrame();
		QImage fallback(16, 16, QImage::Format_ARGB32);
		fallback.fill(Qt::green);
		gpuQueue->append({fallback, 1.0, std::chrono::steady_clock::now(), session, revision});
		QTest::qWait(100);
		captured = window.grabWindow();
		assert(captured.pixelColor(64, 64).green() > 200);
	}
#endif
}
