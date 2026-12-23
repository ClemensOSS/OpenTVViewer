#include "opentv/dvb/LinuxDvbDiscovery.hpp"

#include <linux/dvb/frontend.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <string>
#include <system_error>
#include <sys/ioctl.h>
#include <unistd.h>
#include <utility>

namespace
{
	[[nodiscard]] std::string deliverySystemName(unsigned int deliverySystem)
	{
		switch (deliverySystem)
		{
			case SYS_DVBC_ANNEX_A: return "DVB-C";
			case SYS_DVBC_ANNEX_B: return "DVB-C Annex B";
			case SYS_DVBC_ANNEX_C: return "DVB-C Annex C";
			case SYS_DVBC2: return "DVB-C2";
			case SYS_DVBT: return "DVB-T";
			case SYS_DVBT2: return "DVB-T2";
			case SYS_DVBS: return "DVB-S";
			case SYS_DVBS2: return "DVB-S2";
			case SYS_DVBH: return "DVB-H";
			case SYS_ATSC: return "ATSC";
			case SYS_ATSCMH: return "ATSC-M/H";
			case SYS_ISDBT: return "ISDB-T";
			case SYS_ISDBC: return "ISDB-C";
			case SYS_ISDBS: return "ISDB-S";
			case SYS_DAB: return "DAB";
			case SYS_DSS: return "DSS";
			case SYS_TURBO: return "DVB-S Turbo";
			case SYS_DTMB: return "DTMB";
			case SYS_CMMB: return "CMMB";
			default: return {};
		}
	}

	[[nodiscard]] std::string frontendTypeName(fe_type type)
	{
		switch (type)
		{
			case FE_QPSK: return "Satellite";
			case FE_QAM: return "Cable";
			case FE_OFDM: return "Terrestrial";
			case FE_ATSC: return "ATSC";
			default: return {};
		}
	}

	struct FrontendCapabilities
	{
		std::string description;
		std::vector<std::string> deliverySystems;
	};

	// Older drivers without DTV_ENUM_DELSYS report one frontend type.
	[[nodiscard]] std::vector<std::string> deliverySystemsOfType(fe_type type)
	{
		switch (type)
		{
			case FE_QPSK: return {"DVB-S"};
			case FE_QAM: return {"DVB-C"};
			case FE_OFDM: return {"DVB-T"};
			case FE_ATSC: return {"ATSC"};
		}
		return {};
	}

	[[nodiscard]] FrontendCapabilities describeFrontend(const std::filesystem::path& path)
	{
		const auto descriptor = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (descriptor < 0)
		{
			return {};
		}

		dvb_frontend_info information {};
		if (::ioctl(descriptor, FE_GET_INFO, &information) < 0)
		{
			::close(descriptor);
			return {};
		}

		std::vector<std::string> deliverySystems;
		dtv_property property {};
		property.cmd = DTV_ENUM_DELSYS;
		dtv_properties properties {
			.num = 1,
			.props = &property
		};
		if (::ioctl(descriptor, FE_GET_PROPERTY, &properties) == 0)
		{
			for (unsigned int index = 0; index < property.u.buffer.len; ++index)
			{
				auto name = deliverySystemName(property.u.buffer.data[index]);
				if (!name.empty()
					&& std::find(deliverySystems.begin(), deliverySystems.end(), name)
						== deliverySystems.end())
				{
					deliverySystems.push_back(std::move(name));
				}
			}
		}
		::close(descriptor);

		std::string description {information.name};
		if (deliverySystems.empty())
		{
			const auto typeName = frontendTypeName(information.type);
			if (!typeName.empty())
			{
				description += " (" + typeName + ")";
			}
			return {
				.description = std::move(description),
				.deliverySystems = deliverySystemsOfType(information.type)
			};
		}

		description += " (";
		for (std::size_t index = 0; index < deliverySystems.size(); ++index)
		{
			if (index > 0)
			{
				description += ", ";
			}
			description += deliverySystems[index];
		}
		description += ")";
		return {
			.description = std::move(description),
			.deliverySystems = std::move(deliverySystems)
		};
	}

	[[nodiscard]] std::string describeDevice(const std::filesystem::path& sysfsPath)
	{
		std::error_code error;
		auto currentPath = std::filesystem::canonical(sysfsPath / "device", error);
		const std::filesystem::path devicesRoot {"/sys/devices"};

		while (!error && currentPath != devicesRoot && currentPath.has_parent_path())
		{
			const auto subsystemPath = std::filesystem::canonical(currentPath / "subsystem", error);
			if (!error)
			{
				const auto databasePath = std::filesystem::path {"/run/udev/data"}
					/ ("+" + subsystemPath.filename().string() + ":" + currentPath.filename().string());
				std::ifstream database {databasePath};
				std::string vendor;
				std::string model;
				std::string line;

				while (std::getline(database, line))
				{
					constexpr auto VendorPrefix = "E:ID_VENDOR_FROM_DATABASE=";
					constexpr auto ModelPrefix = "E:ID_MODEL_FROM_DATABASE=";
					if (line.starts_with(VendorPrefix))
					{
						vendor = line.substr(std::char_traits<char>::length(VendorPrefix));
					}
					else if (line.starts_with(ModelPrefix))
					{
						model = line.substr(std::char_traits<char>::length(ModelPrefix));
					}
				}

				if (!vendor.empty() || !model.empty())
				{
					return vendor.empty() || model.empty()
						? vendor + model
						: vendor + " " + model;
				}
			}

			error.clear();
			currentPath = currentPath.parent_path();
		}

		return {};
	}
}

std::vector<opentv::DvbFrontend> opentv::LinuxDvbDiscovery::discover()
{
	std::vector<DvbFrontend> frontends;
	const std::filesystem::path sysfsRoot {"/sys/class/dvb"};
	std::error_code error;

	if (!std::filesystem::is_directory(sysfsRoot, error))
	{
		return frontends;
	}

	for (const auto& entry : std::filesystem::directory_iterator(sysfsRoot, error))
	{
		if (error)
		{
			break;
		}

		int adapter = 0;
		int frontend = 0;
		const auto name = entry.path().filename().string();

		if (std::sscanf(name.c_str(), "dvb%d.frontend%d", &adapter, &frontend) != 2)
		{
			continue;
		}

		const auto deviceRoot = std::filesystem::path {"/dev/dvb"} / ("adapter" + std::to_string(adapter));
		const auto frontendPath = deviceRoot / ("frontend" + std::to_string(frontend));
		const auto dvrPath = deviceRoot / ("dvr" + std::to_string(frontend));
		const auto isAccessible = std::filesystem::exists(frontendPath, error)
			&& std::filesystem::exists(dvrPath, error);
		auto description = describeDevice(entry.path());
		std::vector<std::string> deliverySystems;
		if (isAccessible)
		{
			auto capabilities = describeFrontend(frontendPath);
			if (!capabilities.description.empty())
			{
				description += description.empty()
					? capabilities.description
					: " — " + capabilities.description;
			}
			deliverySystems = std::move(capabilities.deliverySystems);
		}

		frontends.push_back(DvbFrontend {
			.adapter = adapter,
			.frontend = frontend,
			.sysfsPath = entry.path(),
			.frontendDevicePath = frontendPath,
			.dvrDevicePath = dvrPath,
			.description = std::move(description),
			.deliverySystems = std::move(deliverySystems),
			.isAccessible = isAccessible
		});
	}

	std::sort(frontends.begin(), frontends.end(),
		[](const DvbFrontend& left, const DvbFrontend& right)
		{
			return left.adapter != right.adapter
				? left.adapter < right.adapter
				: left.frontend < right.frontend;
		});
	return frontends;
}
