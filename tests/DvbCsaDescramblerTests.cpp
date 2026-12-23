#include "DvbCsaDescrambler.hpp"

#include <dvbcsa/dvbcsa.h>

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>

namespace
{
	constexpr std::uint16_t TestPid = 0x0123;
	constexpr std::array<std::byte, 8> TestControlWord {
		std::byte {0x11},
		std::byte {0x22},
		std::byte {0x33},
		std::byte {0x44},
		std::byte {0x55},
		std::byte {0x66},
		std::byte {0x77},
		std::byte {0x88}
	};

	struct KeyDeleter
	{
		void operator()(dvbcsa_key_s *key) const
		{
			dvbcsa_key_free(key);
		}
	};

	struct BitsliceKeyDeleter
	{
		void operator()(dvbcsa_bs_key_s *key) const
		{
			dvbcsa_bs_key_free(key);
		}
	};

	[[nodiscard]] std::array<std::byte, 188> makePacket(
		std::size_t adaptationLength)
	{
		std::array<std::byte, 188> packet {};
		packet[0] = std::byte {0x47};
		packet[1] = static_cast<std::byte>(TestPid >> 8);
		packet[2] = static_cast<std::byte>(TestPid);
		if (adaptationLength == 0)
		{
			packet[3] = std::byte {0x10};
		}
		else
		{
			packet[3] = std::byte {0x30};
			packet[4] = static_cast<std::byte>(adaptationLength);
		}
		const auto payloadOffset = adaptationLength == 0
			? 4
			: 5 + adaptationLength;
		for (std::size_t index = payloadOffset;
			index < packet.size();
			++index)
		{
			packet[index] = static_cast<std::byte>(
				(index * 37 + 19) & 0xff);
		}
		return packet;
	}

	void encryptPacket(
		std::array<std::byte, 188>& packet,
		std::uint32_t parity)
	{
		std::unique_ptr<dvbcsa_key_s, KeyDeleter> key(dvbcsa_key_alloc());
		assert(key);
		dvbcsa_cw_t controlWord {};
		std::memcpy(
			controlWord,
			TestControlWord.data(),
			TestControlWord.size());
		dvbcsa_key_set(controlWord, key.get());
		const auto adaptationControl =
			(std::to_integer<unsigned int>(packet[3]) >> 4) & 0x03U;
		const auto payloadOffset = adaptationControl == 1
			? 4
			: 5 + std::to_integer<std::size_t>(packet[4]);
		dvbcsa_encrypt(
			key.get(),
			reinterpret_cast<unsigned char *>(packet.data() + payloadOffset),
			static_cast<unsigned int>(packet.size() - payloadOffset));
		packet[3] |= static_cast<std::byte>((parity + 2) << 6);
	}

	void testPacket(std::size_t adaptationLength, std::uint32_t parity)
	{
		const auto original = makePacket(adaptationLength);
		auto encrypted = original;
		encryptPacket(encrypted, parity);
		assert(encrypted != original);

		DvbCsaDescrambler descrambler;
		descrambler.setPid(TestPid, 0);
		descrambler.setMode(
			0,
			static_cast<std::uint32_t>(
				DvbCsaDescrambler::Algorithm::Csa));
		assert(descrambler.setControlWord(
			0,
			parity,
			std::span<const std::byte, 8>(TestControlWord)));
		descrambler.descramble(encrypted);
		assert(encrypted == original);
	}

	void testAlternateCsa()
	{
		using EcmKeySetter = void (*)(
			unsigned char,
			const unsigned char *,
			dvbcsa_bs_key_s *);
		const auto ecmKeySetter =
			reinterpret_cast<EcmKeySetter>(
				dlsym(RTLD_DEFAULT, "dvbcsa_bs_key_set_ecm"));
		DvbCsaDescrambler descrambler;
		assert(descrambler.alternateCsaSupported()
			== (ecmKeySetter != nullptr));
		if (ecmKeySetter == nullptr)
		{
			return;
		}

		const auto original = makePacket(0);
		auto encrypted = original;
		std::unique_ptr<dvbcsa_bs_key_s, BitsliceKeyDeleter> key(
			dvbcsa_bs_key_alloc());
		assert(key);
		dvbcsa_cw_t controlWord {};
		std::memcpy(
			controlWord,
			TestControlWord.data(),
			TestControlWord.size());
		ecmKeySetter(4, controlWord, key.get());
		const std::array<dvbcsa_bs_batch_s, 2> batch {
			dvbcsa_bs_batch_s {
				.data = reinterpret_cast<unsigned char *>(
					encrypted.data() + 4),
				.len = 184
			},
			dvbcsa_bs_batch_s {}
		};
		dvbcsa_bs_encrypt(key.get(), batch.data(), 184);
		encrypted[3] = std::byte {0x90};
		assert(encrypted != original);

		descrambler.setPid(TestPid, 0);
		descrambler.setMode(
			0,
			static_cast<std::uint32_t>(
				DvbCsaDescrambler::Algorithm::CsaAlternate));
		assert(descrambler.setControlWord(
			0,
			0,
			std::span<const std::byte, 8>(TestControlWord)));
		descrambler.descramble(encrypted);
		assert(encrypted == original);
	}

	void testRepeatedModePreservesBothParities()
	{
		const auto originalEven = makePacket(0);
		const auto originalOdd = makePacket(7);
		auto encryptedEven = originalEven;
		auto encryptedOdd = originalOdd;
		encryptPacket(encryptedEven, 0);
		encryptPacket(encryptedOdd, 1);

		DvbCsaDescrambler descrambler;
		descrambler.setPid(TestPid, 0);
		descrambler.setMode(
			0,
			static_cast<std::uint32_t>(
				DvbCsaDescrambler::Algorithm::Csa));
		assert(descrambler.setControlWord(
			0,
			0,
			std::span<const std::byte, 8>(TestControlWord)));
		descrambler.setMode(
			0,
			static_cast<std::uint32_t>(
				DvbCsaDescrambler::Algorithm::Csa));
		assert(descrambler.setControlWord(
			0,
			1,
			std::span<const std::byte, 8>(TestControlWord)));

		std::array<std::byte, 376> transportStream;
		std::copy(
			encryptedEven.begin(),
			encryptedEven.end(),
			transportStream.begin());
		std::copy(
			encryptedOdd.begin(),
			encryptedOdd.end(),
			transportStream.begin() + 188);
		descrambler.descramble(transportStream);
		assert(std::ranges::equal(
			std::span(transportStream).first<188>(),
			originalEven));
		assert(std::ranges::equal(
			std::span(transportStream).last<188>(),
			originalOdd));
	}
}

int main()
{
	testPacket(0, 0);
	testPacket(7, 1);
	testAlternateCsa();
	testRepeatedModePreservesBothParities();

	auto encrypted = makePacket(0);
	encryptPacket(encrypted, 0);
	const auto unchanged = encrypted;
	DvbCsaDescrambler descrambler;
	descrambler.descramble(encrypted);
	assert(encrypted == unchanged);

	descrambler.setPid(TestPid, 0);
	descrambler.setMode(0, 99);
	assert(!descrambler.setControlWord(
		0,
		0,
		std::span<const std::byte, 8>(TestControlWord)));
	descrambler.descramble(encrypted);
	assert(encrypted == unchanged);
}
