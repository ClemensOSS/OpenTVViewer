#include "TransportStreamSubtitleExtractor.hpp"
#include "opentv/core/PesPacket.hpp"

#include <algorithm>

namespace
{
	constexpr std::size_t TransportPacketSize = 188;
	constexpr std::uint8_t SyncByte = 0x47;

	[[nodiscard]] std::uint8_t value(std::byte byte)
	{
		return std::to_integer<std::uint8_t>(byte);
	}

	// The PES timestamp in 90 kHz ticks, before unwrapping.
	[[nodiscard]] std::optional<std::int64_t> presentationTimestamp(
		std::span<const std::byte> packet)
	{
		if (packet.size() < 14
			|| (value(packet[7]) & 0x80U) == 0
			|| value(packet[8]) < 5)
		{
			return std::nullopt;
		}
		const auto timestamp =
			(static_cast<std::uint64_t>(value(packet[9]) & 0x0eU) << 29)
			| (static_cast<std::uint64_t>(value(packet[10])) << 22)
			| (static_cast<std::uint64_t>(value(packet[11]) & 0xfeU) << 14)
			| (static_cast<std::uint64_t>(value(packet[12])) << 7)
			| (value(packet[13]) >> 1);
		return static_cast<std::int64_t>(timestamp);
	}

	[[nodiscard]] std::int64_t microseconds(std::int64_t ticks)
	{
		return ticks * 1'000'000 / 90'000;
	}
}

void TransportStreamSubtitleExtractor::reset(int pid)
{
	_pid = pid >= 0 && pid < 0x1fff ? pid : -1;
	_pendingTransportStream.clear();
	_pesData.clear();
	_expectedPesSize = 0;
	_timestamps.reset();
}

std::vector<SubtitlePesPacket> TransportStreamSubtitleExtractor::push(
	std::span<const std::byte> transportStream)
{
	std::vector<SubtitlePesPacket> packets;
	if (_pid < 0)
	{
		return packets;
	}
	_pendingTransportStream.insert(
		_pendingTransportStream.end(),
		transportStream.begin(),
		transportStream.end());
	std::size_t offset = 0;
	while (offset + TransportPacketSize <= _pendingTransportStream.size())
	{
		if (value(_pendingTransportStream[offset]) != SyncByte)
		{
			++offset;
			continue;
		}
		const auto packet = std::span {_pendingTransportStream}.subspan(
			offset,
			TransportPacketSize);
		offset += TransportPacketSize;
		const auto pid = ((value(packet[1]) & 0x1fU) << 8)
			| value(packet[2]);
		if (pid != static_cast<unsigned int>(_pid) || (value(packet[3]) & 0xc0U) != 0)
		{
			continue;
		}
		const auto adaptationControl = (value(packet[3]) >> 4) & 0x03U;
		if (adaptationControl == 0 || adaptationControl == 2)
		{
			continue;
		}
		auto payloadOffset = std::size_t {4};
		if (adaptationControl == 3)
		{
			payloadOffset += 1 + value(packet[4]);
		}
		if (payloadOffset >= packet.size())
		{
			continue;
		}
		appendPayload(
			(value(packet[1]) & 0x40U) != 0,
			packet.subspan(payloadOffset),
			packets);
	}
	_pendingTransportStream.erase(
		_pendingTransportStream.begin(),
		_pendingTransportStream.begin() + static_cast<std::ptrdiff_t>(offset));
	return packets;
}

void TransportStreamSubtitleExtractor::appendPayload(
	bool payloadUnitStart,
	std::span<const std::byte> payload,
	std::vector<SubtitlePesPacket>& packets)
{
	if (payloadUnitStart)
	{
		_pesData.clear();
		_expectedPesSize = 0;
	}
	else if (_pesData.empty())
	{
		return;
	}
	_pesData.insert(_pesData.end(), payload.begin(), payload.end());
	if (_pesData.size() >= 6 && _expectedPesSize == 0)
	{
		_expectedPesSize = opentv::privateStreamPesPacketSize(_pesData);
		if (_expectedPesSize == 0)
		{
			_pesData.clear();
			return;
		}
	}
	if (_expectedPesSize > 0 && _pesData.size() >= _expectedPesSize)
	{
		_pesData.resize(_expectedPesSize);
		finishPacket(packets);
		_pesData.clear();
		_expectedPesSize = 0;
	}
}

void TransportStreamSubtitleExtractor::finishPacket(
	std::vector<SubtitlePesPacket>& packets)
{
	if (_pesData.size() < 9)
	{
		return;
	}
	const auto payloadOffset = std::size_t {9} + value(_pesData[8]);
	if (payloadOffset >= _pesData.size())
	{
		return;
	}
	packets.push_back({
		.payload = std::vector<std::byte> {
			_pesData.begin() + static_cast<std::ptrdiff_t>(payloadOffset),
			_pesData.end()
		},
		.presentationTimestampMicroseconds = [this]() -> std::optional<std::int64_t>
		{
			const auto timestamp = presentationTimestamp(_pesData);
			return timestamp ? std::optional {microseconds(_timestamps.unwrap(*timestamp))}
				: std::nullopt;
		}()
	});
}

void TransportStreamTimestampExtractor::reset(int pid)
{
	_pid = pid >= 0 && pid < 0x1fff ? pid : -1;
	_pendingTransportStream.clear();
	_timestamps.reset();
}

std::vector<std::int64_t> TransportStreamTimestampExtractor::push(
	std::span<const std::byte> transportStream)
{
	std::vector<std::int64_t> timestamps;
	if (_pid < 0)
	{
		return timestamps;
	}
	_pendingTransportStream.insert(
		_pendingTransportStream.end(),
		transportStream.begin(),
		transportStream.end());
	std::size_t offset = 0;
	while (offset + TransportPacketSize <= _pendingTransportStream.size())
	{
		if (value(_pendingTransportStream[offset]) != SyncByte)
		{
			++offset;
			continue;
		}
		const auto packet = std::span {_pendingTransportStream}.subspan(
			offset,
			TransportPacketSize);
		offset += TransportPacketSize;
		const auto pid = ((value(packet[1]) & 0x1fU) << 8)
			| value(packet[2]);
		if (pid != static_cast<unsigned int>(_pid)
			|| (value(packet[1]) & 0x40U) == 0
			|| (value(packet[3]) & 0xc0U) != 0)
		{
			continue;
		}
		const auto adaptationControl = (value(packet[3]) >> 4) & 0x03U;
		if (adaptationControl == 0 || adaptationControl == 2)
		{
			continue;
		}
		auto payloadOffset = std::size_t {4};
		if (adaptationControl == 3)
		{
			payloadOffset += 1 + value(packet[4]);
		}
		if (payloadOffset >= packet.size())
		{
			continue;
		}
		if (const auto timestamp = presentationTimestamp(
				packet.subspan(payloadOffset)))
		{
			timestamps.push_back(microseconds(_timestamps.unwrap(*timestamp)));
		}
	}
	_pendingTransportStream.erase(
		_pendingTransportStream.begin(),
		_pendingTransportStream.begin() + static_cast<std::ptrdiff_t>(offset));
	return timestamps;
}

TransportStreamSubtitleBootstrapBuffer::TransportStreamSubtitleBootstrapBuffer(
	std::size_t maximumBytesPerPid)
	: _maximumBytesPerPid(maximumBytesPerPid)
{
}

void TransportStreamSubtitleBootstrapBuffer::clear()
{
	const std::scoped_lock lock {_mutex};
	_packetsByPid.clear();
	_pendingTransportStream.clear();
	_ignoredPids.fill(false);
}

void TransportStreamSubtitleBootstrapBuffer::ignorePid(int pid)
{
	if (pid < 0 || pid >= static_cast<int>(_ignoredPids.size()))
	{
		return;
	}
	const std::scoped_lock lock {_mutex};
	_ignoredPids[static_cast<std::size_t>(pid)] = true;
	_packetsByPid.erase(pid);
}

void TransportStreamSubtitleBootstrapBuffer::push(
	std::span<const std::byte> transportStream)
{
	if (transportStream.empty() || _maximumBytesPerPid < TransportPacketSize)
	{
		return;
	}
	const std::scoped_lock lock {_mutex};
	_pendingTransportStream.insert(
		_pendingTransportStream.end(),
		transportStream.begin(),
		transportStream.end());
	std::size_t offset = 0;
	while (offset + TransportPacketSize <= _pendingTransportStream.size())
	{
		if (value(_pendingTransportStream[offset]) != SyncByte)
		{
			++offset;
			continue;
		}
		const auto packet = std::span {_pendingTransportStream}.subspan(
			offset,
			TransportPacketSize);
		offset += TransportPacketSize;
		const auto pid = ((value(packet[1]) & 0x1fU) << 8)
			| value(packet[2]);
		if (pid == 0x1fff
			|| _ignoredPids[static_cast<std::size_t>(pid)])
		{
			continue;
		}
		auto& stored = _packetsByPid[pid];
		std::array<std::byte, TransportPacketSize> storedPacket;
		std::copy(packet.begin(), packet.end(), storedPacket.begin());
		stored.packets.push_back(std::move(storedPacket));
		stored.size += TransportPacketSize;
		while (stored.size > _maximumBytesPerPid)
		{
			stored.packets.pop_front();
			stored.size -= TransportPacketSize;
		}
	}
	_pendingTransportStream.erase(
		_pendingTransportStream.begin(),
		_pendingTransportStream.begin() + static_cast<std::ptrdiff_t>(offset));
}

std::vector<std::byte> TransportStreamSubtitleBootstrapBuffer::snapshot(
	int pid,
	std::size_t maximumBytes) const
{
	const std::scoped_lock lock {_mutex};
	std::vector<std::byte> transportStream;
	if (pid < 0 || pid >= 0x1fff)
	{
		return transportStream;
	}
	const auto stored = _packetsByPid.find(pid);
	if (stored == _packetsByPid.end())
	{
		return transportStream;
	}
	const auto maximumPackets = maximumBytes > 0
		? std::max<std::size_t>(1, maximumBytes / TransportPacketSize)
		: stored->second.packets.size();
	const auto packetCount = std::min(
		stored->second.packets.size(),
		maximumPackets);
	transportStream.reserve(packetCount * TransportPacketSize);
	const auto firstPacket = stored->second.packets.end()
		- static_cast<std::ptrdiff_t>(packetCount);
	for (auto packet = firstPacket;
		packet != stored->second.packets.end();
		++packet)
	{
		transportStream.insert(
			transportStream.end(),
			packet->begin(),
			packet->end());
	}
	return transportStream;
}
