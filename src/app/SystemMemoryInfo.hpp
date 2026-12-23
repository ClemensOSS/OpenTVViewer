#pragma once

#include <cstdint>
#include <optional>

namespace SystemMemoryInfo
{
	[[nodiscard]] std::optional<std::uint64_t> totalBytes();
	[[nodiscard]] std::optional<std::uint64_t> availableBytes();
}
