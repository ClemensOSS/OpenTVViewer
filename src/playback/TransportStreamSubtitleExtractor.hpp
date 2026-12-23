#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

struct SubtitlePesPacket
{
	std::vector<std::byte> payload;
	std::optional<std::int64_t> presentationTimestampMicroseconds;
};

// Continues 33-bit PES timestamps past their wrap, as the demuxers do for
// audio and video, so cues keep their place on the same timeline.
class PresentationTimestampUnwrapper final
{
public:
	void reset()
	{
		_last.reset();
		_offset = 0;
	}

	[[nodiscard]] std::int64_t unwrap(std::int64_t timestamp)
	{
		constexpr std::int64_t Wrap = 1LL << 33;
		if (_last.has_value() && *_last - timestamp > Wrap / 2)
		{
			_offset += Wrap;
		}
		else if (_last.has_value() && timestamp - *_last > Wrap / 2 && _offset >= Wrap)
		{
			// A late timestamp from before the wrap.
			return timestamp + _offset - Wrap;
		}
		_last = timestamp;
		return timestamp + _offset;
	}

private:
	std::optional<std::int64_t> _last;
	std::int64_t _offset {};
};

class TransportStreamSubtitleExtractor final
{
public:
	void reset(int pid);
	[[nodiscard]] std::vector<SubtitlePesPacket> push(
		std::span<const std::byte> transportStream);

private:
	void appendPayload(
		bool payloadUnitStart,
		std::span<const std::byte> payload,
		std::vector<SubtitlePesPacket>& packets);
	void finishPacket(std::vector<SubtitlePesPacket>& packets);

	std::vector<std::byte> _pendingTransportStream;
	std::vector<std::byte> _pesData;
	std::size_t _expectedPesSize {};
	PresentationTimestampUnwrapper _timestamps;
	int _pid {-1};
};

class TransportStreamTimestampExtractor final
{
public:
	void reset(int pid);
	[[nodiscard]] std::vector<std::int64_t> push(
		std::span<const std::byte> transportStream);

private:
	std::vector<std::byte> _pendingTransportStream;
	PresentationTimestampUnwrapper _timestamps;
	int _pid {-1};
};

class TransportStreamSubtitleBootstrapBuffer final
{
public:
	explicit TransportStreamSubtitleBootstrapBuffer(
		std::size_t maximumBytesPerPid = 1024U * 1024U);

	void clear();
	void ignorePid(int pid);
	void push(std::span<const std::byte> transportStream);
	[[nodiscard]] std::vector<std::byte> snapshot(
		int pid,
		std::size_t maximumBytes = 0) const;

private:
	static constexpr std::size_t PacketSize = 188;

	struct PidPackets
	{
		std::deque<std::array<std::byte, PacketSize>> packets;
		std::size_t size {};
	};

	mutable std::mutex _mutex;
	std::unordered_map<int, PidPackets> _packetsByPid;
	std::array<bool, 8192> _ignoredPids {};
	std::vector<std::byte> _pendingTransportStream;
	std::size_t _maximumBytesPerPid {};
};
