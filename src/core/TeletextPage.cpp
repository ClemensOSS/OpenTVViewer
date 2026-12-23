#include "opentv/core/TeletextPage.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace
{
	[[nodiscard]] std::uint8_t reverseBits(std::uint8_t value)
	{
		value = static_cast<std::uint8_t>((value >> 4) | (value << 4));
		value = static_cast<std::uint8_t>(
			((value & 0xccU) >> 2) | ((value & 0x33U) << 2));
		return static_cast<std::uint8_t>(
			((value & 0xaaU) >> 1) | ((value & 0x55U) << 1));
	}

	[[nodiscard]] int hammingNibble(std::uint8_t value)
	{
		static constexpr std::array<std::uint8_t, 16> Codewords {
			0x15, 0x02, 0x49, 0x5e,
			0x64, 0x73, 0x38, 0x2f,
			0xd0, 0xc7, 0x8c, 0x9b,
			0xa1, 0xb6, 0xfd, 0xea
		};
		for (auto nibble = 0; nibble < static_cast<int>(Codewords.size());
			++nibble)
		{
			if (std::popcount(static_cast<unsigned int>(
				value ^ Codewords[static_cast<std::size_t>(nibble)])) <= 1)
			{
				return nibble;
			}
		}
		return -1;
	}

	[[nodiscard]] int hammingByte(
		std::uint8_t leastSignificant,
		std::uint8_t mostSignificant)
	{
		const auto low = hammingNibble(leastSignificant);
		const auto high = hammingNibble(mostSignificant);
		return low >= 0 && high >= 0 ? low | (high << 4) : -1;
	}
}

std::vector<opentv::TeletextDataUnit> opentv::inspectTeletextDataUnits(
	std::span<const std::byte> payload)
{
	std::vector<TeletextDataUnit> units;
	if (payload.empty())
	{
		return units;
	}
	for (auto offset = std::size_t {1}; offset + 2 <= payload.size();)
	{
		const auto unitId = std::to_integer<std::uint8_t>(payload[offset]);
		const auto unitSize = std::to_integer<std::uint8_t>(payload[offset + 1]);
		const auto nextOffset = offset + 2 + unitSize;
		if (nextOffset > payload.size())
		{
			break;
		}
		if ((unitId == 0x02 || unitId == 0x03) && unitSize == 0x2c)
		{
			std::array<std::uint8_t, 42> line {};
			for (auto index = std::size_t {0}; index < line.size(); ++index)
			{
				line[index] = reverseBits(
					std::to_integer<std::uint8_t>(payload[offset + 4 + index]));
			}
			const auto magazineAndRow = hammingByte(line[0], line[1]);
			if (magazineAndRow >= 0)
			{
				const auto magazine = (magazineAndRow & 0x07) == 0
					? 8
					: magazineAndRow & 0x07;
				const auto row = magazineAndRow >> 3;
				TeletextDataUnit unit {
					.magazine = magazine,
					.row = row
				};
				if (row == 0)
				{
					const auto page = hammingByte(line[2], line[3]);
					const auto flags1 = hammingByte(line[6], line[7]);
					const auto flags2 = hammingByte(line[8], line[9]);
					const auto tens = (page >> 4) & 0x0f;
					const auto pageUnits = page & 0x0f;
					if (page >= 0 && tens <= 9 && pageUnits <= 9)
					{
						unit.page = magazine * 100 + tens * 10 + pageUnits;
						unit.subtitleHeader = flags1 >= 0
							&& flags2 >= 0
							&& (flags1 & 0x40) == 0
							&& (flags1 & 0x80) != 0
							&& (flags2 & 0x01) != 0;
					}
				}
				else if (row >= 1 && row <= 24)
				{
					unit.hasVisibleText = std::ranges::any_of(
						line.begin() + 2,
						line.end(),
						[](std::uint8_t character)
						{
							character &= 0x7f;
							return character > 0x20 && character != 0x7f;
						});
				}
				units.push_back(unit);
			}
		}
		offset = nextOffset;
	}
	return units;
}

std::optional<int> opentv::detectTeletextSubtitlePage(
	std::span<const std::byte> payload)
{
	for (const auto& unit : inspectTeletextDataUnits(payload))
	{
		if (unit.subtitleHeader)
		{
			return unit.page;
		}
	}
	return std::nullopt;
}
