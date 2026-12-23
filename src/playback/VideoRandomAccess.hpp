#pragma once

#include <cstddef>
#include <cstdint>

// Finds transport-stream packets where video decoding can start: seek points
// in the timeshift cache, and the first packet a backend receives. The test
// depends on the codec, because a start code's following byte means
// different things in MPEG-2, H.264 and HEVC.
enum class VideoCodec
{
	Unknown,
	Mpeg2,
	H264,
	Hevc
};

// The codec for an ISO/IEC 13818-1 stream_type from the PMT.
[[nodiscard]] constexpr VideoCodec videoCodecForStreamType(int streamType)
{
	switch (streamType)
	{
		case 0x01:
		case 0x02:
			return VideoCodec::Mpeg2;
		case 0x1b:
			return VideoCodec::H264;
		case 0x24:
			return VideoCodec::Hevc;
		default:
			return VideoCodec::Unknown;
	}
}

// Whether a start code followed by this byte begins a picture that a decoder
// can start from. MPEG-2 starts at a sequence or GOP header; H.264 at an IDR
// slice or a sequence parameter set, which encoders repeat before each
// intra picture; HEVC at an IRAP picture (BLA, IDR or CRA).
[[nodiscard]] constexpr bool isVideoRandomAccessStartCode(
	std::uint8_t code,
	VideoCodec codec)
{
	switch (codec)
	{
		case VideoCodec::Mpeg2:
			return code == 0xb3 || code == 0xb8;
		case VideoCodec::H264:
		{
			// The forbidden bit must be clear.
			const auto type = code & 0x1fU;
			return (code & 0x80U) == 0 && (type == 5 || type == 7);
		}
		case VideoCodec::Hevc:
		{
			const auto type = (code >> 1U) & 0x3fU;
			return (code & 0x80U) == 0 && type >= 16 && type <= 21;
		}
		case VideoCodec::Unknown:
			break;
	}
	// Without a stream type, accept an H.264 IDR slice or an HEVC IRAP
	// picture, as the stream may be either.
	return (code & 0x1fU) == 5 || (((code >> 1U) & 0x3fU) >= 16 && ((code >> 1U) & 0x3fU) <= 21);
}

// Tests one 188-byte packet of the video PID. A set random-access indicator
// in the adaptation field is trusted; otherwise the payload is searched for
// a start code that begins a random-access picture. Scrambled packets never
// qualify.
[[nodiscard]] inline bool isVideoRandomAccess(
	const std::uint8_t *packet,
	VideoCodec codec)
{
	constexpr std::size_t PacketSize = 188;
	if ((packet[3] & 0xc0U) != 0)
	{
		return false;
	}
	const auto adaptationControl = (packet[3] >> 4U) & 0x03U;
	std::size_t payloadOffset = 4;
	if (adaptationControl == 2 || adaptationControl == 3)
	{
		const auto adaptationSize = static_cast<std::size_t>(packet[4]);
		if (adaptationSize >= 1 && (packet[5] & 0x40U) != 0)
		{
			return true;
		}
		payloadOffset += 1 + adaptationSize;
	}
	if (adaptationControl == 0
		|| adaptationControl == 2
		|| payloadOffset >= PacketSize)
	{
		return false;
	}
	for (auto offset = payloadOffset; offset + 3 < PacketSize; ++offset)
	{
		if (packet[offset] == 0 && packet[offset + 1] == 0 && packet[offset + 2] == 1
			&& isVideoRandomAccessStartCode(packet[offset + 3], codec))
		{
			return true;
		}
	}
	return false;
}
