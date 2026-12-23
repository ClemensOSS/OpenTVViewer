#pragma once

#include <cstddef>
#include <span>

namespace opentv
{
	[[nodiscard]] inline std::size_t privateStreamPesPacketSize(std::span<const std::byte> data)
	{
		if (data.size() < 6
			|| data[0] != std::byte {0}
			|| data[1] != std::byte {0}
			|| data[2] != std::byte {1}
			|| data[3] != std::byte {0xbd})
		{
			return 0;
		}
		const auto packetLength = (std::to_integer<std::size_t>(data[4]) << 8U)
			| std::to_integer<std::size_t>(data[5]);
		// Private streams need a declared length covering at least the optional-header prefix.
		return packetLength >= 3 ? 6 + packetLength : 0;
	}
}
