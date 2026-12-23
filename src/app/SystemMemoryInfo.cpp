#include "SystemMemoryInfo.hpp"

#include <QByteArray>
#include <QFile>

#include <limits>

namespace
{
	[[nodiscard]] std::optional<std::uint64_t> meminfoBytes(
		const QByteArray& field)
	{
		QFile memoryInformation {QStringLiteral("/proc/meminfo")};
		if (!memoryInformation.open(QIODevice::ReadOnly))
		{
			return std::nullopt;
		}
		const auto lines = memoryInformation.readAll().split('\n');
		for (const auto& line : lines)
		{
			if (!line.startsWith(field))
			{
				continue;
			}
			const auto fields = line.simplified().split(' ');
			bool valid = false;
			const auto kibibytes = fields.size() >= 2
				? fields[1].toULongLong(&valid)
				: 0;
			if (!valid
				|| kibibytes > std::numeric_limits<std::uint64_t>::max() / 1024ULL)
			{
				return std::nullopt;
			}
			return kibibytes * 1024ULL;
		}
		return std::nullopt;
	}
}

std::optional<std::uint64_t> SystemMemoryInfo::totalBytes()
{
	return meminfoBytes(QByteArrayLiteral("MemTotal:"));
}

std::optional<std::uint64_t> SystemMemoryInfo::availableBytes()
{
	return meminfoBytes(QByteArrayLiteral("MemAvailable:"));
}
