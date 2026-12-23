#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace opentv
{
	struct DvbFrontend
	{
		int adapter {};
		int frontend {};
		std::filesystem::path sysfsPath;
		std::filesystem::path frontendDevicePath;
		std::filesystem::path dvrDevicePath;
		std::string description;
		// Names such as "DVB-S2" or "DVB-C"; empty when unknown.
		std::vector<std::string> deliverySystems;
		bool isAccessible {};
	};

	class LinuxDvbDiscovery
	{
	public:
		[[nodiscard]] static std::vector<DvbFrontend> discover();
	};
}
