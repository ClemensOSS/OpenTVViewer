#include "FFmpegVideoFilter.hpp"

#include <cassert>
#include <vector>

int main()
{
	for (const bool mixed : {false, true})
	{
		FFmpegVideoFilter filter;
		auto *input = av_frame_alloc();
		auto *output = av_frame_alloc();
		assert(input && output);
		input->format = AV_PIX_FMT_YUV420P;
		input->width = 32;
		input->height = 32;
		input->sample_aspect_ratio = {1, 1};
		assert(av_frame_get_buffer(input, 32) == 0);
		assert(initializeFFmpegVideoFilter(filter, *input, {1, 25}));
		std::vector<int64_t> timestamps;
		const auto drain = [&]()
		{
			while (av_buffersink_get_frame(filter.sink, output) >= 0)
			{
				assert((output->flags & AV_FRAME_FLAG_INTERLACED) == 0);
				timestamps.push_back(output->pts);
				av_frame_unref(output);
			}
		};
		for (int index = 0; index < 6; ++index)
		{
			input->pts = index;
			input->duration = 1;
			input->flags = !mixed || index % 2 == 0
				? AV_FRAME_FLAG_INTERLACED | AV_FRAME_FLAG_TOP_FIELD_FIRST : 0;
			AVFrame hardware {};
			hardware.format = AV_PIX_FMT_VAAPI;
			hardware.flags = input->flags;
			assert(!filter.canImportHardwareFrame(hardware));
			assert(av_buffersrc_add_frame_flags(filter.source, input,
				AV_BUFFERSRC_FLAG_KEEP_REF) == 0);
			drain();
		}
		assert(av_buffersrc_add_frame_flags(filter.source, nullptr, 0) == 0);
		drain();
		assert(timestamps.size() == (mixed ? 9 : 12));
		std::vector<int64_t> expected;
		for (int index = 0; index < 6; ++index)
		{
			expected.push_back(index * 2);
			if (!mixed || index % 2 == 0)
			{
				expected.push_back(index * 2 + 1);
			}
		}
		assert(timestamps == expected);
		assert(av_cmp_q(av_buffersink_get_time_base(filter.sink), {1, 50}) == 0);
		av_frame_free(&input);
		av_frame_free(&output);
	}
}
