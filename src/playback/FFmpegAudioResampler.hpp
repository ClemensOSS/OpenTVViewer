#pragma once

extern "C"
{
#include <libavutil/channel_layout.h>
#include <libavutil/frame.h>
#include <libswresample/swresample.h>
}

class FFmpegAudioResampler final
{
public:
	FFmpegAudioResampler() = default;
	FFmpegAudioResampler(const FFmpegAudioResampler&) = delete;
	FFmpegAudioResampler& operator=(const FFmpegAudioResampler&) = delete;

	~FFmpegAudioResampler()
	{
		reset();
	}

	void reset()
	{
		swr_free(&_context);
		av_channel_layout_uninit(&_inputLayout);
	}

	SwrContext *configure(const AVFrame& frame, int outputRate)
	{
		if (_context != nullptr && (_inputRate != frame.sample_rate
			|| _inputFormat != frame.format || _outputRate != outputRate
			|| av_channel_layout_compare(&_inputLayout, &frame.ch_layout) != 0))
		{
			reset();
		}
		if (_context == nullptr)
		{
			AVChannelLayout outputLayout = AV_CHANNEL_LAYOUT_STEREO;
			if (av_channel_layout_copy(&_inputLayout, &frame.ch_layout) < 0
				|| swr_alloc_set_opts2(&_context, &outputLayout, AV_SAMPLE_FMT_S16,
					outputRate, &_inputLayout, static_cast<AVSampleFormat>(frame.format),
					frame.sample_rate, 0, nullptr) < 0
				|| swr_init(_context) < 0)
			{
				reset();
				return nullptr;
			}
			_inputRate = frame.sample_rate;
			_inputFormat = frame.format;
			_outputRate = outputRate;
		}
		return _context;
	}

private:
	SwrContext *_context {};
	AVChannelLayout _inputLayout {};
	int _inputRate {};
	int _inputFormat {-1};
	int _outputRate {};
};
