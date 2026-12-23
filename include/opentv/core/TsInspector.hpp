#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace opentv
{
	struct PidStatistics
	{
		std::uint16_t pid {};
		std::uint64_t packetCount {};
		std::uint64_t payloadBytes {};
		std::uint64_t continuityErrors {};
	};

	enum class ElementaryStreamKind
	{
		Unknown,
		Video,
		Audio,
		Teletext,
		Subtitle,
		Data
	};

	struct ElementaryStreamInformation
	{
		std::uint16_t pid {};
		std::uint8_t streamType {};
		ElementaryStreamKind kind {ElementaryStreamKind::Unknown};
		std::string description;
		std::string language;
		std::uint8_t subtitleType {};
		std::uint16_t compositionPageId {};
		std::uint16_t ancillaryPageId {};
		std::uint8_t teletextType {};
		std::uint8_t teletextMagazine {};
		std::uint8_t teletextPage {};

		bool operator==(const ElementaryStreamInformation&) const = default;
	};

	struct ConditionalAccessInformation
	{
		std::uint16_t pid {};
		std::uint16_t systemId {};

		bool operator==(const ConditionalAccessInformation&) const = default;
	};

	struct ProgramInformation
	{
		std::uint16_t programNumber {};
		std::uint16_t pmtPid {};
		std::uint16_t pcrPid {0x1fff};
		std::uint16_t transportStreamId {};
		std::uint16_t originalNetworkId {};
		std::uint8_t serviceType {};
		std::string serviceName;
		std::string providerName;
		std::vector<ElementaryStreamInformation> streams;
		std::vector<ConditionalAccessInformation> ecmPids;

		bool operator==(const ProgramInformation&) const = default;
	};

	struct EpgEventInformation
	{
		std::uint8_t tableId {};
		std::uint16_t serviceId {};
		std::uint16_t transportStreamId {};
		std::uint16_t originalNetworkId {};
		std::uint16_t eventId {};
		std::int64_t startTimeUtcSeconds {};
		std::uint32_t durationSeconds {};
		std::string title;
		std::string subtitle;
		std::string description;

		bool operator==(const EpgEventInformation& other) const
		{
			return serviceId == other.serviceId
				&& transportStreamId == other.transportStreamId
				&& originalNetworkId == other.originalNetworkId
				&& eventId == other.eventId
				&& startTimeUtcSeconds == other.startTimeUtcSeconds
				&& durationSeconds == other.durationSeconds
				&& title == other.title
				&& subtitle == other.subtitle
				&& description == other.description;
		}
	};

	struct TsInspectionResult
	{
		std::uint64_t packetCount {};
		std::uint64_t invalidPacketCount {};
		double durationSeconds {};
		std::vector<PidStatistics> pids;
		std::vector<ProgramInformation> programs;
		std::vector<ConditionalAccessInformation> emmPids;
		std::vector<EpgEventInformation> epgEvents;
	};

	class TsStreamInspector
	{
	public:
		void append(std::span<const std::byte> data);
		void reset();
		[[nodiscard]] TsInspectionResult result() const;
		[[nodiscard]] std::vector<EpgEventInformation> takeEpgEvents();

	private:
		struct ContinuityState
		{
			bool hasValue {};
			std::uint8_t value {};
		};

		struct SectionAssembler
		{
			std::vector<std::byte> data;
			std::size_t expectedSize {};
		};

		struct PesAssembler
		{
			std::vector<std::byte> data;
			std::size_t expectedSize {};
		};

		struct ServiceDescription
		{
			std::string name;
			std::string provider;
			std::uint8_t serviceType {};
		};

		void inspectPacket(std::span<const std::byte> packet);
		void processPayload(
			std::uint16_t pid,
			bool payloadUnitStart,
			std::span<const std::byte> payload);
		void appendSectionData(std::uint16_t pid, std::span<const std::byte> data);
		void appendTeletextPes(
			std::uint16_t pid,
			bool payloadUnitStart,
			std::span<const std::byte> payload);
		void processTeletextPes(
			std::uint16_t pid,
			std::span<const std::byte> packet);
		void processSection(std::uint16_t pid, std::span<const std::byte> section);
		void parsePat(std::span<const std::byte> section);
		void parsePmt(std::span<const std::byte> section);
		void parseCat(std::span<const std::byte> section);
		void parseSdt(std::span<const std::byte> section);
		void parseEit(std::span<const std::byte> section);

		TsInspectionResult _result;
		std::vector<std::byte> _pendingData;
		std::unordered_map<std::uint16_t, std::size_t> _pidIndexes;
		std::unordered_map<std::uint16_t, ContinuityState> _continuityStates;
		std::unordered_map<std::uint16_t, SectionAssembler> _sectionAssemblers;
		std::unordered_map<std::uint16_t, PesAssembler> _teletextPesAssemblers;
		std::unordered_map<std::uint16_t, std::vector<int>>
			_teletextSubtitlePages;
		std::unordered_map<std::uint16_t, std::array<int, 9>>
			_teletextSubtitleCandidates;
		std::unordered_set<std::uint16_t> _teletextPids;
		std::unordered_map<std::uint16_t, std::uint16_t> _pmtPrograms;
		std::unordered_map<std::uint16_t, ProgramInformation> _programs;
		std::unordered_map<std::uint16_t, ServiceDescription> _serviceDescriptions;
		std::vector<ConditionalAccessInformation> _emmPids;
		std::unordered_map<std::uint64_t, EpgEventInformation> _epgEvents;
		std::vector<EpgEventInformation> _pendingEpgEvents;
		std::uint16_t _transportStreamId {};
		std::uint16_t _originalNetworkId {};
	};

	// Chooses the programme to play from a transport stream: one with a PCR
	// and video or audio whose elementary streams actually carry packets,
	// preferring video and then the most packets. Recordings of a single
	// service often keep the full PAT and other services' PMTs, whose streams
	// are absent. Returns nullptr when no programme qualifies.
	[[nodiscard]] const ProgramInformation *selectPlayableProgram(
		const TsInspectionResult& result);

	class TsInspector
	{
	public:
		[[nodiscard]] TsInspectionResult inspect(std::span<const std::byte> data) const;
	};
}
