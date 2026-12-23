#include "ChannelScanner.hpp"

#include "Channel.hpp"
#include "Logging.hpp"

#include "opentv/core/TsInspector.hpp"

#ifdef OPENTV_HAS_LINUX_DVB
#include "opentv/dvb/LinuxDvbTuner.hpp"
#endif

#include <QCoreApplication>
#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <mutex>
#include <ranges>
#include <thread>

namespace
{
	[[nodiscard]] std::uint32_t fullSatelliteNamespace(
		int satellitePosition,
		unsigned int frequencyKhz,
		int polarization)
	{
		const auto orbitalPosition = satellitePosition < 0
			? satellitePosition + 3600
			: satellitePosition;
		auto dvbNamespace = static_cast<std::uint32_t>(orbitalPosition) << 16U;
		dvbNamespace |= frequencyKhz / 1000U;
		dvbNamespace |= static_cast<std::uint32_t>(
			polarization & 1) << 15U;
		return dvbNamespace;
	}

	// The channel of a found service, or none for a service without video
	// or audio.
	[[nodiscard]] std::optional<ChannelEntry> scannedChannel(
		const opentv::ProgramInformation& program,
		const ChannelScanTransponder& transponder)
	{
		const auto carries = [&program](opentv::ElementaryStreamKind kind)
		{
			return std::ranges::any_of(program.streams, [kind](const auto& stream)
				{
					return stream.kind == kind;
				});
		};
		const auto hasVideo = carries(opentv::ElementaryStreamKind::Video);
		if (!hasVideo && !carries(opentv::ElementaryStreamKind::Audio))
		{
			return std::nullopt;
		}
		ChannelEntry channel {
			.satelliteName = transponder.satelliteName,
			.satellitePosition = transponder.satellitePosition,
			.serviceId = program.programNumber,
			.transportStreamId = program.transportStreamId,
			.originalNetworkId = program.originalNetworkId,
			.dvbNamespace = fullSatelliteNamespace(
				transponder.satellitePosition,
				transponder.frequencyKhz,
				transponder.polarization),
			.frequencyKhz = transponder.frequencyKhz,
			.symbolRate = transponder.symbolRate,
			.polarization = transponder.polarization,
			.fec = transponder.fec,
			.system = transponder.system,
			.modulation = transponder.modulation
		};
		applyProgramInformation(channel, program, true);
		if (channel.name.isEmpty())
		{
			channel.name = QObject::tr("Service %1").arg(program.programNumber);
		}
		if (program.serviceType == 0)
		{
			channel.serviceType = hasVideo ? 1 : 2;
		}
		const auto hasValidNetworkIds = program.originalNetworkId != 0
			&& !(program.originalNetworkId == 1
				&& program.transportStreamId < 2)
			&& program.originalNetworkId < 0xff00;
		if (hasValidNetworkIds)
		{
			channel.dvbNamespace &= 0xffff0000U;
		}
		return channel;
	}

#ifdef OPENTV_HAS_LINUX_DVB
	[[nodiscard]] QVariantMap signalMap(
		const opentv::FrontendSignalStatistics& signal)
	{
		const auto translate = [](const char *text)
		{
			return QCoreApplication::translate("AppController", text);
		};
		if (signal.strengthPercent > 0)
		{
			return {
				{"available", true},
				{"minimum", 0.0},
				{"maximum", 100.0},
				{"value", signal.strengthPercent},
				{"text", translate("%1% signal").arg(signal.strengthPercent)}
			};
		}
		if (signal.hasSignalStrengthDb)
		{
			const auto decibels = signal.signalStrengthMilliDb / 1000.0;
			return {
				{"available", true},
				{"minimum", -100.0},
				{"maximum", 0.0},
				{"value", decibels},
				{"text", translate("%1 dBm").arg(decibels, 0, 'f', 1)}
			};
		}
		if (signal.signalToNoisePercent > 0)
		{
			return {
				{"available", true},
				{"minimum", 0.0},
				{"maximum", 100.0},
				{"value", signal.signalToNoisePercent},
				{"text", translate("%1% quality").arg(
					signal.signalToNoisePercent)}
			};
		}
		if (signal.hasSignalToNoiseDb)
		{
			const auto decibels = signal.signalToNoiseMilliDb / 1000.0;
			return {
				{"available", true},
				{"minimum", 0.0},
				{"maximum", 20.0},
				{"value", decibels},
				{"text", translate("%1 dB CNR").arg(decibels, 0, 'f', 1)}
			};
		}
		return {
			{"available", false},
			{"minimum", 0.0},
			{"maximum", 100.0},
			{"value", 0.0},
			{"text", translate("Not reported")}
		};
	}
#endif
}

ChannelScanner::ChannelScanner(QObject *parent)
	: QObject(parent)
{
}

ChannelScanner::~ChannelScanner()
{
	stopAndJoin();
}

bool ChannelScanner::start(ChannelScanRequest request)
{
#ifdef OPENTV_HAS_LINUX_DVB
	stopAndJoin();
	_thread = std::jthread(
		[this, request = std::move(request)](std::stop_token stopToken) mutable
		{
			run(std::move(request), stopToken);
		});
	return true;
#else
	Q_UNUSED(request)
	return false;
#endif
}

void ChannelScanner::cancel()
{
	if (_thread.joinable())
	{
		_thread.request_stop();
	}
}

void ChannelScanner::run(
	ChannelScanRequest request,
	std::stop_token stopToken)
{
#ifdef OPENTV_HAS_LINUX_DVB
	QVector<ChannelEntry> discoveredChannels;
	for (int transponderIndex = 0;
		transponderIndex < request.transponders.size()
			&& !stopToken.stop_requested();
		++transponderIndex)
	{
		const auto transponder = request.transponders[transponderIndex];
		qCDebug(dvbLog).noquote()
			<< "Scanning transponder" << transponderIndex + 1 << "of"
			<< request.transponders.size()
			<< transponder.satelliteName << transponder.label;
		QMetaObject::invokeMethod(
			this,
			[this,
			 transponderIndex,
			 satelliteName = transponder.satelliteName,
			 label = transponder.label]()
			{
				emit transponderStarted(
					transponderIndex,
					satelliteName,
					label);
			},
			Qt::QueuedConnection);

		const opentv::SatelliteTuneRequest tuneRequest {
			.frontendPath = request.frontendPath.toStdString(),
			.frequencyKhz = transponder.frequencyKhz,
			.symbolRate = transponder.symbolRate,
			.polarization = transponder.polarization,
			.fec = transponder.fec,
			.system = transponder.system,
			.modulation = transponder.modulation,
			.routing = transponder.routing
		};
		std::mutex resultMutex;
		opentv::TsInspectionResult latestResult;
		opentv::LinuxDvbSession scanSession;
		const auto tuneResult = scanSession.start(
			tuneRequest,
			[&resultMutex, &latestResult](opentv::TsInspectionResult result)
			{
				const std::scoped_lock lock {resultMutex};
				latestResult = std::move(result);
			},
			[](std::string)
			{
			});
		const auto publishSignal =
			[this](const opentv::FrontendSignalStatistics& statistics)
			{
				const auto signal = signalMap(statistics);
				QMetaObject::invokeMethod(
					this,
					[this, signal]()
					{
						emit signalUpdated(signal);
					},
					Qt::QueuedConnection);
			};

		if (tuneResult.hasLock)
		{
			qCDebug(dvbLog).noquote()
				<< "Locked transponder" << transponder.label;
			publishSignal(scanSession.signalStatistics());
			const auto captureStarted = std::chrono::steady_clock::now();
			auto nextSignalUpdate = captureStarted
				+ std::chrono::milliseconds {250};
			while (!stopToken.stop_requested())
			{
				std::this_thread::sleep_for(std::chrono::milliseconds {100});
				const auto now = std::chrono::steady_clock::now();
				if (now >= nextSignalUpdate)
				{
					publishSignal(scanSession.signalStatistics());
					nextSignalUpdate = now + std::chrono::milliseconds {250};
				}
				const auto elapsed = now - captureStarted;
				auto metadataReady = false;
				{
					const std::scoped_lock lock {resultMutex};
					metadataReady = !latestResult.programs.empty()
						&& std::ranges::all_of(
							latestResult.programs,
							[](const opentv::ProgramInformation& program)
							{
								return !program.serviceName.empty()
									&& !program.streams.empty();
							});
				}
				if ((metadataReady
						&& elapsed >= std::chrono::milliseconds {1500})
					|| elapsed >= std::chrono::milliseconds {3500})
				{
					break;
				}
			}
			scanSession.stop();

			opentv::TsInspectionResult result;
			{
				const std::scoped_lock lock {resultMutex};
				result = latestResult;
			}
			for (const auto& program : result.programs)
			{
				auto channel = scannedChannel(program, transponder);
				if (!channel.has_value())
				{
					continue;
				}
				for (auto& existing : discoveredChannels)
				{
					// The same network ids on another frequency: both need the
					// frequency in their namespace to stay apart.
					if (existing.dvbNamespace == channel->dvbNamespace
						&& existing.transportStreamId == channel->transportStreamId
						&& existing.originalNetworkId == channel->originalNetworkId
						&& existing.frequencyKhz != channel->frequencyKhz)
					{
						existing.dvbNamespace = fullSatelliteNamespace(
							transponder.satellitePosition,
							existing.frequencyKhz,
							existing.polarization);
						channel->dvbNamespace = fullSatelliteNamespace(
							transponder.satellitePosition,
							transponder.frequencyKhz,
							transponder.polarization);
					}
				}
				const auto identity = channelIdentity(*channel);
				const auto duplicate = std::ranges::any_of(discoveredChannels,
					[&identity](const ChannelEntry& existing)
					{
						return channelIdentity(existing) == identity;
					});
				if (!duplicate)
				{
					discoveredChannels.prepend(std::move(*channel));
				}
			}
		}
		else
		{
			qCDebug(dvbLog).noquote()
				<< "No lock for transponder" << transponder.label << ':'
				<< QString::fromStdString(tuneResult.message);
		}

		const auto progress = transponderIndex + 1;
		const auto resultSnapshot = discoveredChannels;
		QMetaObject::invokeMethod(
			this,
			[this, progress, resultSnapshot]()
			{
				emit progressUpdated(progress, resultSnapshot);
			},
			Qt::QueuedConnection);
	}

	const auto cancelled = stopToken.stop_requested();
	QMetaObject::invokeMethod(
		this,
		[this, results = std::move(discoveredChannels), cancelled]() mutable
		{
			emit finished(std::move(results), cancelled);
		},
		Qt::QueuedConnection);
#else
	Q_UNUSED(request)
	Q_UNUSED(stopToken)
#endif
}

void ChannelScanner::stopAndJoin()
{
	if (!_thread.joinable())
	{
		return;
	}
	_thread.request_stop();
	_thread.join();
}
