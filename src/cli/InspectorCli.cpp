#include "opentv/core/TsInspector.hpp"
#include "InspectorCli.hpp"
#include "../app/Logging.hpp"

#ifdef OPENTV_HAS_LINUX_DVB
#include "opentv/dvb/LinuxDvbDiscovery.hpp"
#include "opentv/dvb/LinuxDvbTuner.hpp"
#endif

#include <chrono>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
	void printServiceInformation(const opentv::TsInspectionResult& result)
	{
		for (const auto& program : result.programs)
		{
			std::cout << "Service " << program.programNumber;
			if (!program.serviceName.empty())
			{
				std::cout << " \"" << program.serviceName << "\"";
			}
			if (!program.providerName.empty())
			{
				std::cout << " (" << program.providerName << ")";
			}
			std::cout << ": PMT=" << program.pmtPid << ", PCR=" << program.pcrPid << "\n";
			for (const auto& stream : program.streams)
			{
				std::cout << "  " << stream.description << ": PID=" << stream.pid;
				if (!stream.language.empty())
				{
					std::cout << ", language=" << stream.language;
				}
				if (stream.kind == opentv::ElementaryStreamKind::Subtitle)
				{
					std::cout << ", subtitle_type=0x" << std::hex
						<< static_cast<int>(stream.subtitleType) << std::dec
						<< ", composition_page=" << stream.compositionPageId
						<< ", ancillary_page=" << stream.ancillaryPageId;
				}
				else if (stream.kind == opentv::ElementaryStreamKind::Teletext)
				{
					std::cout << ", teletext_type="
						<< static_cast<int>(stream.teletextType)
						<< ", page="
						<< static_cast<int>(stream.teletextMagazine == 0
							? 8
							: stream.teletextMagazine)
						<< std::hex << static_cast<int>(stream.teletextPage)
						<< std::dec;
				}
				std::cout << "\n";
			}
			for (const auto& access : program.ecmPids)
			{
				std::cout << "  ECM: PID=" << access.pid
					<< ", CAID=0x" << std::hex << access.systemId << std::dec << "\n";
			}
		}
		for (const auto& access : result.emmPids)
		{
			std::cout << "EMM: PID=" << access.pid
				<< ", CAID=0x" << std::hex << access.systemId << std::dec << "\n";
		}
	}

	int listAdapters()
	{
#ifdef OPENTV_HAS_LINUX_DVB
		const auto frontends = opentv::LinuxDvbDiscovery::discover();
		qCInfo(dvbLog) << "Discovered" << frontends.size() << "DVB frontends";

		if (frontends.empty())
		{
			std::cout << "No DVB frontends found.\n";
			return 0;
		}

		for (const auto& frontend : frontends)
		{
			qCDebug(dvbLog).noquote()
				<< "Frontend" << frontend.adapter << frontend.frontend
				<< QString::fromStdString(frontend.description)
				<< (frontend.isAccessible ? "is accessible" : "is unavailable");
			std::cout << "adapter" << frontend.adapter << "/frontend" << frontend.frontend
				<< (frontend.description.empty() ? "" : "  " + frontend.description)
				<< "  " << (frontend.isAccessible ? "accessible" : "device nodes unavailable")
				<< "\n";
		}
#else
		std::cout << "DVB device discovery is available on Linux only.\n";
#endif
		return 0;
	}

	int inspectFile(const QString& path)
	{
		std::ifstream input(path.toStdString(), std::ios::binary);

		if (!input)
		{
			qCWarning(inspectionLog).noquote()
				<< "Unable to open transport stream" << path;
			std::cerr << "Unable to open " << path.toStdString() << ".\n";
			return 1;
		}

		const std::vector<char> characters {
			std::istreambuf_iterator<char> {input},
			std::istreambuf_iterator<char> {}
		};
		std::vector<std::byte> data;
		data.reserve(characters.size());

		for (const auto character : characters)
		{
			data.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
		}

		const opentv::TsInspector inspector;
		const auto result = inspector.inspect(data);
		qCInfo(inspectionLog).noquote()
			<< "Inspected" << path << ":" << result.packetCount
			<< "packets," << result.invalidPacketCount << "invalid,"
			<< result.pids.size() << "PIDs and" << result.programs.size()
			<< "services";
		std::cout << "Packets: " << result.packetCount << "\n"
			<< "Invalid packets: " << result.invalidPacketCount << "\n";

		for (const auto& pid : result.pids)
		{
			std::cout << "PID " << pid.pid
				<< ": packets=" << pid.packetCount
				<< ", payload-bytes=" << pid.payloadBytes
				<< ", continuity-errors=" << pid.continuityErrors << "\n";
		}
		printServiceInformation(result);

		return 0;
	}

	int tuneSatellite(const QStringList& arguments)
	{
#ifdef OPENTV_HAS_LINUX_DVB
		const auto polarizationArgument = arguments[6];
		const auto polarization = polarizationArgument == "H" ? 0
			: polarizationArgument == "V" ? 1
			: polarizationArgument == "L" ? 2
			: polarizationArgument == "R" ? 3
			: -1;
		if (polarization < 0)
		{
			std::cerr << "Polarization must be H, V, L, or R.\n";
			return 2;
		}
		const auto switchInput = opentv::parseSatelliteInput(
			arguments[10].toStdString(),
			opentv::SatelliteDistribution::Diseqc);
		if (!switchInput)
		{
			std::cerr << "The DiSEqC port must be Direct, A, B, C, or D.\n";
			return 2;
		}

		const opentv::SatelliteTuneRequest request {
			.frontendPath = arguments[3].toStdString(),
			.frequencyKhz = static_cast<unsigned int>(
				std::stoul(arguments[4].toStdString())),
			.symbolRate = static_cast<unsigned int>(
				std::stoul(arguments[5].toStdString())),
			.polarization = polarization,
			.fec = std::stoi(arguments[7].toStdString()),
			.system = std::stoi(arguments[8].toStdString()),
			.modulation = std::stoi(arguments[9].toStdString()),
			.routing = {.input = *switchInput}
		};
		qCInfo(dvbLog).noquote()
			<< "Tuning" << arguments[3] << "to" << request.frequencyKhz
			<< "kHz at" << request.symbolRate << "symbols/s";
		const auto result = opentv::LinuxDvbTuner::tuneSatellite(request);
		std::cout << result.message << "\n";
		return result.hasLock ? 0 : 1;
#else
		Q_UNUSED(arguments)
		std::cerr << "Satellite tuning is available on Linux only.\n";
		return 2;
#endif
	}

	int analyzeSatellite(const QStringList& arguments)
	{
#ifdef OPENTV_HAS_LINUX_DVB
		const auto polarizationArgument = arguments[6];
		const auto polarization = polarizationArgument == "H" ? 0
			: polarizationArgument == "V" ? 1
			: polarizationArgument == "L" ? 2
			: polarizationArgument == "R" ? 3
			: -1;
		if (polarization < 0)
		{
			std::cerr << "Polarization must be H, V, L, or R.\n";
			return 2;
		}
		const auto switchInput = opentv::parseSatelliteInput(
			arguments[10].toStdString(),
			opentv::SatelliteDistribution::Diseqc);
		if (!switchInput)
		{
			std::cerr << "The DiSEqC port must be Direct, A, B, C, or D.\n";
			return 2;
		}

		const opentv::SatelliteTuneRequest request {
			.frontendPath = arguments[3].toStdString(),
			.frequencyKhz = static_cast<unsigned int>(
				std::stoul(arguments[4].toStdString())),
			.symbolRate = static_cast<unsigned int>(
				std::stoul(arguments[5].toStdString())),
			.polarization = polarization,
			.fec = std::stoi(arguments[7].toStdString()),
			.system = std::stoi(arguments[8].toStdString()),
			.modulation = std::stoi(arguments[9].toStdString()),
			.routing = {.input = *switchInput}
		};
		const auto durationSeconds = std::chrono::seconds {
			std::stoul(arguments[11].toStdString())
		};
		qCInfo(dvbLog).noquote()
			<< "Analyzing" << arguments[3] << "at" << request.frequencyKhz
			<< "kHz for" << durationSeconds.count() << "seconds";
		std::mutex resultMutex;
		opentv::TsInspectionResult latestResult;
		opentv::LinuxDvbSession session;
		const auto tuneResult = session.start(
			request,
			[&resultMutex, &latestResult](opentv::TsInspectionResult result)
			{
				const std::scoped_lock lock {resultMutex};
				latestResult = std::move(result);
			},
			[](std::string message)
			{
				std::cerr << message << "\n";
			});
		std::cout << tuneResult.message << "\n";
		if (!session.isActive())
		{
			return 1;
		}

		std::this_thread::sleep_for(durationSeconds);
		session.stop();
		const std::scoped_lock lock {resultMutex};
		std::cout << "Packets: " << latestResult.packetCount << "\n"
			<< "Invalid packets: " << latestResult.invalidPacketCount << "\n";
		for (const auto& pid : latestResult.pids)
		{
			const auto bitrateKbps = latestResult.durationSeconds > 0.0
				? static_cast<unsigned long long>(
					static_cast<double>(pid.packetCount) * 188.0 * 8.0
					/ latestResult.durationSeconds / 1000.0)
				: 0;
			std::cout << "PID " << pid.pid
				<< ": packets=" << pid.packetCount
				<< ", bitrate-kbit/s=" << bitrateKbps
				<< ", payload-bytes=" << pid.payloadBytes
				<< ", continuity-errors=" << pid.continuityErrors << "\n";
		}
		printServiceInformation(latestResult);
		return latestResult.packetCount > 0 ? 0 : 1;
#else
		Q_UNUSED(arguments)
		std::cerr << "Live satellite analysis is available on Linux only.\n";
		return 2;
#endif
	}
}

int runInspectorCli(const QStringList& arguments)
{
	if (arguments.size() == 3 && arguments[2] == QStringLiteral("--list-adapters"))
	{
		return listAdapters();
	}

	if (arguments.size() == 4 && arguments[2] == QStringLiteral("--file"))
	{
		return inspectFile(arguments[3]);
	}

	if (arguments.size() == 11 && arguments[2] == QStringLiteral("--tune-satellite"))
	{
		return tuneSatellite(arguments);
	}

	if (arguments.size() == 12 && arguments[2] == QStringLiteral("--analyze-satellite"))
	{
		return analyzeSatellite(arguments);
	}

	std::cerr << "Usage:\n"
		<< "  opentv-inspector --cli --list-adapters\n"
		<< "  opentv-inspector --cli --file <transport-stream.ts>\n"
		<< "  opentv-inspector --cli --tune-satellite <frontend> <frequency-kHz> <symbol-rate> <H|V|L|R> <fec> <system> <modulation> <Direct|A|B|C|D>\n"
		<< "  opentv-inspector --cli --analyze-satellite <frontend> <frequency-kHz> <symbol-rate> <H|V|L|R> <fec> <system> <modulation> <Direct|A|B|C|D> <seconds>\n";
	std::cerr << "  Add --log <category>=<level>; use --log-categories for choices.\n";
	return 2;
}
