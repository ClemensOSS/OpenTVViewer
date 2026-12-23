#include "DvbCsaDescrambler.hpp"

#include <dvbcsa/dvbcsa.h>

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <utility>

namespace
{
	constexpr std::size_t TransportStreamPacketSize = 188;
	constexpr std::size_t TransportStreamHeaderSize = 4;
	constexpr unsigned char AlternateEcm = 4;

	[[nodiscard]] std::size_t payloadOffset(
		std::span<const std::byte, TransportStreamPacketSize> packet)
	{
		const auto adaptationControl =
			(std::to_integer<unsigned int>(packet[3]) >> 4) & 0x03U;
		if (adaptationControl == 1)
		{
			return TransportStreamHeaderSize;
		}
		if (adaptationControl != 3)
		{
			return TransportStreamPacketSize;
		}
		const auto adaptationLength =
			std::to_integer<std::size_t>(packet[4]);
		const auto offset = TransportStreamHeaderSize + 1 + adaptationLength;
		return offset <= TransportStreamPacketSize
			? offset
			: TransportStreamPacketSize;
	}
}

DvbCsaDescrambler::DvbCsaDescrambler()
	: _ecmKeySetter(reinterpret_cast<EcmKeySetter>(
		dlsym(RTLD_DEFAULT, "dvbcsa_bs_key_set_ecm")))
{
}

DvbCsaDescrambler::~DvbCsaDescrambler() = default;

void DvbCsaDescrambler::KeyDeleter::operator()(dvbcsa_bs_key_s *key) const
{
	if (key != nullptr)
	{
		dvbcsa_bs_key_free(key);
	}
}

void DvbCsaDescrambler::reset()
{
	const std::scoped_lock lock(_mutex);
	_pidIndexes.clear();
	_slots.clear();
}

void DvbCsaDescrambler::setPid(std::uint16_t pid, std::int32_t index)
{
	const std::scoped_lock lock(_mutex);
	if (index < 0)
	{
		_pidIndexes.erase(pid);
		return;
	}
	_pidIndexes[pid] = static_cast<std::uint32_t>(index);
	static_cast<void>(ensureSlot(static_cast<std::uint32_t>(index)));
}

void DvbCsaDescrambler::setMode(
	std::uint32_t index,
	std::uint32_t algorithm)
{
	const std::scoped_lock lock(_mutex);
	auto& slot = ensureSlot(index);
	if (algorithm == static_cast<std::uint32_t>(Algorithm::Csa))
	{
		if (slot.algorithm == Algorithm::Csa && slot.supported)
		{
			return;
		}
		slot.ready = {};
		slot.algorithm = Algorithm::Csa;
		slot.supported = true;
		return;
	}
	if (algorithm == static_cast<std::uint32_t>(Algorithm::CsaAlternate))
	{
		const auto supported = _ecmKeySetter != nullptr;
		if (slot.algorithm == Algorithm::CsaAlternate
			&& slot.supported == supported)
		{
			return;
		}
		slot.ready = {};
		slot.algorithm = Algorithm::CsaAlternate;
		slot.supported = supported;
		return;
	}
	slot.ready = {};
	slot.supported = false;
}

bool DvbCsaDescrambler::setControlWord(
	std::uint32_t index,
	std::uint32_t parity,
	std::span<const std::byte, 8> controlWord)
{
	if (parity > 1)
	{
		return false;
	}

	const std::scoped_lock lock(_mutex);
	auto& slot = ensureSlot(index);
	if (!slot.supported)
	{
		return false;
	}
	if (!slot.keys[parity])
	{
		slot.keys[parity].reset(dvbcsa_bs_key_alloc());
	}
	if (!slot.keys[parity])
	{
		return false;
	}

	dvbcsa_cw_t key {};
	std::memcpy(key, controlWord.data(), sizeof(key));
	if (slot.algorithm == Algorithm::CsaAlternate)
	{
		if (_ecmKeySetter != nullptr)
		{
			_ecmKeySetter(AlternateEcm, key, slot.keys[parity].get());
		}
		else
		{
			return false;
		}
	}
	else
	{
		dvbcsa_bs_key_set(key, slot.keys[parity].get());
	}
	slot.ready[parity] = true;
	return true;
}

void DvbCsaDescrambler::descramble(std::span<std::byte> transportStream)
{
	struct PacketGroup
	{
		std::uint32_t index {};
		std::uint32_t parity {};
		std::vector<dvbcsa_bs_batch_s> packets;
	};

	const std::scoped_lock lock(_mutex);
	std::vector<PacketGroup> groups;
	for (std::size_t offset = 0;
		offset + TransportStreamPacketSize <= transportStream.size();
		offset += TransportStreamPacketSize)
	{
		auto packet = transportStream.subspan(
			offset,
			TransportStreamPacketSize);
		if (packet[0] != std::byte {0x47})
		{
			continue;
		}
		const auto scramblingControl =
			(std::to_integer<unsigned int>(packet[3]) >> 6) & 0x03U;
		if (scramblingControl != 2 && scramblingControl != 3)
		{
			continue;
		}
		const auto pid = static_cast<std::uint16_t>(
			((std::to_integer<unsigned int>(packet[1]) & 0x1fU) << 8)
			| std::to_integer<unsigned int>(packet[2]));
		const auto mappedIndex = _pidIndexes.find(pid);
		if (mappedIndex == _pidIndexes.end())
		{
			continue;
		}
		const auto slot = _slots.find(mappedIndex->second);
		const auto parity = scramblingControl - 2;
		if (slot == _slots.end()
			|| !slot->second.supported
			|| !slot->second.ready[parity])
		{
			continue;
		}
		auto fixedPacket = std::span<std::byte, TransportStreamPacketSize>(
			packet.data(),
			TransportStreamPacketSize);
		const auto payload = payloadOffset(fixedPacket);
		if (payload >= TransportStreamPacketSize)
		{
			continue;
		}

		auto group = std::ranges::find_if(
			groups,
			[index = mappedIndex->second, parity](const PacketGroup& candidate)
			{
				return candidate.index == index && candidate.parity == parity;
			});
		if (group == groups.end())
		{
			groups.push_back(PacketGroup {
				.index = mappedIndex->second,
				.parity = parity
			});
			group = std::prev(groups.end());
		}
		group->packets.push_back(dvbcsa_bs_batch_s {
			.data = reinterpret_cast<unsigned char *>(packet.data() + payload),
			.len = static_cast<unsigned int>(
				TransportStreamPacketSize - payload)
		});
	}

	const auto maximumBatchSize = dvbcsa_bs_batch_size();
	for (auto& group : groups)
	{
		auto& slot = _slots.at(group.index);
		for (std::size_t offset = 0;
			offset < group.packets.size();
			offset += maximumBatchSize)
		{
			const auto count = std::min<std::size_t>(
				maximumBatchSize,
				group.packets.size() - offset);
			std::vector<dvbcsa_bs_batch_s> batch;
			batch.reserve(count + 1);
			batch.insert(
				batch.end(),
				group.packets.begin() + static_cast<std::ptrdiff_t>(offset),
				group.packets.begin()
					+ static_cast<std::ptrdiff_t>(offset + count));
			batch.push_back({});
			dvbcsa_bs_decrypt(
				slot.keys[group.parity].get(),
				batch.data(),
				184);
		}
		for (const auto& packet : group.packets)
		{
			auto *header = packet.data
				- (TransportStreamPacketSize - packet.len);
			header[3] &= 0x3f;
		}
	}
}

bool DvbCsaDescrambler::alternateCsaSupported() const
{
	return _ecmKeySetter != nullptr;
}

DvbCsaDescrambler::Slot& DvbCsaDescrambler::ensureSlot(
	std::uint32_t index)
{
	return _slots.try_emplace(index).first->second;
}
