#include "opentv/dvb/LinuxDvbTuner.hpp"

#include <linux/dvb/dmx.h>
#include <linux/dvb/frontend.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <random>
#include <vector>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>

namespace
{
	class FileDescriptor
	{
	public:
		explicit FileDescriptor(int value)
			: _value(value)
		{
		}

		~FileDescriptor()
		{
			if (_value >= 0)
			{
				::close(_value);
			}
		}

		[[nodiscard]] int value() const
		{
			return _value;
		}

	private:
		int _value;
	};

	void closeDescriptor(int& descriptor)
	{
		if (descriptor >= 0)
		{
			::close(descriptor);
			descriptor = -1;
		}
	}

	[[nodiscard]] fe_code_rate_t fecFromEnigma(int fec)
	{
		switch (fec)
		{
			case 1: return FEC_1_2;
			case 2: return FEC_2_3;
			case 3: return FEC_3_4;
			case 4: return FEC_5_6;
			case 5: return FEC_7_8;
			case 6: return FEC_8_9;
			case 7: return FEC_3_5;
			case 8: return FEC_4_5;
			case 9: return FEC_9_10;
			default: return FEC_AUTO;
		}
	}

	[[nodiscard]] fe_modulation_t modulationFromEnigma(int modulation)
	{
		switch (modulation)
		{
			case 2: return PSK_8;
			case 1: return QPSK;
			default: return QPSK;
		}
	}

	[[nodiscard]] opentv::FrontendSignalStatistics readSignalStatistics(int frontend)
	{
		opentv::FrontendSignalStatistics result;
		std::array<dtv_property, 2> commands {};
		commands[0].cmd = DTV_STAT_SIGNAL_STRENGTH;
		commands[1].cmd = DTV_STAT_CNR;
		dtv_properties commandSequence {
			.num = 2,
			.props = commands.data()
		};
		if (::ioctl(frontend, FE_GET_PROPERTY, &commandSequence) == 0)
		{
			if (commands[0].u.st.len > 0)
			{
				const auto& strength = commands[0].u.st.stat[0];
				if (strength.scale == FE_SCALE_RELATIVE)
				{
					result.strengthPercent =
						static_cast<int>(strength.uvalue * 100U / 65535U);
				}
				else if (strength.scale == FE_SCALE_DECIBEL)
				{
					result.hasSignalStrengthDb = true;
					result.signalStrengthMilliDb = static_cast<int>(strength.svalue);
				}
			}
			if (commands[1].u.st.len > 0)
			{
				const auto& signalToNoise = commands[1].u.st.stat[0];
				if (signalToNoise.scale == FE_SCALE_RELATIVE)
				{
					result.signalToNoisePercent =
						static_cast<int>(signalToNoise.uvalue * 100U / 65535U);
				}
				else if (signalToNoise.scale == FE_SCALE_DECIBEL)
				{
					result.hasSignalToNoiseDb = true;
					result.signalToNoiseMilliDb = static_cast<int>(signalToNoise.svalue);
				}
			}
		}

		if (result.strengthPercent < 0 && !result.hasSignalStrengthDb)
		{
			std::uint16_t strength = 0;
			if (::ioctl(frontend, FE_READ_SIGNAL_STRENGTH, &strength) == 0)
			{
				result.strengthPercent =
					static_cast<int>(static_cast<unsigned int>(strength) * 100U / 65535U);
			}
		}
		if (result.signalToNoisePercent < 0 && !result.hasSignalToNoiseDb)
		{
			std::uint16_t signalToNoise = 0;
			if (::ioctl(frontend, FE_READ_SNR, &signalToNoise) == 0)
			{
				result.signalToNoisePercent =
					static_cast<int>(static_cast<unsigned int>(signalToNoise) * 100U / 65535U);
			}
		}
		return result;
	}

	[[nodiscard]] fe_sec_voltage_t secVoltage(opentv::LnbVoltage voltage)
	{
		switch (voltage)
		{
			case opentv::LnbVoltage::Volt13: return SEC_VOLTAGE_13;
			case opentv::LnbVoltage::Volt18: return SEC_VOLTAGE_18;
			case opentv::LnbVoltage::Off: break;
		}
		return SEC_VOLTAGE_OFF;
	}

	[[nodiscard]] bool sendDiseqc(int frontend, const std::vector<std::uint8_t>& message)
	{
		dvb_diseqc_master_cmd command {};
		if (message.empty() || message.size() > sizeof(command.msg))
		{
			errno = EINVAL;
			return false;
		}
		std::memcpy(command.msg, message.data(), message.size());
		command.msg_len = static_cast<unsigned char>(message.size());
		return ::ioctl(frontend, FE_DISEQC_SEND_MASTER_CMD, &command) == 0;
	}

	// Single-cable commands of all tuners in this process go out one at a
	// time; receivers elsewhere on the cable may still collide with them.
	std::mutex singleCableCommandMutex;

	// EN 50494/50607: the command is sent at 18 V, then the cable returns
	// to the idle 13 V. Delays follow tvheadend's defaults.
	[[nodiscard]] bool sendSingleCableCommand(int frontend, const std::vector<std::uint8_t>& message)
	{
		const std::scoped_lock lock {singleCableCommandMutex};
		if (::ioctl(frontend, FE_SET_VOLTAGE, SEC_VOLTAGE_18) < 0)
		{
			return false;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds {15});
		const auto sent = sendDiseqc(frontend, message);
		const auto error = errno;
		std::this_thread::sleep_for(std::chrono::milliseconds {50});
		if (::ioctl(frontend, FE_SET_VOLTAGE, SEC_VOLTAGE_13) < 0)
		{
			return false;
		}
		errno = error;
		return sent;
	}

	// A random 68–117 ms pause before repeating a single-cable command, so
	// two receivers whose commands collided do not collide again.
	[[nodiscard]] std::chrono::milliseconds collisionBackoff()
	{
		thread_local std::minstd_rand generator {std::random_device {}()};
		return std::chrono::milliseconds {68 + static_cast<int>(generator() % 50U)};
	}

	// Sets up the cable for the plan. A passive tuner only removes its own
	// power and tone; the tuner powering the shared cable holds its state.
	[[nodiscard]] std::string prepareCable(
		int frontend,
		const opentv::SatelliteTuningPlan& plan,
		bool passive)
	{
		if (passive)
		{
			if (::ioctl(frontend, FE_SET_TONE, SEC_TONE_OFF) < 0
				|| ::ioctl(frontend, FE_SET_VOLTAGE, SEC_VOLTAGE_OFF) < 0)
			{
				return std::strerror(errno);
			}
			return {};
		}
		if (::ioctl(frontend, FE_SET_TONE, SEC_TONE_OFF) < 0
			|| ::ioctl(frontend, FE_SET_VOLTAGE, secVoltage(plan.voltage)) < 0)
		{
			return std::strerror(errno);
		}
		if (plan.singleCable)
		{
			return sendSingleCableCommand(frontend, plan.command)
				? std::string {}
				: std::string {std::strerror(errno)};
		}
		if (!plan.command.empty())
		{
			std::this_thread::sleep_for(std::chrono::milliseconds {15});
			if (!sendDiseqc(frontend, plan.command))
			{
				return std::strerror(errno);
			}
			std::this_thread::sleep_for(std::chrono::milliseconds {50});
		}
		if (::ioctl(frontend, FE_SET_TONE, plan.tone ? SEC_TONE_ON : SEC_TONE_OFF) < 0)
		{
			return std::strerror(errno);
		}
		return {};
	}

	[[nodiscard]] opentv::SatelliteTuneResult tuneFrontend(
		int frontend,
		const opentv::SatelliteTuneRequest& request)
	{
		const auto plan = opentv::planSatelliteTuning(
			request.frequencyKhz,
			request.polarization,
			request.routing);
		if (!plan.valid)
		{
			return {.message = plan.error};
		}
		if (auto error = prepareCable(frontend, plan, request.passive); !error.empty())
		{
			return {.message = std::move(error)};
		}

		std::array<dtv_property, 9> properties {};
		properties[0].cmd = DTV_CLEAR;
		properties[1].cmd = DTV_DELIVERY_SYSTEM;
		properties[1].u.data = request.system == 1 ? SYS_DVBS2 : SYS_DVBS;
		properties[2].cmd = DTV_FREQUENCY;
		properties[2].u.data = plan.frontendFrequencyKhz;
		properties[3].cmd = DTV_SYMBOL_RATE;
		properties[3].u.data = request.symbolRate;
		properties[4].cmd = DTV_INNER_FEC;
		properties[4].u.data = fecFromEnigma(request.fec);
		properties[5].cmd = DTV_MODULATION;
		properties[5].u.data = modulationFromEnigma(request.modulation);
		properties[6].cmd = DTV_INVERSION;
		properties[6].u.data = INVERSION_AUTO;
		properties[7].cmd = DTV_ROLLOFF;
		properties[7].u.data = ROLLOFF_AUTO;
		properties[8].cmd = DTV_TUNE;
		dtv_properties commandSequence {
			.num = static_cast<unsigned int>(properties.size()),
			.props = properties.data()
		};

		if (::ioctl(frontend, FE_SET_PROPERTY, &commandSequence) < 0)
		{
			return {.message = std::strerror(errno)};
		}

		// Without lock, a single-cable command may have collided with
		// another receiver's; it is repeated twice within the timeout.
		constexpr int lockAttempts = 20;
		constexpr int repeatInterval = 7;
		for (int attempt = 0; attempt < lockAttempts; ++attempt)
		{
			if (request.cancelled && request.cancelled())
			{
				return {.commandAccepted = true, .hasLock = false, .message = "Tuning cancelled"};
			}
			fe_status_t status {};
			if (::ioctl(frontend, FE_READ_STATUS, &status) == 0 && (status & FE_HAS_LOCK) != 0)
			{
				return {.commandAccepted = true, .hasLock = true, .message = "Frontend locked"};
			}
			if (plan.singleCable && !request.passive
				&& attempt > 0 && attempt % repeatInterval == 0)
			{
				std::this_thread::sleep_for(collisionBackoff());
				if (!sendSingleCableCommand(frontend, plan.command))
				{
					return {.message = std::strerror(errno)};
				}
				continue;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds {100});
		}

		return {.commandAccepted = true, .hasLock = false, .message = "Tune command accepted; no lock after 2 seconds"};
	}
}

opentv::SatelliteTuneResult opentv::LinuxDvbTuner::tuneSatellite(const SatelliteTuneRequest& request)
{
	const FileDescriptor frontend {
		::open(request.frontendPath.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC)
	};
	if (frontend.value() < 0)
	{
		return {.message = std::strerror(errno)};
	}

	return tuneFrontend(frontend.value(), request);
}

class opentv::LinuxDvbSession::Impl
{
public:
	~Impl()
	{
		stop();
	}

	[[nodiscard]] SatelliteTuneResult start(
		const SatelliteTuneRequest& request,
		StatisticsCallback statisticsCallback,
		StatusCallback statusCallback,
		TransportStreamCallback transportStreamCallback)
	{
		stop();
		{
			const std::scoped_lock lock {_frontendMutex};
			_frontend = ::open(request.frontendPath.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
		}
		if (_frontend < 0)
		{
			return {.message = std::strerror(errno)};
		}

		const auto tuneResult = tuneFrontend(_frontend, request);
		{
			const std::scoped_lock lock {_frontendMutex};
			_cablePlan = opentv::planSatelliteTuning(
				request.frequencyKhz, request.polarization, request.routing);
			_passive = request.passive;
		}
		if (!tuneResult.hasLock)
		{
			stop();
			return tuneResult;
		}

		auto deviceIndex = request.frontendPath.filename().string();
		deviceIndex.erase(0, std::string {"frontend"}.size());
		const auto deviceRoot = request.frontendPath.parent_path();
		const auto demuxPath = deviceRoot / ("demux" + deviceIndex);
		const auto dvrPath = deviceRoot / ("dvr" + deviceIndex);
		_demux = ::open(demuxPath.c_str(), O_RDWR | O_CLOEXEC);
		if (_demux < 0)
		{
			const auto message = std::string {"Unable to open "} + demuxPath.string() + ": " + std::strerror(errno);
			stop();
			return {.commandAccepted = true, .hasLock = true, .message = message};
		}

		_dvr = ::open(dvrPath.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (_dvr < 0)
		{
			const auto message = std::string {"Unable to open "} + dvrPath.string() + ": " + std::strerror(errno);
			stop();
			return {.commandAccepted = true, .hasLock = true, .message = message};
		}

		// DMX_OUT_TS_TAP delivers packets through the DVR ring buffer, so its
		// size must be set on the DVR descriptor; the demux filter buffer is
		// unused for this output. The kernel default (about 1.9 MiB) holds only
		// a few hundred milliseconds of a complete transponder. A failure keeps
		// the default size; overflows are then recovered by the capture loop.
		constexpr unsigned long dvrBufferSize = 16UL * 1024UL * 1024UL;
		::ioctl(_dvr, DMX_SET_BUFFER_SIZE, dvrBufferSize);
		dmx_pes_filter_params filter;
		std::memset(&filter, 0, sizeof(filter));
		filter.pid = 0x2000;
		filter.input = DMX_IN_FRONTEND;
		filter.output = DMX_OUT_TS_TAP;
		filter.pes_type = DMX_PES_OTHER;
		filter.flags = DMX_IMMEDIATE_START;
		if (::ioctl(_demux, DMX_SET_PES_FILTER, &filter) < 0)
		{
			const auto message = std::string {"Unable to start full-TS demux: "} + std::strerror(errno);
			stop();
			return {.commandAccepted = true, .hasLock = true, .message = message};
		}

		_statisticsCallback = std::move(statisticsCallback);
		_statusCallback = std::move(statusCallback);
		_transportStreamCallback = std::move(transportStreamCallback);
		_active = true;
		_thread = std::jthread([this](std::stop_token stopToken)
		{
			capture(stopToken);
		});
		return {.commandAccepted = true, .hasLock = true, .message = "Frontend locked; live TS analysis started"};
	}

	void stop()
	{
		_active = false;
		if (_thread.joinable())
		{
			_thread.request_stop();
		}
		if (_demux >= 0)
		{
			::ioctl(_demux, DMX_STOP);
		}
		if (_thread.joinable())
		{
			_thread.join();
		}
		closeDescriptor(_dvr);
		closeDescriptor(_demux);
		{
			const std::scoped_lock lock {_frontendMutex};
			closeDescriptor(_frontend);
		}
		_statisticsCallback = {};
		_statusCallback = {};
		_transportStreamCallback = {};
	}

	[[nodiscard]] bool isActive() const
	{
		return _active;
	}

	// May be called from another thread while the session stops; the lock
	// keeps the descriptor from being closed, and reused, during the query.
	[[nodiscard]] FrontendSignalStatistics signalStatistics() const
	{
		const std::scoped_lock lock {_frontendMutex};
		return _frontend >= 0
			? readSignalStatistics(_frontend)
			: FrontendSignalStatistics {};
	}

	bool takeCableControl()
	{
		const std::scoped_lock lock {_frontendMutex};
		if (_frontend < 0)
		{
			return false;
		}
		if (!_passive)
		{
			return true;
		}
		if (::ioctl(_frontend, FE_SET_VOLTAGE, secVoltage(_cablePlan.voltage)) < 0
			|| ::ioctl(_frontend, FE_SET_TONE, _cablePlan.tone ? SEC_TONE_ON : SEC_TONE_OFF) < 0)
		{
			return false;
		}
		_passive = false;
		return true;
	}

private:
	void capture(std::stop_token stopToken)
	{
		TsStreamInspector inspector;
		std::array<std::byte, 188 * 256> buffer;
		const auto startedAt = std::chrono::steady_clock::now();
		auto lastUpdate = startedAt - std::chrono::seconds {1};

		while (!stopToken.stop_requested())
		{
			pollfd descriptor {
				.fd = _dvr,
				.events = POLLIN,
				.revents = 0
			};
			const auto pollResult = ::poll(&descriptor, 1, 100);
			if (pollResult < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}
				reportStatus(std::string {"DVR polling failed: "} + std::strerror(errno));
				break;
			}

			// A DVR ring-buffer overflow is reported as POLLERR together with
			// POLLIN, followed by one EOVERFLOW read. Only an error without
			// readable data, a hang-up, or an invalid descriptor is fatal.
			if ((descriptor.revents & (POLLHUP | POLLNVAL)) != 0
				|| ((descriptor.revents & POLLERR) != 0
					&& (descriptor.revents & POLLIN) == 0))
			{
				reportStatus("DVR device disconnected or unavailable");
				break;
			}
			if (pollResult == 0 || (descriptor.revents & POLLIN) == 0)
			{
				continue;
			}

			const auto bytesRead = ::read(_dvr, buffer.data(), buffer.size());
			if (bytesRead < 0)
			{
				if (errno == EAGAIN || errno == EINTR)
				{
					continue;
				}
				if (errno == EOVERFLOW)
				{
					// Packets were lost, but the device keeps delivering data.
					// Downstream continuity checks and decoders resynchronize.
					continue;
				}
				reportStatus(std::string {"DVR read failed: "} + std::strerror(errno));
				break;
			}
			if (bytesRead == 0)
			{
				reportStatus("DVR stream ended");
				break;
			}

			const auto transportStream =
				std::span {buffer}.first(static_cast<std::size_t>(bytesRead));
			if (_transportStreamCallback)
			{
				_transportStreamCallback(transportStream);
			}
			inspector.append(transportStream);
			const auto now = std::chrono::steady_clock::now();
			if (now - lastUpdate >= std::chrono::milliseconds {500})
			{
				auto result = inspector.result();
				result.epgEvents = inspector.takeEpgEvents();
				result.durationSeconds = std::chrono::duration<double>(now - startedAt).count();
				if (_statisticsCallback)
				{
					_statisticsCallback(std::move(result));
				}
				lastUpdate = now;
			}
		}
		_active = false;
	}

	void reportStatus(std::string message)
	{
		if (_statusCallback)
		{
			_statusCallback(std::move(message));
		}
	}

	mutable std::mutex _frontendMutex;
	int _frontend {-1};
	// Guarded by the frontend mutex.
	opentv::SatelliteTuningPlan _cablePlan;
	bool _passive {};
	int _demux {-1};
	int _dvr {-1};
	std::atomic_bool _active {};
	std::jthread _thread;
	StatisticsCallback _statisticsCallback;
	StatusCallback _statusCallback;
	TransportStreamCallback _transportStreamCallback;
};

opentv::LinuxDvbSession::LinuxDvbSession()
	: _impl(std::make_unique<Impl>())
{
}

opentv::LinuxDvbSession::~LinuxDvbSession() = default;

opentv::SatelliteTuneResult opentv::LinuxDvbSession::start(
	const SatelliteTuneRequest& request,
	StatisticsCallback statisticsCallback,
	StatusCallback statusCallback,
	TransportStreamCallback transportStreamCallback)
{
	return _impl->start(
		request,
		std::move(statisticsCallback),
		std::move(statusCallback),
		std::move(transportStreamCallback));
}

void opentv::LinuxDvbSession::stop()
{
	_impl->stop();
}

bool opentv::LinuxDvbSession::isActive() const
{
	return _impl->isActive();
}

opentv::FrontendSignalStatistics opentv::LinuxDvbSession::signalStatistics() const
{
	return _impl->signalStatistics();
}

bool opentv::LinuxDvbSession::takeCableControl()
{
	return _impl->takeCableControl();
}
