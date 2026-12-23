#pragma once

#include <cstddef>
#include <span>
#include <string>

namespace opentv
{
	[[nodiscard]] std::string decodeDvbText(
		std::span<const std::byte> data);
}
