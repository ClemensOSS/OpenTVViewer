#include "MatroskaRecordingWriter.hpp"

#include <QTemporaryDir>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
}

namespace
{
	int collect(void *opaque, const std::uint8_t *buffer, int size)
	{
		auto *output = static_cast<std::vector<std::byte> *>(opaque);
		const auto *bytes = reinterpret_cast<const std::byte *>(buffer);
		output->insert(output->end(), bytes, bytes + size);
		return size;
	}

	// A transport stream of silent MP2 audio whose timestamps start at zero.
	[[nodiscard]] std::vector<std::byte> silentTransportStream(int seconds)
	{
		std::vector<std::byte> stream;
		const auto *codec = avcodec_find_encoder(AV_CODEC_ID_MP2);
		assert(codec != nullptr);
		auto *encoder = avcodec_alloc_context3(codec);
		encoder->sample_rate = 48000;
		encoder->bit_rate = 128000;
		encoder->sample_fmt = AV_SAMPLE_FMT_S16;
		av_channel_layout_default(&encoder->ch_layout, 2);
		encoder->time_base = {1, 48000};
		assert(avcodec_open2(encoder, codec, nullptr) == 0);

		AVFormatContext *muxer = nullptr;
		assert(avformat_alloc_output_context2(&muxer, nullptr, "mpegts", nullptr) >= 0);
		constexpr int BufferSize = 4096;
		auto *buffer = static_cast<std::uint8_t *>(av_malloc(BufferSize));
		muxer->pb = avio_alloc_context(buffer, BufferSize, 1, &stream, nullptr, collect, nullptr);
		auto *audio = avformat_new_stream(muxer, nullptr);
		assert(avcodec_parameters_from_context(audio->codecpar, encoder) >= 0);
		audio->time_base = encoder->time_base;
		assert(avformat_write_header(muxer, nullptr) >= 0);

		auto *frame = av_frame_alloc();
		frame->nb_samples = encoder->frame_size;
		frame->format = encoder->sample_fmt;
		assert(av_channel_layout_copy(&frame->ch_layout, &encoder->ch_layout) == 0);
		assert(av_frame_get_buffer(frame, 0) == 0);
		auto *packet = av_packet_alloc();
		const auto writePackets = [&]()
		{
			while (avcodec_receive_packet(encoder, packet) == 0)
			{
				av_packet_rescale_ts(packet, encoder->time_base, audio->time_base);
				packet->stream_index = audio->index;
				assert(av_interleaved_write_frame(muxer, packet) >= 0);
			}
		};
		for (std::int64_t samples = 0; samples < seconds * 48000LL; samples += frame->nb_samples)
		{
			assert(av_frame_make_writable(frame) == 0);
			std::fill_n(frame->data[0], frame->linesize[0], 0);
			frame->pts = samples;
			assert(avcodec_send_frame(encoder, frame) == 0);
			writePackets();
		}
		assert(avcodec_send_frame(encoder, nullptr) == 0);
		writePackets();
		assert(av_write_trailer(muxer) == 0);

		av_packet_free(&packet);
		av_frame_free(&frame);
		avio_flush(muxer->pb);
		av_freep(&muxer->pb->buffer);
		avio_context_free(&muxer->pb);
		avformat_free_context(muxer);
		avcodec_free_context(&encoder);
		return stream;
	}

	[[nodiscard]] double durationSeconds(const QString& path)
	{
		AVFormatContext *input = nullptr;
		assert(avformat_open_input(&input, path.toUtf8().constData(), nullptr, nullptr) == 0);
		assert(avformat_find_stream_info(input, nullptr) >= 0);
		auto *packet = av_packet_alloc();
		std::int64_t last = 0;
		while (av_read_frame(input, packet) >= 0)
		{
			last = std::max(last, av_rescale_q(packet->pts + packet->duration,
				input->streams[packet->stream_index]->time_base, AV_TIME_BASE_Q));
			av_packet_unref(packet);
		}
		av_packet_free(&packet);
		avformat_close_input(&input);
		return static_cast<double>(last) / AV_TIME_BASE;
	}
}

int main()
{
	QTemporaryDir directory;
	assert(directory.isValid());

	// A broadcaster-side reset: the second half restarts at timestamp zero.
	// Both halves must be in the file, one after the other.
	auto stream = silentTransportStream(4);
	const auto restarted = silentTransportStream(4);
	stream.insert(stream.end(), restarted.begin(), restarted.end());

	const auto path = directory.filePath(QStringLiteral("reset.mkv"));
	MatroskaRecordingWriter writer {QStringLiteral("Reset")};
	assert(writer.open(path));
	for (std::size_t offset = 0; offset < stream.size(); offset += 188 * 64)
	{
		const auto end = std::min(stream.size(), offset + 188 * 64);
		assert(writer.write(std::vector<std::byte>(
			stream.begin() + static_cast<std::ptrdiff_t>(offset),
			stream.begin() + static_cast<std::ptrdiff_t>(end))));
	}
	assert(writer.finish());
	const auto duration = durationSeconds(path);
	assert(duration > 7.5 && duration < 8.5);
}
