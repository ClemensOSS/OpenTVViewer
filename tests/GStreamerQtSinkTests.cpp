#include "GStreamerPostProcessing.hpp"

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <gst/app/gstappsrc.h>
#include <cassert>
#include <cstdio>
#include <thread>

int main(int argc, char **argv)
{
	// qml6glsink needs a real OpenGL window, which opens on the current
	// display. Run only on request, for example on a headless compositor.
	if (qEnvironmentVariable("OPENTV_GL_WINDOW_TESTS") != QStringLiteral("1"))
	{
		std::puts("Skipped: set OPENTV_GL_WINDOW_TESTS=1 to open a test window");
		return 77;
	}
	QGuiApplication application(argc, argv);
	QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
	gst_init(&argc, &argv);
	auto *sink = gst_element_factory_make("qml6glsink", nullptr);
	assert(sink);
	QQmlEngine engine;
	QQuickWindow window;
	window.resize(128, 128);
	QQmlComponent component(&engine);
	component.setData("import QtQuick\nimport org.freedesktop.gstreamer.Qt6GLVideoItem 1.0\nGstGLQt6VideoItem {}", QUrl());
	auto *item = qobject_cast<QQuickItem *>(component.create());
	assert(item);
	item->setParentItem(window.contentItem());
	item->setParent(window.contentItem());
	item->setSize(QSizeF(128, 128));
	window.show();
	assert(QTest::qWaitForWindowExposed(&window));

	std::atomic_bool toneMappingEnabled {true};
	auto *pipeline = gst_pipeline_new(nullptr);
	auto *source = gst_element_factory_make("appsrc", nullptr);
	auto *upload = gst_element_factory_make("glupload", nullptr);
	auto *processing = createGStreamerPostProcessing(toneMappingEnabled);
	assert(source && upload);
	auto *caps = gst_caps_from_string("video/x-raw,format=P010_10LE,width=64,height=64,framerate=25/1,colorimetry=bt2100-pq");
	g_object_set(source, "caps", caps, "format", GST_FORMAT_TIME, "is-live", TRUE, nullptr);
	gst_caps_unref(caps);
	g_object_set(sink, "widget", item, "sync", FALSE, "enable-last-sample", FALSE, nullptr);
	gst_bin_add_many(GST_BIN(pipeline), source, upload, processing, sink, nullptr);
	assert(gst_element_link_many(source, upload, processing, sink, nullptr));
	assert(gst_element_set_state(sink, GST_STATE_READY) != GST_STATE_CHANGE_FAILURE);
	assert(gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);

	const auto render = [&](bool enabled, int sequence)
	{
		toneMappingEnabled = enabled;
		auto *buffer = gst_buffer_new_allocate(nullptr, 64 * 64 * 3, nullptr);
		GstMapInfo map {};
		assert(gst_buffer_map(buffer, &map, GST_MAP_WRITE));
		auto *pixels = reinterpret_cast<guint16 *>(map.data);
		for (int row = 0; row < 64; ++row)
		{
			for (int column = 0; column < 64; ++column)
			{
				pixels[row * 64 + column]
					= (row < 32 ? 64 + column * 876 / 63 : 64) << 6;
			}
		}
		std::fill_n(pixels + 64 * 64, 64 * 32, 512 << 6);
		gst_buffer_unmap(buffer, &map);
		GST_BUFFER_PTS(buffer) = sequence * GST_SECOND / 25;
		GST_BUFFER_DURATION(buffer) = GST_SECOND / 25;
		assert(gst_app_src_push_buffer(GST_APP_SRC(source), buffer) == GST_FLOW_OK);
		QTest::qWait(500);
		auto *bus = gst_element_get_bus(pipeline);
		if (auto *message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR))
		{
			GError *error = nullptr;
			gchar *debug = nullptr;
			gst_message_parse_error(message, &error, &debug);
			qWarning() << error->message << debug;
			g_clear_error(&error);
			g_free(debug);
			gst_message_unref(message);
			assert(false && "GStreamer Qt playback failed");
		}
		gst_object_unref(bus);
		const auto image = window.grabWindow();
		assert(!image.isNull());
		assert(image.pixelColor(100, 20).red() > 150);
		assert(image.pixelColor(100, 100).red() < 5);
		return image.pixelColor(64, 20).red();
	};
	const auto mapped = render(true, 0);
	const auto clipped = render(false, 1);
	const auto restored = render(true, 2);
	assert(clipped > mapped + 20);
	assert(std::abs(mapped - restored) <= 1);
	gst_element_set_state(pipeline, GST_STATE_NULL);
	g_object_set(sink, "widget", nullptr, nullptr);
	gst_object_unref(pipeline);

	// Timeshift rebuilds the pipeline on the playback thread while Qt continues
	// rendering the same item. Exercise rapid stops before and after preroll.
	std::atomic_bool finished {};
	std::jthread restarts([&]()
	{
		for (int iteration = 0; iteration < 100; ++iteration)
		{
			auto *nextPipeline = gst_pipeline_new(nullptr);
			auto *nextSource = gst_element_factory_make("videotestsrc", nullptr);
			auto *nextUpload = gst_element_factory_make("glupload", nullptr);
			auto *nextProcessing = createGStreamerPostProcessing(toneMappingEnabled);
			auto *nextSink = gst_element_factory_make("qml6glsink", nullptr);
			assert(nextSource && nextUpload && nextProcessing && nextSink);
			g_object_set(nextSource, "is-live", TRUE, nullptr);
			g_object_set(nextSink, "widget", item, "sync", FALSE,
				"enable-last-sample", FALSE, nullptr);
			gst_bin_add_many(GST_BIN(nextPipeline), nextSource, nextUpload,
				nextProcessing, nextSink, nullptr);
			assert(gst_element_link_many(nextSource, nextUpload,
				nextProcessing, nextSink, nullptr));
			assert(gst_element_set_state(nextSink, GST_STATE_READY) != GST_STATE_CHANGE_FAILURE);
			assert(gst_element_set_state(nextPipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
			std::this_thread::sleep_for(std::chrono::milliseconds(10 + iteration % 5 * 15));
			gst_element_send_event(nextPipeline, gst_event_new_flush_start());
			gst_element_send_event(nextPipeline, gst_event_new_flush_stop(TRUE));
			gst_element_set_state(nextPipeline, GST_STATE_NULL);
			g_object_set(nextSink, "widget", nullptr, nullptr);
			gst_object_unref(nextPipeline);
		}
		finished = true;
	});
	while (!finished)
	{
		QTest::qWait(5);
	}
}
