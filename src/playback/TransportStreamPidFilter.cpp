#include "TransportStreamPidFilter.hpp"

#include <algorithm>
#include <cstring>

namespace
{
	[[nodiscard]] std::uint32_t mpegCrc32(
		const std::uint8_t *data,
		std::size_t size)
	{
		auto crc = std::uint32_t {0xffffffff};
		for (std::size_t index = 0; index < size; ++index)
		{
			crc ^= static_cast<std::uint32_t>(data[index]) << 24;
			for (int bit = 0; bit < 8; ++bit)
			{
				crc = (crc & 0x80000000U) != 0
					? (crc << 1) ^ 0x04c11db7U
					: crc << 1;
			}
		}
		return crc;
	}
}

void TransportStreamPidFilter::reset(
	const PlaybackServiceSelection& service,
	TransportStreamStartMode startMode,
	bool keepAudioBeforeVideoStart)
{
	const std::scoped_lock lock {_mutex};
	_pending.clear();
	_startupPat.clear();
	_startupPmt.clear();
	_startupStreams.clear();
	_startupStreamBegun.fill(false);
	_consumedBytes = 0;
	_videoStartSkipBytes = service.videoStartSkipBytes;
	_keepAudioBeforeVideoStart = keepAudioBeforeVideoStart;
	_allowed.fill(false);
	_serviceId = service.serviceId;
	_pmtPid = service.pmtPid;
	_videoPid = service.videoPid;
	_videoCodec = videoCodecForStreamType(service.videoStreamType);
	const auto hasAudio =
		service.audioPid >= 0 || !service.audioPids.empty();
	_enabled =
		service.pmtPid >= 0
			&& service.pcrPid >= 0
			&& hasAudio
			&& (!service.expectsVideo || service.videoPid >= 0);
	_startMode = startMode;
	_waitingForVideoStart =
		_enabled
		&& service.expectsVideo
		&& startMode != TransportStreamStartMode::Immediate;
	if (!_enabled)
	{
		return;
	}
	allow(0);
	allow(service.pmtPid);
	allow(service.pcrPid);
	allow(service.videoPid);
	if (service.audioPids.empty())
	{
		allow(service.audioPid);
	}
	else
	{
		for (const auto audioPid : service.audioPids)
		{
			allow(audioPid);
		}
	}
	for (const auto streamPid : service.streamPids)
	{
		allow(streamPid);
	}
}

bool TransportStreamPidFilter::enabled() const
{
	return _enabled;
}

bool TransportStreamPidFilter::allows(int pid) const
{
	const std::scoped_lock lock {_mutex};
	return pid >= 0
		&& pid < static_cast<int>(_allowed.size())
		&& _allowed[static_cast<std::size_t>(pid)];
}

bool TransportStreamPidFilter::waitingForVideoStart() const
{
	const std::scoped_lock lock {_mutex};
	return _waitingForVideoStart;
}

std::vector<std::byte> TransportStreamPidFilter::filter(
	std::span<const std::byte> data)
{
	const std::scoped_lock lock {_mutex};
	const auto *begin = reinterpret_cast<const std::uint8_t *>(
		data.data());
	_pending.insert(_pending.end(), begin, begin + data.size());

	std::vector<std::byte> filtered;
	filtered.reserve(data.size());
	std::size_t offset = 0;
	while (_pending.size() - offset >= PacketSize)
	{
		if (_pending[offset] != SyncByte)
		{
			++offset;
			continue;
		}
		const auto pid =
			(static_cast<int>(_pending[offset + 1] & 0x1f) << 8)
			| _pending[offset + 2];
		if (_allowed[static_cast<std::size_t>(pid)])
		{
			const auto *packet = _pending.data() + offset;
			auto rewrittenPat =
				std::array<std::uint8_t, PacketSize> {};
			if (pid == 0)
			{
				rewrittenPat = programAssociation(packet);
				packet = rewrittenPat.data();
			}
			if (_waitingForVideoStart)
			{
				if (pid == 0)
				{
					rememberProgramTable(_startupPat, packet);
				}
				else if (pid == _pmtPid)
				{
					rememberProgramTable(_startupPmt, packet);
				}
				else if (pid == _videoPid)
				{
					if (_consumedBytes + offset >= _videoStartSkipBytes
						&& isVideoStart(packet))
					{
						_waitingForVideoStart = false;
						appendStartup(filtered, packet);
						_startupStreams.clear();
					}
				}
				else if (_keepAudioBeforeVideoStart)
				{
					// Keep whole PES packets: start each stream at its next
					// payload unit start.
					if ((packet[1] & 0x40) != 0)
					{
						_startupStreamBegun[static_cast<std::size_t>(pid)] = true;
					}
					if (_startupStreams.size() + PacketSize > MaximumStartupStreamBytes)
					{
						// Waiting too long: start over with newer packets.
						_startupStreams.clear();
						_startupStreamBegun.fill(false);
					}
					else if (_startupStreamBegun[static_cast<std::size_t>(pid)])
					{
						_startupStreams.insert(
							_startupStreams.end(), packet, packet + PacketSize);
					}
				}
			}
			else
			{
				appendPacket(filtered, packet);
			}
		}
		offset += PacketSize;
	}
	if (offset > 0)
	{
		_pending.erase(
			_pending.begin(),
			_pending.begin() + static_cast<std::ptrdiff_t>(offset));
		_consumedBytes += offset;
	}
	return filtered;
}

std::vector<std::byte> TransportStreamPidFilter::takePendingBytes()
{
	const std::scoped_lock lock {_mutex};
	const auto *begin = reinterpret_cast<const std::byte *>(_pending.data());
	std::vector<std::byte> pending {begin, begin + _pending.size()};
	_pending.clear();
	return pending;
}

void TransportStreamPidFilter::allowAudio(int pid)
{
	const std::scoped_lock lock {_mutex};
	allow(pid);
}

void TransportStreamPidFilter::allowStream(int pid)
{
	const std::scoped_lock lock {_mutex};
	allow(pid);
}

void TransportStreamPidFilter::allow(int pid)
{
	if (pid >= 0 && pid < static_cast<int>(_allowed.size()))
	{
		_allowed[static_cast<std::size_t>(pid)] = true;
	}
}

std::array<std::uint8_t, TransportStreamPidFilter::PacketSize>
TransportStreamPidFilter::programAssociation(
	const std::uint8_t *source) const
{
	std::array<std::uint8_t, PacketSize> packet;
	packet.fill(0xff);
	packet[0] = SyncByte;
	packet[1] = 0x40;
	packet[2] = 0x00;
	packet[3] = static_cast<std::uint8_t>(0x10 | (source[3] & 0x0f));
	packet[4] = 0x00;
	packet[5] = 0x00;
	packet[6] = 0xb0;
	packet[7] = 0x0d;
	packet[8] = 0x00;
	packet[9] = 0x01;
	packet[10] = 0xc1;
	packet[11] = 0x00;
	packet[12] = 0x00;
	packet[13] = static_cast<std::uint8_t>((_serviceId >> 8) & 0xff);
	packet[14] = static_cast<std::uint8_t>(_serviceId & 0xff);
	packet[15] = static_cast<std::uint8_t>(
		0xe0 | ((_pmtPid >> 8) & 0x1f));
	packet[16] = static_cast<std::uint8_t>(_pmtPid & 0xff);
	const auto crc = mpegCrc32(packet.data() + 5, 12);
	packet[17] = static_cast<std::uint8_t>(crc >> 24);
	packet[18] = static_cast<std::uint8_t>(crc >> 16);
	packet[19] = static_cast<std::uint8_t>(crc >> 8);
	packet[20] = static_cast<std::uint8_t>(crc);
	return packet;
}

bool TransportStreamPidFilter::isVideoStart(
	const std::uint8_t *packet) const
{
	if ((packet[1] & 0x80) != 0 || (packet[3] & 0xc0) != 0)
	{
		return false;
	}
	if (_startMode == TransportStreamStartMode::VideoPayloadUnit)
	{
		const auto adaptationControl = (packet[3] >> 4) & 0x03;
		return (packet[1] & 0x40) != 0
			&& (adaptationControl == 1 || adaptationControl == 3);
	}
	return _startMode == TransportStreamStartMode::VideoRandomAccess
		&& isVideoRandomAccess(packet, _videoCodec);
}

void TransportStreamPidFilter::appendStartup(
	std::vector<std::byte>& destination,
	const std::uint8_t *videoPacket) const
{
	for (std::size_t offset = 0;
		offset + PacketSize <= _startupPat.size();
		offset += PacketSize)
	{
		appendPacket(destination, _startupPat.data() + offset);
	}
	for (std::size_t offset = 0;
		offset + PacketSize <= _startupPmt.size();
		offset += PacketSize)
	{
		appendPacket(destination, _startupPmt.data() + offset);
	}
	for (std::size_t offset = 0;
		offset + PacketSize <= _startupStreams.size();
		offset += PacketSize)
	{
		appendPacket(destination, _startupStreams.data() + offset);
	}
	appendPacket(destination, videoPacket);
}

void TransportStreamPidFilter::rememberProgramTable(
	std::vector<std::uint8_t>& table,
	const std::uint8_t *packet)
{
	if ((packet[1] & 0x40) != 0)
	{
		table.clear();
	}
	if (table.size() < 32 * PacketSize)
	{
		table.insert(table.end(), packet, packet + PacketSize);
	}
}

void TransportStreamPidFilter::appendPacket(
	std::vector<std::byte>& destination,
	const std::uint8_t *packet) const
{
	const auto *bytes = reinterpret_cast<const std::byte *>(packet);
	destination.insert(destination.end(), bytes, bytes + PacketSize);
}
