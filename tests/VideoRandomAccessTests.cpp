#include "VideoRandomAccess.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <initializer_list>

namespace
{
	// A video packet whose payload starts with a start code and this byte.
	std::array<std::uint8_t, 188> packetWithStartCode(std::uint8_t code)
	{
		std::array<std::uint8_t, 188> packet {};
		packet.fill(0xff);
		packet[0] = 0x47;
		packet[1] = 0x41;
		packet[2] = 0x00;
		packet[3] = 0x10;
		// PES header, then the elementary-stream start code.
		const std::initializer_list<std::uint8_t> payload {
			0x00, 0x00, 0x01, 0xe0, 0x00, 0x00, 0x80, 0x80, 0x05,
			0x21, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, code};
		auto offset = 4U;
		for (const auto byte : payload)
		{
			packet[offset++] = byte;
		}
		return packet;
	}

	bool randomAccess(std::uint8_t code, VideoCodec codec)
	{
		const auto packet = packetWithStartCode(code);
		return isVideoRandomAccess(packet.data(), codec);
	}
}

int main()
{
	static_assert(videoCodecForStreamType(0x02) == VideoCodec::Mpeg2);
	static_assert(videoCodecForStreamType(0x1b) == VideoCodec::H264);
	static_assert(videoCodecForStreamType(0x24) == VideoCodec::Hevc);
	static_assert(videoCodecForStreamType(0x06) == VideoCodec::Unknown);

	// MPEG-2 starts at a sequence or GOP header, not at slices whose start
	// codes look like H.264 IDR or HEVC IRAP headers.
	assert(randomAccess(0xb3, VideoCodec::Mpeg2));
	assert(randomAccess(0xb8, VideoCodec::Mpeg2));
	assert(!randomAccess(0x00, VideoCodec::Mpeg2));
	assert(!randomAccess(0x05, VideoCodec::Mpeg2));
	assert(!randomAccess(0x20, VideoCodec::Mpeg2));

	// H.264: IDR slices and sequence parameter sets, but not a non-IDR slice
	// or PPS whose byte falls into the HEVC IRAP range.
	assert(randomAccess(0x65, VideoCodec::H264));
	assert(randomAccess(0x25, VideoCodec::H264));
	assert(randomAccess(0x67, VideoCodec::H264));
	assert(!randomAccess(0x21, VideoCodec::H264));
	assert(!randomAccess(0x41, VideoCodec::H264));
	assert(!randomAccess(0x28, VideoCodec::H264));
	assert(!randomAccess(0x09, VideoCodec::H264));

	// HEVC: IDR_W_RADL (19), CRA (21), not trailing pictures or VPS/SPS.
	assert(randomAccess(0x26, VideoCodec::Hevc));
	assert(randomAccess(0x2a, VideoCodec::Hevc));
	assert(!randomAccess(0x02, VideoCodec::Hevc));
	assert(!randomAccess(0x40, VideoCodec::Hevc));
	assert(!randomAccess(0x2c, VideoCodec::Hevc));

	// Without a stream type, either codec's intra start is accepted.
	assert(randomAccess(0x65, VideoCodec::Unknown));
	assert(randomAccess(0x26, VideoCodec::Unknown));
	assert(!randomAccess(0x41, VideoCodec::Unknown));

	// The adaptation field's random-access indicator is trusted.
	{
		auto packet = packetWithStartCode(0x41);
		packet[3] = 0x30;
		packet[4] = 1;
		packet[5] = 0x40;
		assert(isVideoRandomAccess(packet.data(), VideoCodec::H264));
	}
	// Scrambled packets never qualify.
	{
		auto packet = packetWithStartCode(0x65);
		packet[3] = 0x90;
		assert(!isVideoRandomAccess(packet.data(), VideoCodec::H264));
	}
}
