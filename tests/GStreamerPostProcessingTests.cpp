#include "GStreamerPostProcessing.hpp"

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

int main(int argc, char **argv)
{
	gst_init(&argc, &argv);
	std::atomic_bool toneMappingEnabled {true};
	auto *pipeline = gst_pipeline_new(nullptr);
	auto *source = gst_element_factory_make("appsrc", nullptr);
	auto *upload = gst_element_factory_make("glupload", nullptr);
	auto *processing = createGStreamerPostProcessing(toneMappingEnabled);
	auto *download = gst_element_factory_make("gldownload", nullptr);
	auto *sink = gst_element_factory_make("appsink", nullptr);
	assert(source && upload && download && sink);
	g_object_set(source, "format", GST_FORMAT_TIME, nullptr);
	auto *caps = gst_caps_from_string("video/x-raw,format=RGBA");
	g_object_set(sink, "caps", caps, "sync", FALSE, "max-buffers", 1, nullptr);
	gst_caps_unref(caps);
	gst_bin_add_many(GST_BIN(pipeline), source, upload,
		processing, download, sink, nullptr);
	assert(gst_element_link_many(source, upload,
		processing, download, sink, nullptr));
	assert(gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE);

	guint64 sequence = 0;
	bool useP010 = false;
	bool useEightBitYuv = false;
	const auto render = [&](bool toneMapping)
	{
		toneMappingEnabled = toneMapping;
		const auto bytes = useEightBitYuv ? 64 * 64 * 3 / 2 : 64 * 64 * (useP010 ? 3 : 8);
		auto *buffer = gst_buffer_new_allocate(nullptr, bytes, nullptr);
		GstMapInfo map {};
		assert(gst_buffer_map(buffer, &map, GST_MAP_WRITE));
		auto *pixels = reinterpret_cast<guint16 *>(map.data);
		for (int row = 0; row < 64; ++row)
		{
			for (int column = 0; column < 64; ++column)
			{
				if (useEightBitYuv)
				{
					map.data[row * 64 + column] = 16 + column * 219 / 63;
				}
				else if (useP010)
				{
					pixels[row * 64 + column] = (64 + column * 876 / 63) << 6;
				}
				else
				{
					const auto index = (row * 64 + column) * 4;
					pixels[index] = pixels[index + 1] = pixels[index + 2] = column * 65535 / 63;
					pixels[index + 3] = 65535;
				}
			}
		}
		if (useP010)
		{
			std::fill_n(pixels + 64 * 64, 64 * 32, 512 << 6);
		}
		if (useEightBitYuv)
		{
			std::fill_n(map.data + 64 * 64, 64 * 32, 128);
		}
		gst_buffer_unmap(buffer, &map);
		const auto timestamp = sequence++ * GST_SECOND / 25;
		GST_BUFFER_PTS(buffer) = timestamp;
		GST_BUFFER_DURATION(buffer) = GST_SECOND / 25;
		assert(gst_app_src_push_buffer(GST_APP_SRC(source), buffer) == GST_FLOW_OK);
		auto *sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), 10 * GST_SECOND);
		if (!sample)
		{
			auto *bus = gst_element_get_bus(pipeline);
			auto *message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
			if (message)
			{
				GError *error = nullptr;
				gchar *debug = nullptr;
				gst_message_parse_error(message, &error, &debug);
				std::fprintf(stderr, "%s: %s\n", error->message, debug ? debug : "");
				g_clear_error(&error);
				g_free(debug);
				gst_message_unref(message);
			}
			gst_object_unref(bus);
		}
		assert(sample);
		auto *structure = gst_caps_get_structure(gst_sample_get_caps(sample), 0);
		assert(g_strcmp0(gst_structure_get_string(structure, "colorimetry"), "sRGB") == 0);
		auto *output = gst_sample_get_buffer(sample);
		assert(GST_BUFFER_PTS(output) == timestamp);
		assert(GST_BUFFER_DURATION(output) == GST_SECOND / 25);
		assert(gst_buffer_map(output, &map, GST_MAP_READ));
		std::array<unsigned char, 64 * 4> result {};
		assert(map.size >= result.size());
		std::memcpy(result.data(), map.data, result.size());
		gst_buffer_unmap(output, &map);
		gst_sample_unref(sample);
		return result;
	};

	// Renegotiate colour metadata without rebuilding or retiming the pipeline.
	const std::pair<const char *, const char *> cases[] {
		{"RGBA64_LE", "bt2100-pq"}, {"RGBA64_LE", "sRGB"},
		{"RGBA64_LE", "bt2100-hlg"}, {"RGBA64_LE", "bt2100-pq"},
		{"P010_10LE", "bt2100-pq"}, {"P010_10LE", "bt709"},
		{"P010_10LE", "bt2100-hlg"}, {"NV12", "bt709"}, {"I420", "bt709"}
	};
	for (const auto& [format, color] : cases)
	{
		useP010 = g_strcmp0(format, "P010_10LE") == 0;
		useEightBitYuv = g_strcmp0(format, "NV12") == 0 || g_strcmp0(format, "I420") == 0;
		caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING,
			format,
			"width", G_TYPE_INT, 64, "height", G_TYPE_INT, 64,
			"framerate", GST_TYPE_FRACTION, 25, 1, "colorimetry", G_TYPE_STRING, color, nullptr);
		gst_app_src_set_caps(GST_APP_SRC(source), caps);
		gst_caps_unref(caps);
		const auto mapped = render(true);
		const auto clipped = render(false);
		const auto restored = render(true);
		int largestDifference = 0;
		for (std::size_t index = 0; index < mapped.size(); ++index)
		{
			largestDifference = std::max(largestDifference,
				std::abs(static_cast<int>(mapped[index]) - restored[index]));
		}
		assert(largestDifference <= 1);
		const auto sdr = g_strcmp0(color, "sRGB") == 0 || g_strcmp0(color, "bt709") == 0;
		if ((mapped == clipped) != sdr)
		{
			auto *pad = gst_element_get_static_pad(processing, "sink");
			auto *negotiated = gst_pad_get_current_caps(pad);
			auto *description = gst_caps_to_string(negotiated);
			std::fprintf(stderr, "%s input %s -> %s\n", format, color, description);
			g_free(description);
			gst_caps_unref(negotiated);
			gst_object_unref(pad);
		}
		assert((mapped == clipped) == sdr);
		assert(mapped[0] < 10 && mapped[63 * 4] > 200);
		for (int index = 1; index < 64; ++index)
		{
			assert(mapped[index * 4] + 2 >= mapped[(index - 1) * 4]);
		}
	}
	gst_element_set_state(pipeline, GST_STATE_NULL);
	gst_object_unref(pipeline);
}
