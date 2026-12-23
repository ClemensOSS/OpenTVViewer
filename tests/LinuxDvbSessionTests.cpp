#include "opentv/dvb/LinuxDvbTuner.hpp"

#include <sys/ioctl.h>
#include <linux/dvb/dmx.h>
#include <linux/dvb/frontend.h>
#include <poll.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstring>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace
{
	constexpr int Frontend = 101;
	constexpr int Demux = 102;
	constexpr int Dvr = 103;
	short pollEvents = 0;
	std::atomic<int> pollCalls {};
	std::atomic<int> readCalls {};
	int closedDescriptors = 0;
	unsigned long dvrBufferSize = 0;
	// Whether the frontend reports lock.
	bool frontendLocks = true;
	// Results returned by successive reads; zero ends the stream.
	std::array<ssize_t, 3> readResults {};
	// Cable control and tuning calls on the frontend, in order: V13, V18,
	// VOFF, T0, T1, D:<command bytes>, F:<tuned frequency>.
	std::vector<std::string> cableLog;

	void logCable(unsigned long request, va_list arguments)
	{
		if (request == FE_SET_VOLTAGE)
		{
			const auto voltage = va_arg(arguments, unsigned long);
			cableLog.emplace_back(voltage == SEC_VOLTAGE_13 ? "V13"
				: voltage == SEC_VOLTAGE_18 ? "V18" : "VOFF");
		}
		else if (request == FE_SET_TONE)
		{
			cableLog.emplace_back(va_arg(arguments, unsigned long) == SEC_TONE_ON ? "T1" : "T0");
		}
		else if (request == FE_DISEQC_SEND_MASTER_CMD)
		{
			const auto* command = va_arg(arguments, dvb_diseqc_master_cmd*);
			std::string entry {"D:"};
			for (unsigned int index = 0; index < command->msg_len; ++index)
			{
				char hex[3] {};
				std::snprintf(hex, sizeof(hex), "%02x", command->msg[index]);
				entry += hex;
			}
			cableLog.push_back(std::move(entry));
		}
		else if (request == FE_SET_PROPERTY)
		{
			const auto* properties = va_arg(arguments, dtv_properties*);
			for (unsigned int index = 0; index < properties->num; ++index)
			{
				if (properties->props[index].cmd == DTV_FREQUENCY)
				{
					cableLog.push_back("F:" + std::to_string(properties->props[index].u.data));
				}
			}
		}
	}

	[[nodiscard]] long count(const std::vector<std::string>& log, const std::string& prefix)
	{
		return std::ranges::count_if(log,
			[&prefix](const std::string& entry) { return entry.starts_with(prefix); });
	}
}

extern "C" int __wrap_open(const char* path, int, ...)
{
	if (std::strcmp(path, "/test/frontend0") == 0)
	{
		return Frontend;
	}
	if (std::strcmp(path, "/test/demux0") == 0)
	{
		return Demux;
	}
	assert(std::strcmp(path, "/test/dvr0") == 0);
	return Dvr;
}

extern "C" int __wrap_close(int descriptor)
{
	assert(descriptor >= Frontend && descriptor <= Dvr);
	++closedDescriptors;
	return 0;
}

extern "C" int __wrap_ioctl(int descriptor, unsigned long request, ...)
{
	assert(descriptor == Frontend || descriptor == Demux || descriptor == Dvr);
	if (descriptor == Frontend)
	{
		va_list arguments;
		va_start(arguments, request);
		logCable(request, arguments);
		va_end(arguments);
	}
	if (request == DMX_SET_BUFFER_SIZE)
	{
		assert(descriptor == Dvr);
		va_list arguments;
		va_start(arguments, request);
		dvrBufferSize = va_arg(arguments, unsigned long);
		va_end(arguments);
	}
	if (request == FE_READ_STATUS)
	{
		va_list arguments;
		va_start(arguments, request);
		*va_arg(arguments, fe_status_t*) = frontendLocks ? FE_HAS_LOCK : fe_status_t {};
		va_end(arguments);
	}
	return 0;
}

extern "C" int __wrap_poll(pollfd* descriptors, nfds_t count, int)
{
	assert(count == 1 && descriptors[0].fd == Dvr);
	++pollCalls;
	assert(pollCalls < 10);
	descriptors[0].revents = pollEvents;
	return 1;
}

extern "C" ssize_t __wrap_read(int descriptor, void*, size_t)
{
	assert(descriptor == Dvr);
	const auto call = readCalls++;
	const auto result = call < static_cast<int>(readResults.size())
		? readResults[static_cast<std::size_t>(call)] : 0;
	if (result < 0)
	{
		errno = static_cast<int>(-result);
		return -1;
	}
	return result;
}

int main()
{
	const opentv::SatelliteTuneRequest request {
		.frontendPath = "/test/frontend0",
		.frequencyKhz = 11500000,
		.symbolRate = 22000000
	};
	for (const auto events : std::array<short, 5> {
		POLLHUP, POLLERR, POLLNVAL, POLLHUP | POLLIN, POLLIN})
	{
		pollEvents = events;
		pollCalls = 0;
		readCalls = 0;
		closedDescriptors = 0;
		readResults = {};
		std::string status;
		opentv::LinuxDvbSession session;
		const auto result = session.start(request, {},
			[&status](std::string message) { status = std::move(message); });
		assert(result.hasLock);
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds {1};
		while (session.isActive() && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds {1});
		}
		assert(!session.isActive());
		session.stop();
		assert(!status.empty());
		assert(pollCalls == 1);
		assert(readCalls == (events == POLLIN ? 1 : 0));
		assert(closedDescriptors == 3);
		assert(dvrBufferSize >= 16UL * 1024UL * 1024UL);
	}

	// A ring-buffer overflow (POLLERR with POLLIN, then EOVERFLOW) loses
	// packets but must not end capture.
	{
		pollEvents = POLLERR | POLLIN;
		pollCalls = 0;
		readCalls = 0;
		closedDescriptors = 0;
		readResults = {-EOVERFLOW, 188, 0};
		std::string status;
		std::size_t deliveredBytes = 0;
		opentv::LinuxDvbSession session;
		const auto result = session.start(request, {},
			[&status](std::string message) { status = std::move(message); },
			[&deliveredBytes](std::span<const std::byte> data)
			{
				deliveredBytes += data.size();
			});
		assert(result.hasLock);
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds {1};
		while (session.isActive() && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds {1});
		}
		assert(!session.isActive());
		session.stop();
		assert(status == "DVR stream ended");
		assert(readCalls == 3);
		assert(pollCalls == 3);
		assert(deliveredBytes == 188);
	}

	// A cancelled request stops waiting for lock at once instead of after
	// the full lock timeout.
	{
		frontendLocks = false;
		auto cancelledRequest = request;
		std::atomic<int> checks {};
		cancelledRequest.cancelled = [&checks]() { return ++checks > 2; };
		opentv::LinuxDvbSession session;
		const auto started = std::chrono::steady_clock::now();
		const auto result = session.start(cancelledRequest, {}, {});
		assert(!result.hasLock);
		assert(!session.isActive());
		assert(std::chrono::steady_clock::now() - started < std::chrono::milliseconds {1000});
		assert(checks == 3);
		frontendLocks = true;
	}

	// The sequences on the cable. Each session ends with a DVR hang-up.
	pollEvents = POLLHUP;
	const auto tune = [](opentv::SatelliteTuneRequest tuneRequest)
	{
		cableLog.clear();
		opentv::LinuxDvbSession session;
		const auto result = session.start(tuneRequest, {}, {});
		session.stop();
		return result;
	};
	auto switched = request;
	switched.frequencyKhz = 11362000;
	switched.routing.input = 0;
	assert(tune(switched).hasLock);
	assert((cableLog == std::vector<std::string> {
		"T0", "V18", "D:e01038f2", "T0", "F:1612000"}));

	auto unicable = switched;
	unicable.routing = {
		.distribution = opentv::SatelliteDistribution::Unicable,
		.input = 0,
		.userBand = 0,
		.userBandFrequencyKhz = 1210000,
		.pin = {},
		.lnb = {}
	};
	assert(tune(unicable).hasLock);
	assert((cableLog == std::vector<std::string> {
		"T0", "V13", "V18", "D:e0105a0964", "V13", "F:1212000"}));

	// Without lock the command is repeated, in case it collided with
	// another receiver's.
	frontendLocks = false;
	assert(!tune(unicable).hasLock);
	assert(count(cableLog, "D:e0105a0964") == 3);
	frontendLocks = true;

	// A passive tuner leaves power, tone and switching to the tuner that
	// powers the cable, until it takes over.
	auto passive = switched;
	passive.passive = true;
	{
		cableLog.clear();
		opentv::LinuxDvbSession session;
		pollCalls = 0;
		assert(session.start(passive, {}, {}).hasLock);
		assert((cableLog == std::vector<std::string> {"T0", "VOFF", "F:1612000"}));
		cableLog.clear();
		assert(session.takeCableControl());
		assert((cableLog == std::vector<std::string> {"V18", "T0"}));
		session.stop();
	}
	return 0;
}
