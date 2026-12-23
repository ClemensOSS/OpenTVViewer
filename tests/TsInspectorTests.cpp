#include "opentv/core/TsInspector.hpp"
#include "opentv/core/DvbText.hpp"
#include "opentv/core/TeletextPage.hpp"

#include <array>
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace
{
	std::array<std::byte, 188> makePacket(std::uint16_t pid, std::uint8_t continuityCounter)
	{
		std::array<std::byte, 188> packet {};
		packet.fill(std::byte {0xff});
		packet[0] = std::byte {0x47};
		packet[1] = static_cast<std::byte>((pid >> 8U) & 0x1fU);
		packet[2] = static_cast<std::byte>(pid & 0xffU);
		packet[3] = static_cast<std::byte>(0x10U | continuityCounter);
		return packet;
	}

	std::array<std::byte, 188> makeSectionPacket(
		std::uint16_t pid,
		std::span<const std::uint8_t> section,
		std::uint8_t continuityCounter = 0)
	{
		auto packet = makePacket(pid, continuityCounter);
		packet[1] = static_cast<std::byte>(0x40U | ((pid >> 8U) & 0x1fU));
		packet[4] = std::byte {0x00};
		for (std::size_t index = 0; index < section.size(); ++index)
		{
			packet[index + 5] = static_cast<std::byte>(section[index]);
		}
		return packet;
	}

	std::vector<std::array<std::byte, 188>> makeSplitSectionPackets(
		std::uint16_t pid,
		std::span<const std::uint8_t> section,
		std::size_t firstSectionBytes)
	{
		assert(firstSectionBytes < section.size());
		auto firstPacket = makePacket(pid, 0);
		firstPacket[1] = static_cast<std::byte>(0x40U | ((pid >> 8U) & 0x1fU));
		firstPacket[3] = std::byte {0x30};
		const auto adaptationLength = 182 - firstSectionBytes;
		firstPacket[4] = static_cast<std::byte>(adaptationLength);
		for (std::size_t index = 0; index < adaptationLength; ++index)
		{
			firstPacket[index + 5] = std::byte {0x00};
		}
		const auto payloadOffset = adaptationLength + 5;
		firstPacket[payloadOffset] = std::byte {0x00};
		for (std::size_t index = 0; index < firstSectionBytes; ++index)
		{
			firstPacket[payloadOffset + index + 1] = static_cast<std::byte>(section[index]);
		}

		auto secondPacket = makePacket(pid, 1);
		for (std::size_t index = firstSectionBytes; index < section.size(); ++index)
		{
			secondPacket[index - firstSectionBytes + 4] = static_cast<std::byte>(section[index]);
		}
		return {firstPacket, secondPacket};
	}

	std::uint8_t reverseBits(std::uint8_t value)
	{
		value = static_cast<std::uint8_t>((value >> 4) | (value << 4));
		value = static_cast<std::uint8_t>(
			((value & 0xccU) >> 2) | ((value & 0x33U) << 2));
		return static_cast<std::uint8_t>(
			((value & 0xaaU) >> 1) | ((value & 0x55U) << 1));
	}
}

int main()
{
	static constexpr std::array<std::uint8_t, 16> HammingCodewords {
		0x15, 0x02, 0x49, 0x5e,
		0x64, 0x73, 0x38, 0x2f,
		0xd0, 0xc7, 0x8c, 0x9b,
		0xa1, 0xb6, 0xfd, 0xea
	};
	std::array<std::byte, 47> teletextSubtitlePayload {};
	teletextSubtitlePayload[0] = std::byte {0x10};
	teletextSubtitlePayload[1] = std::byte {0x02};
	teletextSubtitlePayload[2] = std::byte {0x2c};
	teletextSubtitlePayload[4] = std::byte {0xe4};
	const auto setHeaderNibble = [&](std::size_t index, std::uint8_t nibble)
	{
		teletextSubtitlePayload[5 + index] = static_cast<std::byte>(
			reverseBits(HammingCodewords[nibble]));
	};
	setHeaderNibble(0, 0);
	setHeaderNibble(1, 0);
	setHeaderNibble(2, 8);
	setHeaderNibble(3, 8);
	setHeaderNibble(4, 0);
	setHeaderNibble(5, 0);
	setHeaderNibble(6, 0);
	setHeaderNibble(7, 8);
	setHeaderNibble(8, 1);
	setHeaderNibble(9, 0);
	assert(opentv::detectTeletextSubtitlePage(teletextSubtitlePayload) == 888);

	const std::array<std::byte, 15> emphasizedName {
		std::byte {0x86},
		std::byte {'S'},
		std::byte {'k'},
		std::byte {'y'},
		std::byte {' '},
		std::byte {0x86},
		std::byte {'A'},
		std::byte {'t'},
		std::byte {'l'},
		std::byte {'a'},
		std::byte {'n'},
		std::byte {'t'},
		std::byte {'i'},
		std::byte {'c'},
		std::byte {0x87}
	};
	assert(opentv::decodeDvbText(emphasizedName) == "Sky Atlantic");
	const std::array<std::byte, 9> iso6937Name {
		std::byte {'m'},
		std::byte {0xc8},
		std::byte {'u'},
		std::byte {'n'},
		std::byte {'c'},
		std::byte {'h'},
		std::byte {'e'},
		std::byte {'n'},
		std::byte {'.'}
	};
	assert(opentv::decodeDvbText(iso6937Name) == "münchen.");
	const std::array<std::byte, 10> latinName {
		std::byte {0x05},
		std::byte {'M'},
		std::byte {'+'},
		std::byte {' '},
		std::byte {'A'},
		std::byte {'C'},
		std::byte {'C'},
		std::byte {'I'},
		std::byte {0xd3},
		std::byte {'N'}
	};
	assert(opentv::decodeDvbText(latinName) == "M+ ACCIÓN");
	const std::array<std::byte, 9> unlabelledLatinName {
		std::byte {'M'},
		std::byte {'+'},
		std::byte {' '},
		std::byte {'A'},
		std::byte {'C'},
		std::byte {'C'},
		std::byte {'I'},
		std::byte {0xd3},
		std::byte {'N'}
	};
	assert(opentv::decodeDvbText(unlabelledLatinName) == "M+ ACCIÓN");
	const std::array<std::byte, 10> invalidIso6937Name {
		std::byte {'M'},
		std::byte {'+'},
		std::byte {' '},
		std::byte {'C'},
		std::byte {'L'},
		std::byte {0xc1},
		std::byte {'S'},
		std::byte {'I'},
		std::byte {'C'},
		std::byte {'O'}
	};
	assert(opentv::decodeDvbText(invalidIso6937Name) == "M+ CLÁSICO");
	const std::array<std::byte, 12> unlabelledSpanishName {
		std::byte {'C'},
		std::byte {'i'},
		std::byte {'n'},
		std::byte {'e'},
		std::byte {' '},
		std::byte {'E'},
		std::byte {'s'},
		std::byte {'p'},
		std::byte {'a'},
		std::byte {0xf1},
		std::byte {'o'},
		std::byte {'l'}
	};
	assert(opentv::decodeDvbText(unlabelledSpanishName) == "Cine Español");
	const std::array<std::byte, 11> unlabelledGermanName {
		std::byte {'m'},
		std::byte {0xfc},
		std::byte {'n'},
		std::byte {'c'},
		std::byte {'h'},
		std::byte {'e'},
		std::byte {'n'},
		std::byte {'.'},
		std::byte {'t'},
		std::byte {'v'},
		std::byte {' '}
	};
	assert(opentv::decodeDvbText(unlabelledGermanName) == "münchen.tv ");
	const std::array<std::byte, 2> unlabelledOrdinalName {
		std::byte {'1'},
		std::byte {0xaa}
	};
	assert(opentv::decodeDvbText(unlabelledOrdinalName) == "1ª");
	const std::array<std::byte, 6> unlabelledUppercaseName {
		std::byte {'E'},
		std::byte {'S'},
		std::byte {'P'},
		std::byte {'A'},
		std::byte {0xd1},
		std::byte {'A'}
	};
	assert(opentv::decodeDvbText(unlabelledUppercaseName) == "ESPAÑA");
	const std::array<std::byte, 9> unlabelledGaelicName {
		std::byte {'R'},
		std::byte {'n'},
		std::byte {'G'},
		std::byte {0xe0},
		std::byte {'i'},
		std::byte {'d'},
		std::byte {' '},
		std::byte {'H'},
		std::byte {'D'}
	};
	assert(opentv::decodeDvbText(unlabelledGaelicName) == "RnGàid HD");
	const std::array<std::byte, 12> utf8Name {
		std::byte {0x15},
		std::byte {'m'},
		std::byte {0xc3},
		std::byte {0xbc},
		std::byte {'n'},
		std::byte {'c'},
		std::byte {'h'},
		std::byte {'e'},
		std::byte {'n'},
		std::byte {'.'},
		std::byte {'t'},
		std::byte {'v'}
	};
	assert(opentv::decodeDvbText(utf8Name) == "münchen.tv");

	std::vector<std::byte> stream;
	const auto firstPacket = makePacket(100, 0);
	const auto secondPacket = makePacket(100, 2);
	stream.insert(stream.end(), firstPacket.begin(), firstPacket.end());
	stream.insert(stream.end(), secondPacket.begin(), secondPacket.end());

	const opentv::TsInspector inspector;
	const auto result = inspector.inspect(stream);

	assert(result.packetCount == 2);
	assert(result.invalidPacketCount == 0);
	assert(result.pids.size() == 1);
	assert(result.pids.front().pid == 100);
	assert(result.pids.front().packetCount == 2);
	assert(result.pids.front().payloadBytes == 368);
	assert(result.pids.front().continuityErrors == 1);

	opentv::TsStreamInspector streamInspector;
	streamInspector.append(std::span {stream}.first(100));
	assert(streamInspector.result().packetCount == 0);
	streamInspector.append(std::span {stream}.subspan(100, 150));
	assert(streamInspector.result().packetCount == 1);
	streamInspector.append(std::span {stream}.subspan(250));
	const auto streamedResult = streamInspector.result();
	assert(streamedResult.packetCount == 2);
	assert(streamedResult.pids.front().continuityErrors == 1);

	std::vector<std::byte> unalignedStream;
	unalignedStream.reserve(2 + firstPacket.size());
	unalignedStream.push_back(std::byte {0x00});
	unalignedStream.push_back(std::byte {0x01});
	unalignedStream.insert(unalignedStream.end(), firstPacket.begin(), firstPacket.end());
	opentv::TsStreamInspector resynchronizingInspector;
	resynchronizingInspector.append(unalignedStream);
	const auto resynchronizedResult = resynchronizingInspector.result();
	assert(resynchronizedResult.packetCount == 1);
	assert(resynchronizedResult.invalidPacketCount == 1);

	const auto firstNullPacket = makePacket(0x1fff, 0);
	const auto secondNullPacket = makePacket(0x1fff, 0);
	std::vector<std::byte> nullPackets;
	nullPackets.insert(nullPackets.end(), firstNullPacket.begin(), firstNullPacket.end());
	nullPackets.insert(nullPackets.end(), secondNullPacket.begin(), secondNullPacket.end());
	const auto nullResult = inspector.inspect(nullPackets);
	assert(nullResult.pids.front().continuityErrors == 0);

	const std::vector<std::uint8_t> pat {
		0x00, 0xb0, 0x0d, 0x00, 0x01, 0xc1, 0x00, 0x00,
		0x00, 0x01, 0xe1, 0x00,
		0x00, 0x00, 0x00, 0x00
	};
	const std::vector<std::uint8_t> pmt {
		0x02, 0xb0, 0x43, 0x00, 0x01, 0xc1, 0x00, 0x00,
		0xe1, 0x01, 0xf0, 0x06,
		0x09, 0x04, 0x0b, 0x00, 0xe1, 0xec,
		0x1b, 0xe1, 0x01, 0xf0, 0x00,
		0x04, 0xe1, 0x02, 0xf0, 0x06,
		0x0a, 0x04, 'e', 'n', 'g', 0x00,
		0x06, 0xe1, 0x03, 0xf0, 0x0c,
		0x56, 0x0a,
		'e', 'n', 'g', 0x09, 0x00,
		'd', 'u', 't', 0x10, 0x88,
		0x06, 0xe1, 0x04, 0xf0, 0x0a,
		0x59, 0x08, 'e', 'n', 'g', 0x10, 0x00, 0x01, 0x00, 0x01,
		0x00, 0x00, 0x00, 0x00
	};
	const std::vector<std::uint8_t> cat {
		0x01, 0xb0, 0x0f, 0x00, 0x01, 0xc1, 0x00, 0x00,
		0x09, 0x04, 0x0b, 0x00, 0xe1, 0xed,
		0x00, 0x00, 0x00, 0x00
	};
	const std::vector<std::uint8_t> sdt {
		0x42, 0xf0, 0x21, 0x00, 0x01, 0xc1, 0x00, 0x00,
		0x00, 0x01, 0xff,
		0x00, 0x01, 0xff, 0x80, 0x10,
		0x48, 0x0e, 0x01, 0x04, 'T', 'e', 's', 't',
		0x07, 'D', 'e', 'm', 'o', ' ', 'T', 'V',
		0x00, 0x00, 0x00, 0x00
	};
	const std::vector<std::uint8_t> eit {
		0x4e, 0xf0, 0x4d, 0x00, 0x6c, 0xc1, 0x00, 0x00,
		0x00, 0x01, 0x00, 0x01, 0x00, 0x4e,
		0x12, 0x34, 0xef, 0x4c, 0x19, 0x30, 0x00, 0x00,
		0x45, 0x00, 0x80, 0x32,
		0x4d, 0x17, 'e', 'n', 'g', 0x09,
		'T', 'e', 's', 't', ' ', 'N', 'e', 'w', 's',
		0x09, 'H', 'e', 'a', 'd', 'l', 'i', 'n', 'e', 's',
		0x4e, 0x17, 0x00, 'e', 'n', 'g', 0x00, 0x11,
		'F', 'u', 'l', 'l', ' ', 'd', 'e', 's', 'c', 'r', 'i', 'p', 't', 'i', 'o', 'n', '.',
		0x00, 0x00, 0x00, 0x00
	};
	std::vector<std::byte> serviceStream;
	const auto appendPacket = [&serviceStream](const auto& packet)
	{
		serviceStream.insert(serviceStream.end(), packet.begin(), packet.end());
	};
	appendPacket(makeSectionPacket(0, pat));
	for (const auto& packet : makeSplitSectionPackets(0x100, pmt, 20))
	{
		appendPacket(packet);
	}
	appendPacket(makeSectionPacket(1, cat));
	appendPacket(makeSectionPacket(0x11, sdt));
	appendPacket(makeSectionPacket(0x12, eit));
	const auto serviceResult = inspector.inspect(serviceStream);
	for (std::size_t split = 0; split <= serviceStream.size(); ++split)
	{
		opentv::TsStreamInspector fragmentedInspector;
		fragmentedInspector.append({});
		fragmentedInspector.append(std::span {serviceStream}.first(split));
		fragmentedInspector.append({});
		fragmentedInspector.append(std::span {serviceStream}.subspan(split));
		const auto fragmented = fragmentedInspector.result();
		assert(fragmented.packetCount == serviceResult.packetCount);
		assert(fragmented.invalidPacketCount == 0);
		assert(fragmented.pids.size() == serviceResult.pids.size());
		for (std::size_t index = 0; index < fragmented.pids.size(); ++index)
		{
			assert(fragmented.pids[index].pid == serviceResult.pids[index].pid);
			assert(fragmented.pids[index].payloadBytes == serviceResult.pids[index].payloadBytes);
			assert(fragmented.pids[index].continuityErrors == serviceResult.pids[index].continuityErrors);
		}
		assert(fragmented.programs.size() == 1);
		assert(fragmented.programs.front().serviceName == "Demo TV");
		assert(fragmented.programs.front().streams.size() == 5);
		assert(fragmentedInspector.takeEpgEvents() == serviceResult.epgEvents);
	}
	assert(serviceResult.programs.size() == 1);
	const auto& program = serviceResult.programs.front();
	assert(program.programNumber == 1);
	assert(program.pmtPid == 0x100);
	assert(program.pcrPid == 0x101);
	assert(program.transportStreamId == 1);
	assert(program.originalNetworkId == 1);
	assert(program.serviceType == 1);
	assert(program.serviceName == "Demo TV");
	assert(program.providerName == "Test");
	{
		opentv::TsStreamInspector metadataInspector;
		metadataInspector.append(serviceStream);
		const auto assertCurrentService = [&]()
		{
			const auto snapshot = metadataInspector.result();
			assert(snapshot.programs.size() == 1);
			const auto& current = snapshot.programs.front();
			assert(current.programNumber == 1);
			assert(current.transportStreamId == 1);
			assert(current.originalNetworkId == 1);
			assert(current.serviceName == "Demo TV");
			assert(current.providerName == "Test");
			assert(current.pmtPid == 0x100);
			assert(current.pcrPid == 0x101);
			assert(current.streams.size() == 5);
			assert(snapshot.emmPids.size() == 1);
			assert(snapshot.emmPids.front().pid == 0x1ed);
		};
		auto otherSdt = sdt;
		otherSdt[0] = 0x46;
		otherSdt[4] = 2;
		otherSdt[9] = 2;
		otherSdt[25] = 'X';
		metadataInspector.append(makeSectionPacket(0x11, otherSdt, 1));
		assertCurrentService();

		for (const auto tableId : {0x00, 0x01, 0x02, 0x42})
		{
			auto future = tableId == 0x00 ? pat : tableId == 0x01 ? cat
				: tableId == 0x02 ? pmt : sdt;
			const auto pid = tableId == 0x00 ? 0 : tableId == 0x01 ? 1
				: tableId == 0x02 ? 0x100 : 0x11;
			future[5] &= 0xfe;
			if (tableId == 0x00)
			{
				future[9] = 2;
			}
			else if (tableId == 0x01)
			{
				future[13] = 0xee;
			}
			else if (tableId == 0x02)
			{
				future[9] = 0x10;
			}
			else
			{
				future[25] = 'X';
			}
			metadataInspector.append(makeSectionPacket(pid, future, 2));
			assertCurrentService();
		}

		auto unrelatedPmt = pmt;
		unrelatedPmt[4] = 2;
		metadataInspector.append(makeSectionPacket(0x100, unrelatedPmt, 3));
		assertCurrentService();

		opentv::TsStreamInspector otherTransportInspector;
		otherTransportInspector.append(makeSectionPacket(0x11, otherSdt));
		otherTransportInspector.append(makeSectionPacket(0, pat));
		const auto current = otherTransportInspector.result().programs.front();
		assert(current.transportStreamId == 1);
		assert(current.originalNetworkId == 0);
		assert(current.serviceName.empty());
	}
	assert(program.streams.size() == 5);
	assert(program.ecmPids.size() == 1);
	assert(program.ecmPids.front().pid == 0x1ec);
	assert(program.ecmPids.front().systemId == 0x0b00);
	assert(serviceResult.emmPids.size() == 1);
	assert(serviceResult.emmPids.front().pid == 0x1ed);
	assert(serviceResult.epgEvents.size() == 1);
	const auto& event = serviceResult.epgEvents.front();
	assert(event.tableId == 0x4e);
	assert(event.serviceId == 0x006c);
	assert(event.transportStreamId == 1);
	assert(event.originalNetworkId == 1);
	assert(event.eventId == 0x1234);
	assert(event.startTimeUtcSeconds == 1786217400);
	assert(event.durationSeconds == 45 * 60);
	assert(event.title == "Test News");
	assert(event.subtitle == "Headlines");
	assert(event.description == "Full description.");
	const auto teletext = std::ranges::find_if(
		program.streams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Teletext
				&& stream.teletextType == 0x02;
		});
	const auto generalTeletext = std::ranges::find_if(
		program.streams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Teletext
				&& stream.teletextType == 0x01;
		});
	const auto subtitles = std::ranges::find(
		program.streams,
		opentv::ElementaryStreamKind::Subtitle,
		&opentv::ElementaryStreamInformation::kind);
	assert(teletext != program.streams.end());
	assert(generalTeletext != program.streams.end());
	assert(generalTeletext->language == "eng");
	assert(generalTeletext->teletextMagazine == 1);
	assert(generalTeletext->teletextPage == 0x00);
	assert(teletext->language == "dut");
	assert(subtitles != program.streams.end());
	assert(subtitles->language == "eng");
	assert(subtitles->subtitleType == 0x10);
	assert(subtitles->compositionPageId == 1);
	assert(subtitles->ancillaryPageId == 1);
	assert(teletext->teletextType == 2);
	assert(teletext->teletextMagazine == 0);
	assert(teletext->teletextPage == 0x88);

	auto multipleDvbPmt = pmt;
	const auto dvbDescriptor = std::ranges::search(
		multipleDvbPmt,
		std::array<std::uint8_t, 10> {
			0x59, 0x08, 'e', 'n', 'g', 0x10, 0x00, 0x01, 0x00, 0x01
		});
	assert(!dvbDescriptor.empty());
	const auto descriptorOffset = static_cast<std::size_t>(
		std::distance(multipleDvbPmt.begin(), dvbDescriptor.begin()));
	multipleDvbPmt[2] += 8;
	multipleDvbPmt[descriptorOffset - 1] += 8;
	multipleDvbPmt[descriptorOffset + 1] += 8;
	multipleDvbPmt.insert(
		multipleDvbPmt.begin()
			+ static_cast<std::ptrdiff_t>(descriptorOffset + 10),
		{'d', 'u', 't', 0x20, 0x00, 0x02, 0x00, 0x02});
	std::vector<std::byte> multipleDvbStream;
	const auto appendMultipleDvbPacket = [&multipleDvbStream](const auto& packet)
	{
		multipleDvbStream.insert(
			multipleDvbStream.end(),
			packet.begin(),
			packet.end());
	};
	appendMultipleDvbPacket(makeSectionPacket(0, pat));
	appendMultipleDvbPacket(makeSectionPacket(0x100, multipleDvbPmt));
	const auto multipleDvbResult = inspector.inspect(multipleDvbStream);
	assert(multipleDvbResult.programs.size() == 1);
	const auto& multipleDvbStreams =
		multipleDvbResult.programs.front().streams;
	assert(std::ranges::count(
		multipleDvbStreams,
		opentv::ElementaryStreamKind::Subtitle,
		&opentv::ElementaryStreamInformation::kind) == 2);
	const auto dutchDvb = std::ranges::find_if(
		multipleDvbStreams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Subtitle
				&& stream.language == "dut";
		});
	assert(dutchDvb != multipleDvbStreams.end());
	assert(dutchDvb->subtitleType == 0x20);
	assert(dutchDvb->compositionPageId == 2);
	assert(dutchDvb->ancillaryPageId == 2);

	auto generalTeletextPmt = pmt;
	const auto subtitleTeletextEntry = std::ranges::search(
		generalTeletextPmt,
		std::array<std::uint8_t, 5> {'d', 'u', 't', 0x10, 0x88});
	assert(!subtitleTeletextEntry.empty());
	subtitleTeletextEntry[3] = 0x09;
	subtitleTeletextEntry[4] = 0x00;
	std::vector<std::byte> autoDetectedTeletextStream;
	const auto appendAutoDetectedPacket = [&autoDetectedTeletextStream](
		const auto& packet)
	{
		autoDetectedTeletextStream.insert(
			autoDetectedTeletextStream.end(),
			packet.begin(),
			packet.end());
	};
	appendAutoDetectedPacket(makeSectionPacket(0, pat));
	appendAutoDetectedPacket(makeSectionPacket(0x100, generalTeletextPmt));
	auto teletextPesPacket = makePacket(0x103, 0);
	teletextPesPacket[1] = std::byte {0x41};
	const std::array<std::uint8_t, 9> pesHeader {
		0x00, 0x00, 0x01, 0xbd, 0x00, 0x32, 0x80, 0x00, 0x00
	};
	for (std::size_t index = 0; index < pesHeader.size(); ++index)
	{
		teletextPesPacket[4 + index] = static_cast<std::byte>(pesHeader[index]);
	}
	std::ranges::copy(
		teletextSubtitlePayload,
		teletextPesPacket.begin() + 4
			+ static_cast<std::ptrdiff_t>(pesHeader.size()));
	appendAutoDetectedPacket(teletextPesPacket);
	const auto appendTextRow = [
		&appendAutoDetectedPacket,
		&teletextPesPacket,
		&pesHeader](int magazine, std::uint8_t continuityCounter)
	{
		auto rowPacket = teletextPesPacket;
		rowPacket[3] = static_cast<std::byte>(0x10 | continuityCounter);
		const auto lineOffset = std::size_t {4 + pesHeader.size() + 5};
		const auto address = (22 << 3) | (magazine == 8 ? 0 : magazine);
		rowPacket[lineOffset] = static_cast<std::byte>(
			reverseBits(HammingCodewords[address & 0x0f]));
		rowPacket[lineOffset + 1] = static_cast<std::byte>(
			reverseBits(HammingCodewords[(address >> 4) & 0x0f]));
		for (auto index = std::size_t {2}; index < 42; ++index)
		{
			rowPacket[lineOffset + index] = static_cast<std::byte>(
				reverseBits(static_cast<std::uint8_t>(' ' | 0x80)));
		}
		rowPacket[lineOffset + 2] = static_cast<std::byte>(
			reverseBits(static_cast<std::uint8_t>('A' | 0x80)));
		appendAutoDetectedPacket(rowPacket);
	};
	appendTextRow(8, 1);
	const auto appendPageHeader = [&](
		int magazine,
		int page,
		std::uint8_t headerContinuityCounter)
	{
		auto pagePacket = teletextPesPacket;
		pagePacket[3] = static_cast<std::byte>(
			0x10 | headerContinuityCounter);
		const auto payloadOffset = std::size_t {4 + pesHeader.size() + 5};
		pagePacket[payloadOffset] = static_cast<std::byte>(
			reverseBits(HammingCodewords[magazine == 8 ? 0 : magazine]));
		pagePacket[payloadOffset + 2] = static_cast<std::byte>(
			reverseBits(HammingCodewords[page % 10]));
		pagePacket[payloadOffset + 3] = static_cast<std::byte>(
			reverseBits(HammingCodewords[(page / 10) % 10]));
		appendAutoDetectedPacket(pagePacket);
	};
	const auto appendDetectedPage = [&](
		int magazine,
		int page,
		std::uint8_t headerContinuityCounter,
		std::uint8_t rowContinuityCounter)
	{
		appendPageHeader(magazine, page, headerContinuityCounter);
		appendTextRow(magazine, rowContinuityCounter);
	};
	appendDetectedPage(1, 50, 2, 3);
	appendPageHeader(7, 75, 4);
	appendDetectedPage(7, 99, 5, 6);
	const auto autoDetectedResult = inspector.inspect(autoDetectedTeletextStream);
	assert(autoDetectedResult.programs.size() == 1);
	const auto autoDetectedTeletext = std::ranges::find_if(
		autoDetectedResult.programs.front().streams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Teletext
				&& stream.teletextType == 0x02;
		});
	assert(autoDetectedTeletext
		!= autoDetectedResult.programs.front().streams.end());
	assert(autoDetectedTeletext->teletextType == 0x02);
	assert(autoDetectedTeletext->teletextMagazine == 0);
	assert(autoDetectedTeletext->teletextPage == 0x88);
	const auto detectedSubtitleCount = std::ranges::count_if(
		autoDetectedResult.programs.front().streams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Teletext
				&& stream.teletextType == 0x02;
		});
	assert(detectedSubtitleCount == 3);
	const auto detected150 = std::ranges::find_if(
		autoDetectedResult.programs.front().streams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Teletext
				&& stream.teletextType == 0x02
				&& stream.teletextMagazine == 1
				&& stream.teletextPage == 0x50;
		});
	const auto detected799 = std::ranges::find_if(
		autoDetectedResult.programs.front().streams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Teletext
				&& stream.teletextType == 0x02
				&& stream.teletextMagazine == 7
				&& stream.teletextPage == 0x99;
		});
	assert(detected150 != autoDetectedResult.programs.front().streams.end());
	assert(detected799 != autoDetectedResult.programs.front().streams.end());
	const auto detected775 = std::ranges::find_if(
		autoDetectedResult.programs.front().streams,
		[](const auto& stream)
		{
			return stream.kind == opentv::ElementaryStreamKind::Teletext
				&& stream.teletextType == 0x02
				&& stream.teletextMagazine == 7
				&& stream.teletextPage == 0x75;
		});
	assert(detected775 == autoDetectedResult.programs.front().streams.end());
	for (const auto [offset, value] : {std::pair {7, 0xe0}, std::pair {9, 0},
		std::pair {9, 1}, std::pair {9, 2}})
	{
		auto malformedStream = autoDetectedTeletextStream;
		malformedStream[2 * 188 + offset] = static_cast<std::byte>(value);
		const auto recovered = inspector.inspect(malformedStream);
		assert(recovered.programs.size() == 1);
		const auto& streams = recovered.programs.front().streams;
		assert(std::ranges::count_if(streams, [](const auto& stream)
			{
				return stream.kind == opentv::ElementaryStreamKind::Teletext
					&& stream.teletextType == 0x02;
			}) == 2);
	}

	opentv::TsStreamInspector epgInspector;
	const auto firstEitPacket = makeSectionPacket(0x12, eit);
	const auto repeatedEitPacket = makeSectionPacket(0x12, eit, 1);
	epgInspector.append(firstEitPacket);
	assert(epgInspector.takeEpgEvents().size() == 1);
	epgInspector.append(repeatedEitPacket);
	assert(epgInspector.takeEpgEvents().empty());

	{
		// A single-service recording that keeps the transponder's PAT and
		// another service's PMT: the audio-only programme listed first has no
		// packets and must not be chosen over the recorded video service.
		const auto stream = [](std::uint16_t pid, opentv::ElementaryStreamKind kind)
		{
			return opentv::ElementaryStreamInformation {.pid = pid, .kind = kind};
		};
		opentv::TsInspectionResult recording;
		recording.programs = {
			{.programNumber = 4920, .pmtPid = 120, .pcrPid = 921,
				.streams = {stream(921, opentv::ElementaryStreamKind::Audio)}},
			{.programNumber = 4912, .pmtPid = 108, .pcrPid = 0x1fff},
			{.programNumber = 4911, .pmtPid = 107, .pcrPid = 1920,
				.streams = {
					stream(1920, opentv::ElementaryStreamKind::Video),
					stream(1921, opentv::ElementaryStreamKind::Audio),
					stream(1925, opentv::ElementaryStreamKind::Teletext)}}
		};
		recording.pids = {
			{.pid = 120, .packetCount = 3},
			{.pid = 1920, .packetCount = 3000},
			{.pid = 1921, .packetCount = 150},
			{.pid = 1925, .packetCount = 90}
		};
		const auto *selected = opentv::selectPlayableProgram(recording);
		assert(selected != nullptr && selected->programNumber == 4911);

		// Video wins over a busier radio service; among equals, traffic decides.
		recording.programs.push_back({.programNumber = 5000, .pmtPid = 200,
			.pcrPid = 2001, .streams = {stream(2001, opentv::ElementaryStreamKind::Audio)}});
		recording.programs.push_back({.programNumber = 6000, .pmtPid = 300,
			.pcrPid = 3001, .streams = {
				stream(3001, opentv::ElementaryStreamKind::Video),
				stream(3002, opentv::ElementaryStreamKind::Audio)}});
		recording.pids.push_back({.pid = 2001, .packetCount = 100000});
		recording.pids.push_back({.pid = 3001, .packetCount = 5000});
		recording.pids.push_back({.pid = 3002, .packetCount = 200});
		selected = opentv::selectPlayableProgram(recording);
		assert(selected != nullptr && selected->programNumber == 6000);

		// Only a radio service carries data.
		recording.programs.erase(recording.programs.begin() + 2);
		recording.programs.pop_back();
		selected = opentv::selectPlayableProgram(recording);
		assert(selected != nullptr && selected->programNumber == 5000);

		recording.pids.clear();
		assert(opentv::selectPlayableProgram(recording) == nullptr);
	}
	return 0;
}
