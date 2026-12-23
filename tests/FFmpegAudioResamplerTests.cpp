#include "FFmpegAudioResampler.hpp"

#include <array>
#include <cassert>
#include <cstdint>

int main()
{
	FFmpegAudioResampler resampler;
	for (const auto sampleRate : {48000, 44100, 32000, 48000})
	{
		for (const auto format : {AV_SAMPLE_FMT_S16, AV_SAMPLE_FMT_FLTP})
		{
			for (const auto channels : {2, 1, 6, 2})
			{
				auto *frame = av_frame_alloc();
				assert(frame != nullptr);
				frame->sample_rate = sampleRate;
				frame->format = format;
				frame->nb_samples = 256;
				av_channel_layout_default(&frame->ch_layout, channels);
				assert(av_frame_get_buffer(frame, 0) >= 0);
				assert(av_samples_set_silence(frame->extended_data, 0,
					frame->nb_samples, channels, format) >= 0);
				auto *context = resampler.configure(*frame, 48000);
				assert(context != nullptr);
				assert(resampler.configure(*frame, 48000) == context);
				std::array<std::int16_t, 4096> output {};
				std::uint8_t *destination[] {reinterpret_cast<std::uint8_t *>(output.data())};
				const auto samples = swr_convert(context, destination, 2048,
					const_cast<const std::uint8_t **>(frame->extended_data), frame->nb_samples);
				assert(samples > 0);
				for (int index = 0; index < samples * 2; ++index)
				{
					assert(output[index] == 0);
				}
				av_frame_free(&frame);
			}
		}
	}
	resampler.reset();
	resampler.reset();
}
