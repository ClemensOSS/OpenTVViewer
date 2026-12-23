#include "PlaybackResourceMonitor.hpp"

#include <QFile>

#include <chrono>
#include <cstdint>

#ifdef Q_OS_LINUX
#include <dlfcn.h>
#include <unistd.h>
#endif

class PlaybackResourceMonitor::Impl final
{
public:
	~Impl()
	{
#ifdef Q_OS_LINUX
		if (_nvmlInitialized && _nvmlShutdown != nullptr)
		{
			_nvmlShutdown();
		}
		if (_nvmlLibrary != nullptr)
		{
			dlclose(_nvmlLibrary);
		}
#endif
	}

	[[nodiscard]] PlaybackResourceUsage sample()
	{
		PlaybackResourceUsage usage;
#ifdef Q_OS_LINUX
		usage.processCpu = sampleProcessCpu();
		sampleNvidiaUtilization(usage);
#endif
		return usage;
	}

private:
#ifdef Q_OS_LINUX
	struct NvmlDevice;
	struct NvmlUtilization
	{
		unsigned int gpu;
		unsigned int memory;
	};

	using NvmlReturn = int;
	using NvmlDeviceHandle = NvmlDevice *;
	using NvmlInit = NvmlReturn (*)();
	using NvmlShutdown = NvmlReturn (*)();
	using NvmlDeviceGetCount = NvmlReturn (*)(unsigned int *);
	using NvmlDeviceGetHandleByIndex = NvmlReturn (*)(
		unsigned int,
		NvmlDeviceHandle *);
	using NvmlDeviceGetUtilizationRates = NvmlReturn (*)(
		NvmlDeviceHandle,
		NvmlUtilization *);
	using NvmlDeviceGetDecoderUtilization = NvmlReturn (*)(
		NvmlDeviceHandle,
		unsigned int *,
		unsigned int *);

	[[nodiscard]] std::optional<std::uint64_t> processCpuTicks() const
	{
		QFile statistics {QStringLiteral("/proc/self/stat")};
		if (!statistics.open(QIODevice::ReadOnly))
		{
			return std::nullopt;
		}
		const auto data = statistics.readAll();
		const auto commandEnd = data.lastIndexOf(')');
		if (commandEnd < 0)
		{
			return std::nullopt;
		}
		const auto fields = data.mid(commandEnd + 2).simplified().split(' ');
		if (fields.size() <= 12)
		{
			return std::nullopt;
		}
		bool userTimeValid = false;
		bool systemTimeValid = false;
		const auto userTime = fields[11].toULongLong(&userTimeValid);
		const auto systemTime = fields[12].toULongLong(&systemTimeValid);
		if (!userTimeValid || !systemTimeValid)
		{
			return std::nullopt;
		}
		return userTime + systemTime;
	}

	[[nodiscard]] std::optional<double> sampleProcessCpu()
	{
		const auto ticks = processCpuTicks();
		const auto now = std::chrono::steady_clock::now();
		if (!ticks.has_value())
		{
			return std::nullopt;
		}
		if (!_lastProcessCpuTicks.has_value())
		{
			_lastProcessCpuTicks = ticks;
			_lastProcessCpuSample = now;
			return std::nullopt;
		}
		const auto elapsed = std::chrono::duration<double>(
			now - _lastProcessCpuSample).count();
		const auto clockTicks = sysconf(_SC_CLK_TCK);
		const auto consumedTicks = *ticks - *_lastProcessCpuTicks;
		_lastProcessCpuTicks = ticks;
		_lastProcessCpuSample = now;
		if (elapsed <= 0.0 || clockTicks <= 0)
		{
			return std::nullopt;
		}
		return static_cast<double>(consumedTicks)
			/ static_cast<double>(clockTicks)
			/ elapsed
			* 100.0;
	}

	template<typename Function>
	[[nodiscard]] Function nvmlFunction(const char *name) const
	{
		return reinterpret_cast<Function>(dlsym(_nvmlLibrary, name));
	}

	[[nodiscard]] bool initializeNvml()
	{
		if (_nvmlInitialized)
		{
			return true;
		}
		if (_nvmlLibrary == nullptr)
		{
			_nvmlLibrary = dlopen("libnvidia-ml.so.1", RTLD_LAZY);
			if (_nvmlLibrary == nullptr)
			{
				return false;
			}
			_nvmlInit = nvmlFunction<NvmlInit>("nvmlInit_v2");
			_nvmlShutdown = nvmlFunction<NvmlShutdown>("nvmlShutdown");
			_nvmlDeviceGetCount = nvmlFunction<NvmlDeviceGetCount>(
				"nvmlDeviceGetCount_v2");
			_nvmlDeviceGetHandleByIndex =
				nvmlFunction<NvmlDeviceGetHandleByIndex>(
					"nvmlDeviceGetHandleByIndex_v2");
			_nvmlDeviceGetUtilizationRates =
				nvmlFunction<NvmlDeviceGetUtilizationRates>(
					"nvmlDeviceGetUtilizationRates");
			_nvmlDeviceGetDecoderUtilization =
				nvmlFunction<NvmlDeviceGetDecoderUtilization>(
					"nvmlDeviceGetDecoderUtilization");
		}
		if (_nvmlInit == nullptr
			|| _nvmlDeviceGetCount == nullptr
			|| _nvmlDeviceGetHandleByIndex == nullptr
			|| _nvmlDeviceGetUtilizationRates == nullptr)
		{
			return false;
		}
		_nvmlInitialized = _nvmlInit() == 0;
		return _nvmlInitialized;
	}

	void sampleNvidiaUtilization(PlaybackResourceUsage& usage)
	{
		if (!initializeNvml())
		{
			return;
		}
		unsigned int deviceCount = 0;
		if (_nvmlDeviceGetCount(&deviceCount) != 0 || deviceCount == 0)
		{
			return;
		}
		NvmlDeviceHandle device = nullptr;
		if (_nvmlDeviceGetHandleByIndex(0, &device) != 0)
		{
			return;
		}
		NvmlUtilization utilization {};
		if (_nvmlDeviceGetUtilizationRates(device, &utilization) == 0)
		{
			usage.gpu = utilization.gpu;
		}
		if (_nvmlDeviceGetDecoderUtilization != nullptr)
		{
			unsigned int decoderUtilization = 0;
			unsigned int samplingPeriod = 0;
			if (_nvmlDeviceGetDecoderUtilization(
				device,
				&decoderUtilization,
				&samplingPeriod) == 0)
			{
				usage.videoDecoder = decoderUtilization;
			}
		}
	}

	std::optional<std::uint64_t> _lastProcessCpuTicks;
	std::chrono::steady_clock::time_point _lastProcessCpuSample;
	void *_nvmlLibrary {};
	NvmlInit _nvmlInit {};
	NvmlShutdown _nvmlShutdown {};
	NvmlDeviceGetCount _nvmlDeviceGetCount {};
	NvmlDeviceGetHandleByIndex _nvmlDeviceGetHandleByIndex {};
	NvmlDeviceGetUtilizationRates _nvmlDeviceGetUtilizationRates {};
	NvmlDeviceGetDecoderUtilization _nvmlDeviceGetDecoderUtilization {};
	bool _nvmlInitialized {};
#endif
};

PlaybackResourceMonitor::PlaybackResourceMonitor()
	: _impl(std::make_unique<Impl>())
{
}

PlaybackResourceMonitor::~PlaybackResourceMonitor() = default;

PlaybackResourceUsage PlaybackResourceMonitor::sample()
{
	return _impl->sample();
}
