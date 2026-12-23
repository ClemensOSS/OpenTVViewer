#pragma once

#include <QString>

extern "C"
{
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
}

struct FFmpegVideoFilter
{
	AVFilterGraph *graph {};
	AVFilterContext *source {};
	AVFilterContext *sink {};
	bool scanTypeLogged {};
	int width {};
	int height {};
	int pixelFormat {-1};
	AVRational timeBase {};
	AVRational aspectRatio {};

	bool canImportHardwareFrame(const AVFrame& frame) const
	{
		// YADIF buffers adjacent frames. A progressive flag must not discard
		// that history or bypass a pending interlaced frame.
		return graph == nullptr
			&& (frame.format == AV_PIX_FMT_VAAPI || frame.format == AV_PIX_FMT_DRM_PRIME)
			&& (frame.flags & (AV_FRAME_FLAG_INTERLACED | AV_FRAME_FLAG_CORRUPT)) == 0;
	}

	void reset()
	{
		avfilter_graph_free(&graph);
		source = nullptr;
		sink = nullptr;
	}

	bool matches(const AVFrame& frame, AVRational frameTimeBase) const
	{
		return width == frame.width && height == frame.height
			&& pixelFormat == frame.format
			&& av_cmp_q(timeBase, frameTimeBase) == 0
			&& aspectRatio.num == frame.sample_aspect_ratio.num
			&& aspectRatio.den == frame.sample_aspect_ratio.den;
	}

	~FFmpegVideoFilter()
	{
		avfilter_graph_free(&graph);
	}
};

[[nodiscard]] inline bool initializeFFmpegVideoFilter(
	FFmpegVideoFilter& filter,
	const AVFrame& frame,
	AVRational timeBase)
{
	filter.reset();
	filter.width = frame.width;
	filter.height = frame.height;
	filter.pixelFormat = frame.format;
	filter.timeBase = timeBase;
	filter.aspectRatio = frame.sample_aspect_ratio;
	filter.graph = avfilter_graph_alloc();
	if (filter.graph == nullptr)
	{
		return false;
	}
	const auto *bufferFilter = avfilter_get_by_name("buffer");
	const auto *yadifFilter = avfilter_get_by_name("yadif");
	const auto *sinkFilter = avfilter_get_by_name("buffersink");
	if (bufferFilter == nullptr
		|| yadifFilter == nullptr
		|| sinkFilter == nullptr)
	{
		filter.reset();
		return false;
	}

	const auto aspectRatio =
		frame.sample_aspect_ratio.num > 0
			&& frame.sample_aspect_ratio.den > 0
		? frame.sample_aspect_ratio
		: AVRational {1, 1};
	const auto arguments = QStringLiteral(
		"video_size=%1x%2:pix_fmt=%3:time_base=%4/%5:"
		"pixel_aspect=%6/%7")
		.arg(frame.width)
		.arg(frame.height)
		.arg(frame.format)
		.arg(timeBase.num)
		.arg(timeBase.den)
		.arg(aspectRatio.num)
		.arg(aspectRatio.den)
		.toUtf8();
	AVFilterContext *yadif = nullptr;
	if (avfilter_graph_create_filter(
			&filter.source,
			bufferFilter,
			"source",
			arguments.constData(),
			nullptr,
			filter.graph) < 0
		|| avfilter_graph_create_filter(
			&yadif,
			yadifFilter,
			"deinterlace",
			"mode=send_field:parity=auto:deint=interlaced",
			nullptr,
			filter.graph) < 0
		|| avfilter_graph_create_filter(
			&filter.sink,
			sinkFilter,
			"sink",
			nullptr,
			nullptr,
			filter.graph) < 0
		|| avfilter_link(filter.source, 0, yadif, 0) < 0
		|| avfilter_link(yadif, 0, filter.sink, 0) < 0
		|| avfilter_graph_config(filter.graph, nullptr) < 0)
	{
		avfilter_graph_free(&filter.graph);
		filter.source = nullptr;
		filter.sink = nullptr;
		return false;
	}
	return true;
}
