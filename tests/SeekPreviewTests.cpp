#include "PlaybackVideoOutput.hpp"
#include "FfmpegVideoItem.hpp"

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <cassert>

int main(int argc, char** argv)
{
	QGuiApplication application(argc, argv);
	QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
	QQmlEngine engine;
	PlaybackVideoOutput output(engine);
	QQuickWindow window;
	window.resize(128, 72);
	QQmlComponent component(&engine, QUrl::fromLocalFile(
		QStringLiteral(OPENTV_SOURCE_DIR "/src/viewer/qml/PlaybackSurface.qml")));
	auto* surface = qobject_cast<QQuickItem*>(component.createWithInitialProperties({
		{QStringLiteral("output"), QVariant::fromValue(&output)},
		{QStringLiteral("videoReady"), true}}));
	assert(surface);
	surface->setParentItem(window.contentItem());
	surface->setSize(window.size());
	window.show();
	QImage frame(128, 72, QImage::Format_ARGB32);
	frame.fill(Qt::red);
	output.ffmpegItem()->setFrame(frame, 16.0 / 9.0);
	QTest::qWait(100);
	assert(window.grabWindow().pixelColor(64, 36).red() > 200);

	int continued = 0;
	output.beginSeekPreview([&]() { continued = 1; });
	output.beginSeekPreview([&]() { continued = 2; });
	assert(QTest::qWaitFor([&]() { return continued == 2; }, 1000));
	assert(!output.seekPreviewSource().isEmpty());
	surface->setProperty("videoReady", false);
	output.ffmpegItem()->clearFrame();
	QTest::qWait(50);
	assert(window.grabWindow().pixelColor(64, 36).red() > 200);

	frame.fill(Qt::green);
	output.ffmpegItem()->setFrame(frame, 16.0 / 9.0);
	surface->setProperty("videoReady", true);
	output.finishSeekPreview();
	assert(QTest::qWaitFor([&]() { return output.seekPreviewSource().isEmpty(); }, 1000));
	QTest::qWait(50);
	assert(window.grabWindow().pixelColor(64, 36).green() > 200);

	continued = 0;
	output.beginSeekPreview([&]() { ++continued; });
	output.cancelSeekPreview();
	QTest::qWait(200);
	assert(continued == 0 && output.seekPreviewSource().isEmpty());
	delete surface;
}
