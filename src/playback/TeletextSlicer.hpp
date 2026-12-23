#pragma once

#ifdef OPENTV_HAS_ZVBI

#include <libzvbi.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace teletext
{
	[[nodiscard]] inline int decimalPageNumber(int pageNumber)
	{
		const auto magazine = (pageNumber >> 8) & 0x0f;
		const auto tens = (pageNumber >> 4) & 0x0f;
		const auto units = pageNumber & 0x0f;
		return (magazine == 0 ? 8 : magazine) * 100 + tens * 10 + units;
	}

	[[nodiscard]] inline int encodedPageNumber(int page)
	{
		const auto magazine = page / 100;
		const auto tens = (page / 10) % 10;
		const auto units = page % 10;
		return (magazine == 8 ? 0 : magazine) << 8
			| tens << 4
			| units;
	}

	[[nodiscard]] inline std::optional<vbi_sliced> slicedLine(
		std::span<const std::byte> payload,
		std::size_t offset)
	{
		const auto unitId = std::to_integer<std::uint8_t>(payload[offset]);
		const auto unitSize = std::to_integer<std::uint8_t>(payload[offset + 1]);
		if ((unitId != 0x02 && unitId != 0x03) || unitSize != 0x2c)
		{
			return std::nullopt;
		}
		vbi_sliced slice {};
		const auto lineOffset =
			std::to_integer<std::uint8_t>(payload[offset + 2]) & 0x1f;
		const auto fieldParity =
			std::to_integer<std::uint8_t>(payload[offset + 2]) & 0x20;
		slice.id = VBI_SLICED_TELETEXT_B;
		slice.line = lineOffset > 0
			? lineOffset + (fieldParity ? 0 : 313)
			: 0;
		for (auto index = std::size_t {0}; index < 42; ++index)
		{
			slice.data[index] = static_cast<std::uint8_t>(vbi_rev8(
				std::to_integer<std::uint8_t>(payload[offset + 4 + index])));
		}
		return slice;
	}
}

#endif
