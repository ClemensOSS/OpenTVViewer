// Tuner pool rules for tuners that share a cable through a splitter. The
// Linux DVB calls are replaced by fakes (linked with --wrap), and every
// frontend call is logged in order across all tuners.

#include "TunerPool.hpp"

#include <sys/ioctl.h>
#include <linux/dvb/dmx.h>
#include <linux/dvb/frontend.h>
#include <poll.h>

#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
	// adapterN: frontend 100 + 10·N, demux +1, dvr +2.
	std::mutex logMutex;
	std::vector<std::string> callLog;

	void log(std::string entry)
	{
		const std::scoped_lock lock {logMutex};
		callLog.push_back(std::move(entry));
	}

	std::vector<std::string> takeLog()
	{
		const std::scoped_lock lock {logMutex};
		return std::exchange(callLog, {});
	}

	[[nodiscard]] long position(const std::vector<std::string>& entries, const std::string& entry)
	{
		const auto found = std::ranges::find(entries, entry);
		return found == entries.end() ? -1 : found - entries.begin();
	}

	[[nodiscard]] bool contains(const std::vector<std::string>& entries, const std::string& entry)
	{
		return position(entries, entry) >= 0;
	}

	[[nodiscard]] int adapterOf(int descriptor)
	{
		return (descriptor - 100) / 10;
	}

	[[nodiscard]] std::string tuner(int descriptor)
	{
		return std::string(1, static_cast<char>('A' + adapterOf(descriptor)));
	}
}

extern "C" int __wrap_open(const char* path, int, ...)
{
	int adapter = 0;
	char device[16] {};
	if (std::sscanf(path, "/test/adapter%d/%15[a-z]", &adapter, device) != 2)
	{
		errno = ENOENT;
		return -1;
	}
	const auto base = 100 + adapter * 10;
	if (std::strcmp(device, "frontend") == 0)
	{
		return base;
	}
	return std::strcmp(device, "demux") == 0 ? base + 1 : base + 2;
}

extern "C" int __wrap_close(int descriptor)
{
	if (descriptor % 10 == 0)
	{
		log(tuner(descriptor) + ":close");
	}
	return 0;
}

extern "C" int __wrap_ioctl(int descriptor, unsigned long request, ...)
{
	va_list arguments;
	va_start(arguments, request);
	if (descriptor % 10 == 0)
	{
		const auto name = tuner(descriptor);
		if (request == FE_SET_VOLTAGE)
		{
			const auto voltage = va_arg(arguments, unsigned long);
			log(name + (voltage == SEC_VOLTAGE_13 ? ":V13" : voltage == SEC_VOLTAGE_18 ? ":V18" : ":VOFF"));
		}
		else if (request == FE_SET_TONE)
		{
			log(name + (va_arg(arguments, unsigned long) == SEC_TONE_ON ? ":T1" : ":T0"));
		}
		else if (request == FE_DISEQC_SEND_MASTER_CMD)
		{
			log(name + ":D");
		}
		else if (request == FE_READ_STATUS)
		{
			*va_arg(arguments, fe_status_t*) = FE_HAS_LOCK;
		}
	}
	va_end(arguments);
	return 0;
}

extern "C" int __wrap_poll(pollfd* descriptors, nfds_t count, int timeout)
{
	for (nfds_t index = 0; index < count; ++index)
	{
		descriptors[index].revents = 0;
	}
	std::this_thread::sleep_for(std::chrono::milliseconds {std::min(timeout, 5)});
	return 0;
}

extern "C" ssize_t __wrap_read(int, void*, size_t)
{
	errno = EAGAIN;
	return -1;
}

namespace
{
	const opentv::SatelliteRouting SwitchInputA {.input = 0};

	struct Transponder
	{
		unsigned int frequencyKhz {};
		int polarization {};
	};

	// Horizontal low band: two transponders, and vertical high band.
	constexpr Transponder LowHorizontal {11362000, 0};
	constexpr Transponder OtherLowHorizontal {11494000, 0};
	constexpr Transponder HighVertical {12187500, 1};

	[[nodiscard]] TunerTransponder transponderOf(const Transponder& transponder)
	{
		return {
			.frequencyKhz = transponder.frequencyKhz,
			.polarization = transponder.polarization,
			.satellitePosition = 192,
			.symbolRate = 22000000,
			.system = 1
		};
	}

	[[nodiscard]] TunerCandidate candidate(
		int adapter,
		const Transponder& transponder,
		const opentv::SatelliteRouting& routing = SwitchInputA,
		std::string group = "cable")
	{
		return {
			.index = adapter,
			.name = QStringLiteral("Tuner %1").arg(adapter),
			.request = {
				.frontendPath = "/test/adapter" + std::to_string(adapter) + "/frontend0",
				.frequencyKhz = transponder.frequencyKhz,
				.symbolRate = 22000000,
				.polarization = transponder.polarization,
				.fec = 0,
				.system = 1,
				.modulation = 2,
				.routing = routing,
				.passive = false,
				.cancelled = {}
			},
			.cableGroup = std::move(group),
			.cableState = opentv::sharedCableState(
				transponder.frequencyKhz, transponder.polarization, routing)
		};
	}

	[[nodiscard]] std::vector<TunerCandidate> candidates(
		const Transponder& transponder,
		std::initializer_list<int> adapters,
		const opentv::SatelliteRouting& routing = SwitchInputA)
	{
		std::vector<TunerCandidate> result;
		for (const auto adapter : adapters)
		{
			result.push_back(candidate(adapter, transponder, routing));
		}
		return result;
	}

	[[nodiscard]] TunerPool::AcquireResult acquire(
		TunerPool& pool,
		const Transponder& transponder,
		std::initializer_list<int> adapters,
		int owner,
		const opentv::SatelliteRouting& routing = SwitchInputA)
	{
		return pool.acquire(
			transponderOf(transponder),
			candidates(transponder, adapters, routing),
			ServiceStream::Request {.service = {.serviceId = owner}, .descrambling = {}},
			LiveSubscriber {
				.owner = owner,
				.statistics = {},
				.status = {},
				.transportStream = {}
			});
	}
}

int main()
{
	TunerPool pool;

	// The first tuner on the cable powers it and sets its switch.
	auto first = acquire(pool, LowHorizontal, {0, 1}, 1);
	assert(first.lease && first.lease->tunerIndex() == 0);
	auto entries = takeLog();
	assert(contains(entries, "A:V18") && contains(entries, "A:D"));

	// A second transponder in the same polarisation and band: the second
	// tuner joins passively, without power, tone or switch command.
	auto second = acquire(pool, OtherLowHorizontal, {0, 1}, 2);
	assert(second.lease && second.lease->tunerIndex() == 1);
	entries = takeLog();
	assert(contains(entries, "B:VOFF"));
	assert(!contains(entries, "B:V18") && !contains(entries, "B:D") && !contains(entries, "B:T1"));
	assert(!contains(entries, "A:V18") && !contains(entries, "A:VOFF"));

	// Another polarisation and band cannot use the free tuner while the
	// cable is in use, unless the cable is used by the asking owner alone.
	second.lease.reset();
	takeLog();
	assert(!pool.available(transponderOf(HighVertical), candidates(HighVertical, {1}), 3));
	assert(pool.available(transponderOf(HighVertical), candidates(HighVertical, {1}), 1));
	auto refused = acquire(pool, HighVertical, {1}, 3);
	assert(!refused.lease && refused.noFreeTuner);
	pool.stopWaiting(3);
	assert(takeLog().empty());

	// When the powering tuner stops, a tuner still receiving takes over the
	// power before the first one's power goes off.
	second = acquire(pool, OtherLowHorizontal, {1}, 2);
	assert(second.lease);
	takeLog();
	first.lease.reset();
	entries = takeLog();
	assert(position(entries, "B:V18") >= 0);
	assert(position(entries, "B:T0") >= 0);
	assert(position(entries, "B:V18") < position(entries, "A:close"));

	// The cable now follows the remaining tuner: the other band stays
	// refused, the same state is accepted and joins passively.
	assert(!pool.available(transponderOf(HighVertical), candidates(HighVertical, {0}), 3));
	assert(pool.available(transponderOf(LowHorizontal), candidates(LowHorizontal, {0}), 3));
	first = acquire(pool, LowHorizontal, {0}, 1);
	assert(first.lease);
	entries = takeLog();
	assert(contains(entries, "A:VOFF") && !contains(entries, "A:D"));

	// With both stopped, the cable is free for any state.
	first.lease.reset();
	second.lease.reset();
	takeLog();
	auto high = acquire(pool, HighVertical, {0}, 3);
	assert(high.lease);
	entries = takeLog();
	assert(contains(entries, "A:V13") && contains(entries, "A:T1") && contains(entries, "A:D"));
	high.lease.reset();

	// Single-cable tuners on one cable work independently: each sends its
	// own command for any polarisation and band.
	const opentv::SatelliteRouting unicableBand1 {
		.distribution = opentv::SatelliteDistribution::Unicable,
		.input = 0,
		.userBand = 0,
		.userBandFrequencyKhz = 1210000,
		.pin = {},
		.lnb = {}
	};
	auto unicableBand2 = unicableBand1;
	unicableBand2.userBand = 1;
	unicableBand2.userBandFrequencyKhz = 1420000;
	takeLog();
	auto unicableFirst = acquire(pool, LowHorizontal, {0}, 1, unicableBand1);
	auto unicableSecond = acquire(pool, HighVertical, {1}, 2, unicableBand2);
	assert(unicableFirst.lease && unicableSecond.lease);
	entries = takeLog();
	assert(contains(entries, "A:D") && contains(entries, "B:D"));
	assert(!contains(entries, "A:VOFF") && !contains(entries, "B:VOFF"));
	return 0;
}
