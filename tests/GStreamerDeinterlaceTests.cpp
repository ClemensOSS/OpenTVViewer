#include "GStreamerDeinterlace.hpp"

#include <gst/app/gstappsrc.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>
#include <cassert>
#include <vector>

void checkMixedCadence(bool bottomFirst, int progressiveInterval)
{
	auto* pipeline = gst_pipeline_new(nullptr);
	auto* source = gst_element_factory_make("appsrc", nullptr);
	auto* filter = gst_element_factory_make("deinterlace", nullptr);
	auto* sink = gst_element_factory_make("appsink", nullptr);
	assert(pipeline && source && filter && sink);
	configureGStreamerDeinterlace(filter, true);
	g_object_set(source, "format", GST_FORMAT_TIME, nullptr);
	g_object_set(sink, "sync", FALSE, nullptr);
	auto* caps = gst_caps_from_string(
		"video/x-raw,format=NV12,width=64,height=64,framerate=25/1,interlace-mode=mixed");
	gst_app_src_set_caps(GST_APP_SRC(source), caps);
	gst_caps_unref(caps);
	gst_bin_add_many(GST_BIN(pipeline), source, filter, sink, nullptr);
	assert(gst_element_link_many(source, filter, sink, nullptr));
	assert(gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);
	std::vector<std::pair<GstClockTime, GstClockTime>> expected;
	for (int index = 0; index < 100; ++index)
	{
		auto* buffer = gst_buffer_new_allocate(nullptr, 64 * 64 * 3 / 2, nullptr);
		gst_buffer_memset(buffer, 0, 128, 64 * 64 * 3 / 2);
		const auto timestamp = index * 40 * GST_MSECOND;
		GST_BUFFER_PTS(buffer) = timestamp;
		GST_BUFFER_DURATION(buffer) = 40 * GST_MSECOND;
		if (index % progressiveInterval != progressiveInterval - 1)
		{
			GST_BUFFER_FLAG_SET(buffer, GST_VIDEO_BUFFER_FLAG_INTERLACED);
			if (!bottomFirst)
			{
				GST_BUFFER_FLAG_SET(buffer, GST_VIDEO_BUFFER_FLAG_TFF);
			}
			expected.emplace_back(timestamp, 20 * GST_MSECOND);
			expected.emplace_back(timestamp + 20 * GST_MSECOND, 20 * GST_MSECOND);
		}
		else
		{
			expected.emplace_back(timestamp, 40 * GST_MSECOND);
		}
		assert(gst_app_src_push_buffer(GST_APP_SRC(source), buffer) == GST_FLOW_OK);
	}
	assert(gst_app_src_end_of_stream(GST_APP_SRC(source)) == GST_FLOW_OK);
	for (const auto& [timestamp, duration] : expected)
	{
		auto* sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), GST_SECOND);
		assert(sample);
		auto* buffer = gst_sample_get_buffer(sample);
		assert(GST_BUFFER_PTS(buffer) == timestamp);
		assert(GST_BUFFER_DURATION(buffer) == duration);
		assert(!GST_BUFFER_FLAG_IS_SET(buffer, GST_VIDEO_BUFFER_FLAG_INTERLACED));
		gst_sample_unref(sample);
	}
	assert(gst_app_sink_try_pull_sample(GST_APP_SINK(sink), GST_SECOND) == nullptr);
	assert(gst_app_sink_is_eos(GST_APP_SINK(sink)));
	gst_element_set_state(pipeline, GST_STATE_NULL);
	gst_object_unref(pipeline);
}

int main(int argc, char** argv)
{
	gst_init(&argc, &argv);
	for (const auto bottomFirst : {false, true})
	{
		for (const auto progressiveInterval : {1, 2, 3, 5, 100})
		{
			checkMixedCadence(bottomFirst, progressiveInterval);
		}
	}
}
