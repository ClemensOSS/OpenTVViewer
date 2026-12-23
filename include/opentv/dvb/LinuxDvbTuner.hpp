#pragma once

#include "opentv/core/TsInspector.hpp"
#include "opentv/dvb/SatelliteCable.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace opentv
{
	struct SatelliteTuneRequest
	{
		std::filesystem::path frontendPath;
		unsigned int frequencyKhz {};
		unsigned int symbolRate {};
		int polarization {};
		int fec {};
		int system {};
		int modulation {};
		SatelliteRouting routing;
		// Another tuner powers the shared cable and holds its switch input:
		// this tuner leaves LNB power, tone and switch commands to it.
		bool passive {};
		// Polled while waiting for lock; true abandons the tuning, for
		// example when the viewer has already asked for another channel.
		std::function<bool()> cancelled;
	};

	struct SatelliteTuneResult
	{
		bool commandAccepted {};
		bool hasLock {};
		std::string message;
	};

	struct FrontendSignalStatistics
	{
		int strengthPercent {-1};
		int signalToNoisePercent {-1};
		bool hasSignalStrengthDb {};
		int signalStrengthMilliDb {};
		bool hasSignalToNoiseDb {};
		int signalToNoiseMilliDb {};
	};

	class LinuxDvbTuner
	{
	public:
		[[nodiscard]] static SatelliteTuneResult tuneSatellite(const SatelliteTuneRequest& request);
	};

	class LinuxDvbSession
	{
	public:
		using StatisticsCallback = std::function<void(TsInspectionResult)>;
		using StatusCallback = std::function<void(std::string)>;
		using TransportStreamCallback =
			std::function<void(std::span<const std::byte>)>;

		LinuxDvbSession();
		~LinuxDvbSession();
		LinuxDvbSession(const LinuxDvbSession&) = delete;
		LinuxDvbSession& operator=(const LinuxDvbSession&) = delete;

		[[nodiscard]] SatelliteTuneResult start(
			const SatelliteTuneRequest& request,
			StatisticsCallback statisticsCallback,
			StatusCallback statusCallback,
			TransportStreamCallback transportStreamCallback = {});
		void stop();
		[[nodiscard]] bool isActive() const;
		[[nodiscard]] FrontendSignalStatistics signalStatistics() const;
		// A passive session takes over powering its shared cable, with the
		// voltage and tone its transponder needs, before the tuner that
		// powered it stops. The switch input stays latched while powered.
		bool takeCableControl();

	private:
		class Impl;
		std::unique_ptr<Impl> _impl;
	};
}
