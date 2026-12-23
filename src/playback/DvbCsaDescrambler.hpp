#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <vector>

struct dvbcsa_bs_key_s;

class DvbCsaDescrambler final
{
public:
	enum class Algorithm : std::uint32_t
	{
		Csa = 0,
		CsaAlternate = 3
	};

	DvbCsaDescrambler();
	~DvbCsaDescrambler();

	DvbCsaDescrambler(const DvbCsaDescrambler&) = delete;
	DvbCsaDescrambler& operator=(const DvbCsaDescrambler&) = delete;

	void reset();
	void setPid(std::uint16_t pid, std::int32_t index);
	void setMode(std::uint32_t index, std::uint32_t algorithm);
	bool setControlWord(
		std::uint32_t index,
		std::uint32_t parity,
		std::span<const std::byte, 8> controlWord);
	void descramble(std::span<std::byte> transportStream);

	[[nodiscard]] bool alternateCsaSupported() const;

private:
	using EcmKeySetter = void (*)(
		unsigned char,
		const unsigned char *,
		dvbcsa_bs_key_s *);

	struct KeyDeleter
	{
		void operator()(dvbcsa_bs_key_s *key) const;
	};

	struct Slot
	{
		std::array<std::unique_ptr<dvbcsa_bs_key_s, KeyDeleter>, 2> keys;
		std::array<bool, 2> ready {};
		Algorithm algorithm {Algorithm::Csa};
		bool supported {true};
	};

	[[nodiscard]] Slot& ensureSlot(std::uint32_t index);

	mutable std::mutex _mutex;
	std::unordered_map<std::uint16_t, std::uint32_t> _pidIndexes;
	std::unordered_map<std::uint32_t, Slot> _slots;
	EcmKeySetter _ecmKeySetter {};
};
