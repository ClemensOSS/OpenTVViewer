#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace opentv
{
	struct TeletextDataUnit
	{
		int magazine {};
		int row {-1};
		int page {};
		bool subtitleHeader {};
		bool hasVisibleText {};
	};

	[[nodiscard]] std::vector<TeletextDataUnit> inspectTeletextDataUnits(
		std::span<const std::byte> payload);
	[[nodiscard]] std::optional<int> detectTeletextSubtitlePage(
		std::span<const std::byte> payload);
}
