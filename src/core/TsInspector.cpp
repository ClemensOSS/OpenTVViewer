#include "opentv/core/TsInspector.hpp"
#include "opentv/core/DvbText.hpp"
#include "opentv/core/PesPacket.hpp"
#include "opentv/core/TeletextPage.hpp"

#include <algorithm>
#include <limits>
#include <map>

namespace
{
	constexpr std::size_t TransportPacketSize = 188;
	constexpr std::uint8_t SyncByte = 0x47;

	[[nodiscard]] std::uint8_t toInteger(std::byte value)
	{
		return std::to_integer<std::uint8_t>(value);
	}

	[[nodiscard]] std::uint16_t read16(std::span<const std::byte> data, std::size_t offset)
	{
		return static_cast<std::uint16_t>(toInteger(data[offset]) << 8U)
			| static_cast<std::uint16_t>(toInteger(data[offset + 1]));
	}

	[[nodiscard]] int decodeBcd(std::byte value)
	{
		const auto byte = toInteger(value);
		const auto tens = (byte >> 4U) & 0x0fU;
		const auto units = byte & 0x0fU;
		return tens <= 9 && units <= 9
			? static_cast<int>(tens * 10 + units)
			: -1;
	}

	[[nodiscard]] std::int64_t decodeDvbDateTime(
		std::span<const std::byte> data)
	{
		if (data.size() < 5
			|| std::ranges::all_of(
				data.first(5),
				[](std::byte value)
				{
					return value == std::byte {0xff};
				}))
		{
			return -1;
		}
		const auto modifiedJulianDay = read16(data, 0);
		const auto hour = decodeBcd(data[2]);
		const auto minute = decodeBcd(data[3]);
		const auto second = decodeBcd(data[4]);
		if (hour < 0 || hour > 23
			|| minute < 0 || minute > 59
			|| second < 0 || second > 59)
		{
			return -1;
		}
		constexpr std::int64_t UnixEpochModifiedJulianDay = 40587;
		return (static_cast<std::int64_t>(modifiedJulianDay)
				- UnixEpochModifiedJulianDay) * 24 * 60 * 60
			+ hour * 60 * 60
			+ minute * 60
			+ second;
	}

	[[nodiscard]] std::uint32_t decodeDvbDuration(
		std::span<const std::byte> data)
	{
		if (data.size() < 3)
		{
			return 0;
		}
		const auto hour = decodeBcd(data[0]);
		const auto minute = decodeBcd(data[1]);
		const auto second = decodeBcd(data[2]);
		if (hour < 0 || minute < 0 || minute > 59
			|| second < 0 || second > 59)
		{
			return 0;
		}
		return static_cast<std::uint32_t>(
			hour * 60 * 60 + minute * 60 + second);
	}

	void appendConditionalAccess(
		std::vector<opentv::ConditionalAccessInformation>& entries,
		std::uint16_t pid,
		std::uint16_t systemId)
	{
		const auto duplicate = std::ranges::find_if(entries,
			[pid, systemId](const auto& entry)
			{
				return entry.pid == pid && entry.systemId == systemId;
			});
		if (duplicate == entries.end())
		{
			entries.push_back({.pid = pid, .systemId = systemId});
		}
	}

	[[nodiscard]] bool isVideoStream(std::uint8_t streamType)
	{
		switch (streamType)
		{
			case 0x01:
			case 0x02:
			case 0x10:
			case 0x1b:
			case 0x24:
			case 0x42:
				return true;
			default:
				return false;
		}
	}

	[[nodiscard]] bool isAudioStream(std::uint8_t streamType)
	{
		switch (streamType)
		{
			case 0x03:
			case 0x04:
			case 0x0f:
			case 0x11:
			case 0x81:
			case 0x87:
				return true;
			default:
				return false;
		}
	}

	[[nodiscard]] std::string streamDescription(
		std::uint8_t streamType,
		opentv::ElementaryStreamKind kind)
	{
		if (kind == opentv::ElementaryStreamKind::Teletext)
		{
			return "Teletext";
		}
		if (kind == opentv::ElementaryStreamKind::Subtitle)
		{
			return "DVB subtitles";
		}

		switch (streamType)
		{
			case 0x01: return "MPEG-1 video";
			case 0x02: return "MPEG-2 video";
			case 0x03: return "MPEG-1 audio";
			case 0x04: return "MPEG-2 audio";
			case 0x0f: return "AAC audio";
			case 0x10: return "MPEG-4 video";
			case 0x11: return "AAC LATM audio";
			case 0x1b: return "H.264/AVC video";
			case 0x24: return "H.265/HEVC video";
			case 0x42: return "AVS video";
			case 0x81: return "AC-3 audio";
			case 0x87: return "E-AC-3 audio";
			case 0x06: return "Private data";
			default: return "Data";
		}
	}
}

void opentv::TsStreamInspector::append(std::span<const std::byte> data)
{
	const auto buffered = !_pendingData.empty();
	if (buffered)
	{
		_pendingData.insert(_pendingData.end(), data.begin(), data.end());
		data = _pendingData;
	}
	std::size_t offset = 0;

	while (offset + TransportPacketSize <= data.size())
	{
		if (toInteger(data[offset]) != SyncByte)
		{
			++_result.invalidPacketCount;
			auto nextSyncOffset = offset + 1;
			while (nextSyncOffset < data.size())
			{
				const auto isSyncByte = toInteger(data[nextSyncOffset]) == SyncByte;
				const auto canConfirmNextPacket = nextSyncOffset + TransportPacketSize < data.size();
				if (isSyncByte
					&& (!canConfirmNextPacket
						|| toInteger(data[nextSyncOffset + TransportPacketSize]) == SyncByte))
				{
					break;
				}
				++nextSyncOffset;
			}

			if (nextSyncOffset == data.size())
			{
				offset = data.size() - (TransportPacketSize - 1);
				break;
			}
			offset = nextSyncOffset;
			continue;
		}

		inspectPacket(data.subspan(offset, TransportPacketSize));
		offset += TransportPacketSize;
	}

	if (buffered)
	{
		_pendingData.erase(_pendingData.begin(), _pendingData.begin() + static_cast<std::ptrdiff_t>(offset));
	}
	else if (offset < data.size())
	{
		_pendingData.assign(data.begin() + static_cast<std::ptrdiff_t>(offset), data.end());
	}
}

void opentv::TsStreamInspector::reset()
{
	_result = {};
	_pendingData.clear();
	_pidIndexes.clear();
	_continuityStates.clear();
	_sectionAssemblers.clear();
	_teletextPesAssemblers.clear();
	_teletextSubtitlePages.clear();
	_teletextSubtitleCandidates.clear();
	_teletextPids.clear();
	_pmtPrograms.clear();
	_programs.clear();
	_serviceDescriptions.clear();
	_emmPids.clear();
	_epgEvents.clear();
	_pendingEpgEvents.clear();
	_transportStreamId = 0;
	_originalNetworkId = 0;
}

opentv::TsInspectionResult opentv::TsStreamInspector::result() const
{
	auto snapshot = _result;
	std::ranges::sort(snapshot.pids, {}, &PidStatistics::pid);
	for (const auto& [programNumber, storedProgram] : _programs)
	{
		auto program = storedProgram;
		program.transportStreamId = _transportStreamId;
		program.originalNetworkId = _originalNetworkId;
		if (const auto service = _serviceDescriptions.find(programNumber);
			service != _serviceDescriptions.end())
		{
			program.serviceName = service->second.name;
			program.providerName = service->second.provider;
			program.serviceType = service->second.serviceType;
		}
		std::stable_sort(
			program.streams.begin(),
			program.streams.end(),
			[](const auto& left, const auto& right)
			{
				return left.pid < right.pid;
			});
		std::ranges::sort(program.ecmPids, {}, &ConditionalAccessInformation::pid);
		snapshot.programs.push_back(std::move(program));
	}
	std::ranges::sort(snapshot.programs, {}, &ProgramInformation::programNumber);
	snapshot.emmPids = _emmPids;
	std::ranges::sort(snapshot.emmPids, {}, &ConditionalAccessInformation::pid);
	return snapshot;
}

std::vector<opentv::EpgEventInformation>
opentv::TsStreamInspector::takeEpgEvents()
{
	auto events = std::move(_pendingEpgEvents);
	_pendingEpgEvents.clear();
	return events;
}

void opentv::TsStreamInspector::inspectPacket(std::span<const std::byte> packet)
{
	++_result.packetCount;
	const auto pid = static_cast<std::uint16_t>((toInteger(packet[1]) & 0x1fU) << 8U)
		| static_cast<std::uint16_t>(toInteger(packet[2]));
	const auto payloadUnitStart = (toInteger(packet[1]) & 0x40U) != 0;
	const auto adaptationFieldControl = static_cast<std::uint8_t>((toInteger(packet[3]) >> 4U) & 0x03U);
	const auto continuityCounter = static_cast<std::uint8_t>(toInteger(packet[3]) & 0x0fU);

	if (adaptationFieldControl == 0)
	{
		++_result.invalidPacketCount;
		return;
	}

	auto [indexIterator, wasInserted] = _pidIndexes.emplace(pid, _result.pids.size());
	if (wasInserted)
	{
		_result.pids.push_back(PidStatistics {.pid = static_cast<std::uint16_t>(pid)});
	}

	auto& statistics = _result.pids[indexIterator->second];
	++statistics.packetCount;
	const auto hasPayload = adaptationFieldControl == 1 || adaptationFieldControl == 3;
	auto payloadOffset = std::size_t {4};
	auto discontinuityIndicator = false;

	if (adaptationFieldControl == 2 || adaptationFieldControl == 3)
	{
		const auto adaptationLength = static_cast<std::size_t>(toInteger(packet[payloadOffset]));
		payloadOffset += adaptationLength + 1;

		if (payloadOffset > packet.size())
		{
			++_result.invalidPacketCount;
			return;
		}

		if (adaptationLength > 0)
		{
			discontinuityIndicator = (toInteger(packet[5]) & 0x80U) != 0;
		}
	}

	if (!hasPayload)
	{
		return;
	}

	statistics.payloadBytes += packet.size() - payloadOffset;
	auto& continuityState = _continuityStates[pid];

	constexpr std::uint16_t NullPacketPid = 0x1fff;
	if (pid != NullPacketPid && continuityState.hasValue && !discontinuityIndicator)
	{
		const auto expected = static_cast<std::uint8_t>((continuityState.value + 1U) & 0x0fU);
		if (continuityCounter != expected)
		{
			++statistics.continuityErrors;
		}
	}

	continuityState = ContinuityState {.hasValue = true, .value = continuityCounter};
	processPayload(pid, payloadUnitStart, packet.subspan(payloadOffset));
}

void opentv::TsStreamInspector::processPayload(
	std::uint16_t pid,
	bool payloadUnitStart,
	std::span<const std::byte> payload)
{
	if (_teletextPids.contains(pid))
	{
		appendTeletextPes(pid, payloadUnitStart, payload);
	}
	const auto isSectionPid = pid == 0
		|| pid == 1
		|| pid == 0x11
		|| pid == 0x12
		|| _pmtPrograms.contains(pid);
	if (!isSectionPid || payload.empty())
	{
		return;
	}

	auto& assembler = _sectionAssemblers[pid];
	if (!payloadUnitStart)
	{
		if (!assembler.data.empty())
		{
			appendSectionData(pid, payload);
		}
		return;
	}

	const auto pointerField = static_cast<std::size_t>(toInteger(payload.front()));
	if (pointerField + 1 > payload.size())
	{
		assembler = {};
		return;
	}

	if (!assembler.data.empty() && pointerField > 0)
	{
		appendSectionData(pid, payload.subspan(1, pointerField));
	}
	if (!assembler.data.empty())
	{
		assembler = {};
	}
	appendSectionData(pid, payload.subspan(pointerField + 1));
}

void opentv::TsStreamInspector::appendTeletextPes(
	std::uint16_t pid,
	bool payloadUnitStart,
	std::span<const std::byte> payload)
{
	auto& assembler = _teletextPesAssemblers[pid];
	if (payloadUnitStart)
	{
		assembler = {};
	}
	else if (assembler.data.empty())
	{
		return;
	}
	assembler.data.insert(assembler.data.end(), payload.begin(), payload.end());
	if (assembler.data.size() >= 6 && assembler.expectedSize == 0)
	{
		assembler.expectedSize = privateStreamPesPacketSize(assembler.data);
		if (assembler.expectedSize == 0)
		{
			assembler = {};
			return;
		}
	}
	if (assembler.expectedSize == 0
		|| assembler.data.size() < assembler.expectedSize)
	{
		return;
	}
	processTeletextPes(
		pid,
		std::span {assembler.data}.first(assembler.expectedSize));
	assembler = {};
}

void opentv::TsStreamInspector::processTeletextPes(
	std::uint16_t pid,
	std::span<const std::byte> packet)
{
	if (packet.size() < 9)
	{
		return;
	}
	const auto payloadOffset = std::size_t {9}
		+ toInteger(packet[8]);
	if (payloadOffset >= packet.size())
	{
		return;
	}
	auto& candidates = _teletextSubtitleCandidates[pid];
	std::vector<int> pagesWithText;
	for (const auto& unit : inspectTeletextDataUnits(
		packet.subspan(payloadOffset)))
	{
		if (unit.magazine < 1 || unit.magazine > 8)
		{
			continue;
		}
		auto& candidate = candidates[static_cast<std::size_t>(unit.magazine)];
		if (unit.row == 0)
		{
			candidate = unit.subtitleHeader ? unit.page : 0;
		}
		else if (unit.hasVisibleText && candidate >= 100 && candidate <= 899)
		{
			pagesWithText.push_back(candidate);
		}
	}
	for (const auto page : pagesWithText)
	{
		auto& detectedPages = _teletextSubtitlePages[pid];
		if (std::ranges::find(detectedPages, page) != detectedPages.end())
		{
			continue;
		}
		detectedPages.push_back(page);
		const auto magazine = page / 100;
		const auto pageByte = static_cast<std::uint8_t>(
			((page / 10) % 10) << 4 | (page % 10));
		for (auto& [programNumber, program] : _programs)
		{
			(void)programNumber;
			const auto existingPage = std::ranges::find_if(
				program.streams,
				[pid, magazine, pageByte](const auto& stream)
				{
					return stream.pid == pid
						&& stream.kind == ElementaryStreamKind::Teletext
						&& (stream.teletextType == 0x02
							|| stream.teletextType == 0x05)
						&& stream.teletextMagazine
							== (magazine == 8 ? 0 : magazine)
						&& stream.teletextPage == pageByte;
				});
			if (existingPage != program.streams.end())
			{
				continue;
			}
			const auto source = std::ranges::find_if(
				program.streams,
				[pid](const auto& stream)
				{
					return stream.pid == pid
						&& stream.kind == ElementaryStreamKind::Teletext;
				});
			if (source != program.streams.end())
			{
				auto detected = *source;
				detected.teletextType = 0x02;
				detected.teletextMagazine = static_cast<std::uint8_t>(
					magazine == 8 ? 0 : magazine);
				detected.teletextPage = pageByte;
				program.streams.push_back(std::move(detected));
			}
		}
	}
}

void opentv::TsStreamInspector::appendSectionData(
	std::uint16_t pid,
	std::span<const std::byte> data)
{
	auto& assembler = _sectionAssemblers[pid];
	assembler.data.insert(assembler.data.end(), data.begin(), data.end());

	while (!assembler.data.empty())
	{
		if (toInteger(assembler.data.front()) == 0xffU)
		{
			assembler = {};
			return;
		}
		if (assembler.data.size() < 3)
		{
			return;
		}

		if (assembler.expectedSize == 0)
		{
			const auto sectionLength = static_cast<std::size_t>(
				(toInteger(assembler.data[1]) & 0x0fU) << 8U)
				| static_cast<std::size_t>(toInteger(assembler.data[2]));
			assembler.expectedSize = sectionLength + 3;
			if (assembler.expectedSize < 7 || assembler.expectedSize > 4096)
			{
				assembler = {};
				return;
			}
		}
		if (assembler.data.size() < assembler.expectedSize)
		{
			return;
		}

		const auto sectionSize = assembler.expectedSize;
		processSection(pid, std::span {assembler.data}.first(sectionSize));
		assembler.data.erase(
			assembler.data.begin(),
			assembler.data.begin() + static_cast<std::ptrdiff_t>(sectionSize));
		assembler.expectedSize = 0;
	}
}

void opentv::TsStreamInspector::processSection(
	std::uint16_t pid,
	std::span<const std::byte> section)
{
	if (section.size() < 12
		|| (toInteger(section[1]) & 0x80U) == 0
		|| (toInteger(section[5]) & 0x01U) == 0)
	{
		return;
	}

	switch (toInteger(section.front()))
	{
		case 0x00:
			if (pid == 0)
			{
				parsePat(section);
			}
			break;
		case 0x01:
			if (pid == 1)
			{
				parseCat(section);
			}
			break;
		case 0x02:
			if (const auto program = _pmtPrograms.find(pid);
				program != _pmtPrograms.end() && program->second == read16(section, 3))
			{
				parsePmt(section);
			}
			break;
		case 0x42:
			if (pid == 0x11)
			{
				parseSdt(section);
			}
			break;
		default:
			if (pid == 0x12
				&& toInteger(section.front()) >= 0x4e
				&& toInteger(section.front()) <= 0x6f)
			{
				parseEit(section);
			}
			break;
	}
}

void opentv::TsStreamInspector::parsePat(std::span<const std::byte> section)
{
	if (section.size() < 12)
	{
		return;
	}

	_transportStreamId = read16(section, 3);
	for (auto offset = std::size_t {8}; offset + 4 <= section.size() - 4; offset += 4)
	{
		const auto programNumber = read16(section, offset);
		if (programNumber == 0)
		{
			continue;
		}
		const auto pmtPid = static_cast<std::uint16_t>(
			(toInteger(section[offset + 2]) & 0x1fU) << 8U)
			| static_cast<std::uint16_t>(toInteger(section[offset + 3]));
		_pmtPrograms[pmtPid] = programNumber;
		auto [programIterator, wasInserted] = _programs.try_emplace(programNumber);
		auto& program = programIterator->second;
		program.programNumber = programNumber;
		program.pmtPid = pmtPid;
		program.transportStreamId = _transportStreamId;
		if (wasInserted)
		{
			program.pcrPid = 0x1fff;
		}
	}
}

void opentv::TsStreamInspector::parsePmt(std::span<const std::byte> section)
{
	if (section.size() < 16)
	{
		return;
	}

	const auto programNumber = read16(section, 3);
	auto& program = _programs[programNumber];
	program.programNumber = programNumber;
	program.pcrPid = static_cast<std::uint16_t>((toInteger(section[8]) & 0x1fU) << 8U)
		| static_cast<std::uint16_t>(toInteger(section[9]));
	program.streams.clear();
	program.ecmPids.clear();

	const auto parseDescriptors = [&program](
		std::span<const std::byte> descriptors,
		bool& hasTeletext,
		bool& hasSubtitles,
		bool& hasAudioDescriptor,
		std::string& language,
		std::string& audioDescription,
		ElementaryStreamInformation *streamInformation = nullptr,
		std::vector<ElementaryStreamInformation> *descriptorStreams = nullptr)
	{
		auto descriptorOffset = std::size_t {};
		while (descriptorOffset + 2 <= descriptors.size())
		{
			const auto tag = toInteger(descriptors[descriptorOffset]);
			const auto length = static_cast<std::size_t>(toInteger(descriptors[descriptorOffset + 1]));
			if (descriptorOffset + length + 2 > descriptors.size())
			{
				break;
			}
			const auto body = descriptors.subspan(descriptorOffset + 2, length);
			if (tag == 0x09 && body.size() >= 4)
			{
				const auto systemId = read16(body, 0);
				const auto caPid = static_cast<std::uint16_t>((toInteger(body[2]) & 0x1fU) << 8U)
					| static_cast<std::uint16_t>(toInteger(body[3]));
				appendConditionalAccess(program.ecmPids, caPid, systemId);
			}
			else if (tag == 0x56)
			{
				hasTeletext = true;
				for (auto entryOffset = std::size_t {0};
					entryOffset + 5 <= body.size();
					entryOffset += 5)
				{
					const std::string entryLanguage {
						reinterpret_cast<const char *>(
							body.data() + entryOffset),
						reinterpret_cast<const char *>(
							body.data() + entryOffset + 3)
					};
					if (language.empty())
					{
						language = entryLanguage;
					}
					if (streamInformation != nullptr)
					{
						auto entry = *streamInformation;
						entry.kind = ElementaryStreamKind::Teletext;
						entry.language = entryLanguage;
						entry.teletextType =
							(toInteger(body[entryOffset + 3]) >> 3U) & 0x1fU;
						entry.teletextMagazine =
							toInteger(body[entryOffset + 3]) & 0x07U;
						entry.teletextPage =
							toInteger(body[entryOffset + 4]);
						if (descriptorStreams != nullptr)
						{
							descriptorStreams->push_back(std::move(entry));
						}
					}
				}
			}
			else if (tag == 0x59)
			{
				hasSubtitles = true;
				for (auto entryOffset = std::size_t {0};
					entryOffset + 8 <= body.size();
					entryOffset += 8)
				{
					const std::string entryLanguage {
						reinterpret_cast<const char *>(
							body.data() + entryOffset),
						reinterpret_cast<const char *>(
							body.data() + entryOffset + 3)
					};
					if (language.empty())
					{
						language = entryLanguage;
					}
					if (streamInformation != nullptr)
					{
						auto entry = *streamInformation;
						entry.kind = ElementaryStreamKind::Subtitle;
						entry.language = entryLanguage;
						entry.subtitleType = toInteger(body[entryOffset + 3]);
						entry.compositionPageId = read16(body, entryOffset + 4);
						entry.ancillaryPageId = read16(body, entryOffset + 6);
						if (descriptorStreams != nullptr)
						{
							descriptorStreams->push_back(std::move(entry));
						}
					}
				}
			}
			else if (tag == 0x0a && body.size() >= 3)
			{
				language.assign(
					reinterpret_cast<const char *>(body.data()),
					reinterpret_cast<const char *>(body.data() + 3));
			}
			else if (tag == 0x6a || tag == 0x7a || tag == 0x7b || tag == 0x7c)
			{
				hasAudioDescriptor = true;
				audioDescription = tag == 0x6a ? "AC-3 audio"
					: tag == 0x7a ? "E-AC-3 audio"
					: tag == 0x7b ? "DTS audio"
					: "AAC audio";
			}
			descriptorOffset += length + 2;
		}
	};

	const auto programInfoLength = static_cast<std::size_t>((toInteger(section[10]) & 0x0fU) << 8U)
		| static_cast<std::size_t>(toInteger(section[11]));
	if (12 + programInfoLength > section.size() - 4)
	{
		return;
	}
	bool ignoredTeletext = false;
	bool ignoredSubtitles = false;
	bool ignoredAudio = false;
	std::string ignoredLanguage;
	std::string ignoredAudioDescription;
	parseDescriptors(
		section.subspan(12, programInfoLength),
		ignoredTeletext,
		ignoredSubtitles,
		ignoredAudio,
		ignoredLanguage,
		ignoredAudioDescription,
		nullptr);

	auto offset = std::size_t {12 + programInfoLength};
	while (offset + 5 <= section.size() - 4)
	{
		const auto streamType = toInteger(section[offset]);
		const auto elementaryPid = static_cast<std::uint16_t>(
			(toInteger(section[offset + 1]) & 0x1fU) << 8U)
			| static_cast<std::uint16_t>(toInteger(section[offset + 2]));
		const auto descriptorLength = static_cast<std::size_t>(
			(toInteger(section[offset + 3]) & 0x0fU) << 8U)
			| static_cast<std::size_t>(toInteger(section[offset + 4]));
		if (offset + 5 + descriptorLength > section.size() - 4)
		{
			break;
		}

		auto hasTeletext = false;
		auto hasSubtitles = false;
		auto hasAudioDescriptor = false;
		std::string language;
		std::string audioDescription;
		std::vector<ElementaryStreamInformation> descriptorStreams;
		ElementaryStreamInformation streamInformation {
			.pid = static_cast<std::uint16_t>(elementaryPid),
			.streamType = streamType,
			.kind = ElementaryStreamKind::Unknown,
			.description = {},
			.language = {},
			.subtitleType = 0,
			.compositionPageId = 0,
			.ancillaryPageId = 0,
			.teletextType = 0,
			.teletextMagazine = 0,
			.teletextPage = 0
		};
		parseDescriptors(
			section.subspan(offset + 5, descriptorLength),
			hasTeletext,
			hasSubtitles,
			hasAudioDescriptor,
			language,
			audioDescription,
			&streamInformation,
			&descriptorStreams);
		auto kind = ElementaryStreamKind::Data;
		if (hasTeletext)
		{
			kind = ElementaryStreamKind::Teletext;
		}
		else if (hasSubtitles)
		{
			kind = ElementaryStreamKind::Subtitle;
		}
		else if (isVideoStream(streamType))
		{
			kind = ElementaryStreamKind::Video;
		}
		else if (isAudioStream(streamType) || hasAudioDescriptor)
		{
			kind = ElementaryStreamKind::Audio;
		}
		streamInformation.kind = kind;
		if (kind == ElementaryStreamKind::Teletext)
		{
			_teletextPids.insert(elementaryPid);
			const auto detectedPages =
				_teletextSubtitlePages.find(elementaryPid);
			if (detectedPages != _teletextSubtitlePages.end())
			{
				for (const auto page : detectedPages->second)
				{
					const auto magazine = page / 100;
					const auto encodedMagazine = static_cast<std::uint8_t>(
						magazine == 8 ? 0 : magazine);
					const auto encodedPage = static_cast<std::uint8_t>(
						((page / 10) % 10) << 4 | (page % 10));
					const auto alreadySignalled = std::ranges::any_of(
						descriptorStreams,
						[encodedMagazine, encodedPage](const auto& entry)
						{
							return (entry.teletextType == 0x02
									|| entry.teletextType == 0x05)
								&& entry.teletextMagazine == encodedMagazine
								&& entry.teletextPage == encodedPage;
						});
					if (alreadySignalled)
					{
						continue;
					}
					auto detected = streamInformation;
					detected.kind = ElementaryStreamKind::Teletext;
					detected.teletextType = 0x02;
					detected.teletextMagazine = encodedMagazine;
					detected.teletextPage = encodedPage;
					descriptorStreams.push_back(std::move(detected));
				}
			}
		}
		streamInformation.description = audioDescription.empty()
				? streamDescription(streamType, kind)
				: std::move(audioDescription);
		streamInformation.language = std::move(language);
		if (descriptorStreams.empty())
		{
			program.streams.push_back(std::move(streamInformation));
		}
		else
		{
			for (auto& descriptorStream : descriptorStreams)
			{
				descriptorStream.description = streamDescription(
					streamType,
					descriptorStream.kind);
				program.streams.push_back(std::move(descriptorStream));
			}
		}
		offset += descriptorLength + 5;
	}
}

void opentv::TsStreamInspector::parseCat(std::span<const std::byte> section)
{
	if (section.size() < 12)
	{
		return;
	}

	_emmPids.clear();
	auto offset = std::size_t {8};
	while (offset + 2 <= section.size() - 4)
	{
		const auto tag = toInteger(section[offset]);
		const auto length = static_cast<std::size_t>(toInteger(section[offset + 1]));
		if (offset + length + 2 > section.size() - 4)
		{
			break;
		}
		if (tag == 0x09 && length >= 4)
		{
			const auto body = section.subspan(offset + 2, length);
			const auto systemId = read16(body, 0);
			const auto caPid = static_cast<std::uint16_t>((toInteger(body[2]) & 0x1fU) << 8U)
				| static_cast<std::uint16_t>(toInteger(body[3]));
			appendConditionalAccess(_emmPids, caPid, systemId);
		}
		offset += length + 2;
	}
}

void opentv::TsStreamInspector::parseSdt(std::span<const std::byte> section)
{
	if (section.size() < 15)
	{
		return;
	}

	_transportStreamId = read16(section, 3);
	_originalNetworkId = read16(section, 8);
	auto offset = std::size_t {11};
	while (offset + 5 <= section.size() - 4)
	{
		const auto serviceId = read16(section, offset);
		const auto descriptorsLength = static_cast<std::size_t>(
			(toInteger(section[offset + 3]) & 0x0fU) << 8U)
			| static_cast<std::size_t>(toInteger(section[offset + 4]));
		if (offset + 5 + descriptorsLength > section.size() - 4)
		{
			break;
		}

		auto descriptorOffset = offset + 5;
		const auto descriptorsEnd = descriptorOffset + descriptorsLength;
		while (descriptorOffset + 2 <= descriptorsEnd)
		{
			const auto tag = toInteger(section[descriptorOffset]);
			const auto length = static_cast<std::size_t>(toInteger(section[descriptorOffset + 1]));
			if (descriptorOffset + length + 2 > descriptorsEnd)
			{
				break;
			}
			const auto body = section.subspan(descriptorOffset + 2, length);
			if (tag == 0x48 && body.size() >= 3)
			{
				const auto serviceType = toInteger(body[0]);
				const auto providerLength = static_cast<std::size_t>(toInteger(body[1]));
				if (providerLength + 3 <= body.size())
				{
					const auto serviceLengthOffset = providerLength + 2;
					const auto serviceLength = static_cast<std::size_t>(
						toInteger(body[serviceLengthOffset]));
					if (serviceLengthOffset + serviceLength + 1 <= body.size())
					{
						_serviceDescriptions[serviceId] = {
							.name = opentv::decodeDvbText(body.subspan(
								3 + providerLength,
								serviceLength)),
							.provider = opentv::decodeDvbText(
								body.subspan(2, providerLength)),
							.serviceType = serviceType
						};
					}
				}
			}
			descriptorOffset += length + 2;
		}
		offset += descriptorsLength + 5;
	}
}

void opentv::TsStreamInspector::parseEit(std::span<const std::byte> section)
{
	if (section.size() < 18 || (toInteger(section[5]) & 0x01U) == 0)
	{
		return;
	}

	const auto serviceId = read16(section, 3);
	const auto transportStreamId = read16(section, 8);
	const auto originalNetworkId = read16(section, 10);
	auto offset = std::size_t {14};
	while (offset + 12 <= section.size() - 4)
	{
		EpgEventInformation event {
			.tableId = static_cast<std::uint8_t>(toInteger(section[0])),
			.serviceId = serviceId,
			.transportStreamId = transportStreamId,
			.originalNetworkId = originalNetworkId,
			.eventId = read16(section, offset),
			.startTimeUtcSeconds = decodeDvbDateTime(
				section.subspan(offset + 2, 5)),
			.durationSeconds = decodeDvbDuration(
				section.subspan(offset + 7, 3)),
			.title = {},
			.subtitle = {},
			.description = {}
		};
		const auto descriptorsLength = static_cast<std::size_t>(
			(toInteger(section[offset + 10]) & 0x0fU) << 8U)
			| static_cast<std::size_t>(toInteger(section[offset + 11]));
		if (offset + 12 + descriptorsLength > section.size() - 4)
		{
			break;
		}

		std::map<unsigned int, std::string> extendedTexts;
		auto descriptorOffset = offset + 12;
		const auto descriptorsEnd = descriptorOffset + descriptorsLength;
		while (descriptorOffset + 2 <= descriptorsEnd)
		{
			const auto tag = toInteger(section[descriptorOffset]);
			const auto length = static_cast<std::size_t>(
				toInteger(section[descriptorOffset + 1]));
			if (descriptorOffset + 2 + length > descriptorsEnd)
			{
				break;
			}
			const auto body = section.subspan(descriptorOffset + 2, length);
			if (tag == 0x4d && body.size() >= 5 && event.title.empty())
			{
				const auto titleLength = static_cast<std::size_t>(
					toInteger(body[3]));
				if (4 + titleLength < body.size())
				{
					event.title = decodeDvbText(
						body.subspan(4, titleLength));
					const auto textLengthOffset = 4 + titleLength;
					const auto textLength = static_cast<std::size_t>(
						toInteger(body[textLengthOffset]));
					if (textLengthOffset + 1 + textLength <= body.size())
					{
						event.subtitle = decodeDvbText(body.subspan(
							textLengthOffset + 1,
							textLength));
					}
				}
			}
			else if (tag == 0x4e && body.size() >= 6)
			{
				const auto itemsLength = static_cast<std::size_t>(
					toInteger(body[4]));
				const auto textLengthOffset = 5 + itemsLength;
				if (textLengthOffset < body.size())
				{
					const auto textLength = static_cast<std::size_t>(
						toInteger(body[textLengthOffset]));
					if (textLengthOffset + 1 + textLength <= body.size())
					{
						extendedTexts[(toInteger(body[0]) >> 4U) & 0x0fU] =
							decodeDvbText(body.subspan(
								textLengthOffset + 1,
								textLength));
					}
				}
			}
			descriptorOffset += length + 2;
		}
		for (const auto& [descriptorNumber, text] : extendedTexts)
		{
			static_cast<void>(descriptorNumber);
			event.description += text;
		}
		if (event.description.empty())
		{
			event.description = event.subtitle;
		}

		if (event.startTimeUtcSeconds >= 0 && event.durationSeconds > 0)
		{
			const auto key =
				(static_cast<std::uint64_t>(originalNetworkId) << 48U)
				| (static_cast<std::uint64_t>(transportStreamId) << 32U)
				| (static_cast<std::uint64_t>(serviceId) << 16U)
				| event.eventId;
			const auto existing = _epgEvents.find(key);
			if (existing == _epgEvents.end() || existing->second != event)
			{
				_epgEvents[key] = event;
				_pendingEpgEvents.push_back(std::move(event));
			}
		}
		offset += descriptorsLength + 12;
	}
}

opentv::TsInspectionResult opentv::TsInspector::inspect(std::span<const std::byte> data) const
{
	TsStreamInspector inspector;
	inspector.append(data);
	auto result = inspector.result();
	result.epgEvents = inspector.takeEpgEvents();
	return result;
}

const opentv::ProgramInformation *opentv::selectPlayableProgram(
	const TsInspectionResult& result)
{
	std::unordered_map<std::uint16_t, std::uint64_t> packetCounts;
	for (const auto& pid : result.pids)
	{
		packetCounts[pid.pid] = pid.packetCount;
	}
	const ProgramInformation *selected = nullptr;
	auto selectedHasVideo = false;
	std::uint64_t selectedPackets = 0;
	for (const auto& program : result.programs)
	{
		if (program.pcrPid == 0x1fff)
		{
			continue;
		}
		auto hasVideo = false;
		auto hasMedia = false;
		std::uint64_t packets = 0;
		for (const auto& stream : program.streams)
		{
			if (stream.kind != ElementaryStreamKind::Video
				&& stream.kind != ElementaryStreamKind::Audio)
			{
				continue;
			}
			const auto found = packetCounts.find(stream.pid);
			if (found == packetCounts.end() || found->second == 0)
			{
				continue;
			}
			hasMedia = true;
			hasVideo = hasVideo || stream.kind == ElementaryStreamKind::Video;
			packets += found->second;
		}
		if (!hasMedia)
		{
			continue;
		}
		if (selected == nullptr
			|| (hasVideo && !selectedHasVideo)
			|| (hasVideo == selectedHasVideo && packets > selectedPackets))
		{
			selected = &program;
			selectedHasVideo = hasVideo;
			selectedPackets = packets;
		}
	}
	return selected;
}
