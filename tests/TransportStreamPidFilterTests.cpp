#include "TransportStreamPidFilter.hpp"
#include "TransportStreamSubtitleExtractor.hpp"

#include <array>
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace
{
	constexpr std::size_t PacketSize = 188;

	[[nodiscard]] std::array<std::byte, PacketSize> packet(int pid)
	{
		std::array<std::byte, PacketSize> result {};
		result[0] = std::byte {0x47};
		result[1] = static_cast<std::byte>((pid >> 8) & 0x1f);
		result[2] = static_cast<std::byte>(pid & 0xff);
		return result;
	}

	void append(
		std::vector<std::byte>& destination,
		const std::array<std::byte, PacketSize>& source)
	{
		destination.insert(
			destination.end(),
			source.begin(),
			source.end());
	}

	[[nodiscard]] int packetPid(
		std::span<const std::byte, PacketSize> packet)
	{
		return (std::to_integer<int>(packet[1]) & 0x1f) << 8
			| std::to_integer<int>(packet[2]);
	}
}

int main()
{
	const PlaybackServiceSelection service {
		.serviceId = 1,
		.pmtPid = 100,
		.pcrPid = 200,
		.videoPid = 200,
		.audioPid = 300,
		.audioPids = {300},
		.streamPids = {200, 300, 350},
		.expectsVideo = true
	};
	TransportStreamPidFilter filter;
	filter.reset(service);
	assert(filter.enabled());
	assert(filter.allows(0));
	assert(filter.allows(100));
	assert(filter.allows(200));
	assert(filter.allows(300));
	assert(filter.allows(350));
	assert(!filter.allows(400));

	std::vector<std::byte> transportStream {std::byte {0}};
	append(transportStream, packet(0));
	append(transportStream, packet(100));
	append(transportStream, packet(200));
	append(transportStream, packet(300));
	append(transportStream, packet(350));
	append(transportStream, packet(400));
	const auto first = filter.filter(
		std::span<const std::byte> {transportStream}.first(100));
	assert(first.empty());
	const auto filtered = filter.filter(
		std::span<const std::byte> {transportStream}.subspan(100));
	assert(filtered.size() == 5 * PacketSize);
	assert(packetPid(std::span<const std::byte, PacketSize> {
		filtered.data(),
		PacketSize}) == 0);
	assert(packetPid(std::span<const std::byte, PacketSize> {
		filtered.data() + PacketSize,
		PacketSize}) == 100);
	assert(packetPid(std::span<const std::byte, PacketSize> {
		filtered.data() + 2 * PacketSize,
		PacketSize}) == 200);
	assert(packetPid(std::span<const std::byte, PacketSize> {
		filtered.data() + 3 * PacketSize,
		PacketSize}) == 300);
	assert(packetPid(std::span<const std::byte, PacketSize> {
		filtered.data() + 4 * PacketSize,
		PacketSize}) == 350);

	filter.allowAudio(301);
	const auto addedAudio = packet(301);
	const auto addedAudioResult = filter.filter(addedAudio);
	assert(addedAudioResult.size() == PacketSize);
	filter.allowStream(401);
	const auto addedSubtitle = packet(401);
	const auto addedSubtitleResult = filter.filter(addedSubtitle);
	assert(addedSubtitleResult.size() == PacketSize);

	TransportStreamPidFilter startupFilter;
	startupFilter.reset(
		service,
		TransportStreamStartMode::VideoRandomAccess);
	assert(startupFilter.waitingForVideoStart());
	const auto startupPat = packet(0);
	const auto startupPmt = packet(100);
	const auto incompleteVideo = packet(200);
	assert(startupFilter.filter(startupPat).empty());
	assert(startupFilter.filter(startupPmt).empty());
	assert(startupFilter.filter(incompleteVideo).empty());
	auto randomAccessVideo = packet(200);
	randomAccessVideo[3] = std::byte {0x30};
	randomAccessVideo[4] = std::byte {0x01};
	randomAccessVideo[5] = std::byte {0x40};
	const auto startup = startupFilter.filter(randomAccessVideo);
	assert(!startupFilter.waitingForVideoStart());
	assert(startup.size() == 3 * PacketSize);
	const auto rewrittenPat = std::span<const std::byte, PacketSize> {
		startup.data(),
		PacketSize};
	assert(packetPid(rewrittenPat) == 0);
	assert(std::to_integer<int>(rewrittenPat[13]) == 0);
	assert(std::to_integer<int>(rewrittenPat[14]) == service.serviceId);
	assert(
		((std::to_integer<int>(rewrittenPat[15]) & 0x1f) << 8
			| std::to_integer<int>(rewrittenPat[16]))
		== service.pmtPid);
	assert(packetPid(std::span<const std::byte, PacketSize> {
		startup.data() + PacketSize,
		PacketSize}) == service.pmtPid);
	assert(packetPid(std::span<const std::byte, PacketSize> {
		startup.data() + 2 * PacketSize,
		PacketSize}) == service.videoPid);

	// A caller that stops filtering after startup receives the packet the
	// filter split across two calls.
	{
		TransportStreamPidFilter splitFilter;
		splitFilter.reset(service, TransportStreamStartMode::VideoRandomAccess);
		std::vector<std::byte> input;
		append(input, startupPat);
		append(input, startupPmt);
		append(input, randomAccessVideo);
		const auto followingVideo = packet(200);
		input.insert(input.end(), followingVideo.begin(), followingVideo.begin() + 100);
		const auto started = splitFilter.filter(input);
		assert(!splitFilter.waitingForVideoStart());
		assert(started.size() == 3 * PacketSize);
		const auto pending = splitFilter.takePendingBytes();
		assert(pending.size() == 100);
		assert(std::equal(pending.begin(), pending.end(), followingVideo.begin()));
		assert(splitFilter.takePendingBytes().empty());
	}

	// After a seek, input starts before the chosen picture: an earlier
	// picture is skipped, and audio from its next PES start is passed on
	// after the programme tables, ahead of the chosen picture.
	{
		auto skippingService = service;
		skippingService.videoStartSkipBytes = 4 * PacketSize;
		TransportStreamPidFilter seekFilter;
		seekFilter.reset(skippingService, TransportStreamStartMode::VideoRandomAccess, true);
		auto audioStart = packet(300);
		audioStart[1] |= std::byte {0x40};
		const auto audioContinuation = packet(300);
		std::vector<std::byte> input;
		append(input, audioContinuation); // 0: before any PES start, dropped
		append(input, startupPat);        // 1
		append(input, randomAccessVideo); // 2: before the skip, not a start
		append(input, audioStart);        // 3
		append(input, startupPmt);        // 4
		append(input, audioContinuation); // 5
		append(input, randomAccessVideo); // 6: the chosen picture
		const auto started = seekFilter.filter(input);
		assert(!seekFilter.waitingForVideoStart());
		const auto pidAt = [&started](std::size_t index)
		{
			return packetPid(std::span<const std::byte, PacketSize> {
				started.data() + index * PacketSize, PacketSize});
		};
		assert(started.size() == 5 * PacketSize);
		assert(pidAt(0) == 0);
		assert(pidAt(1) == service.pmtPid);
		assert(pidAt(2) == 300);
		assert(std::to_integer<int>(started[2 * PacketSize + 1]) & 0x40);
		assert(pidAt(3) == 300);
		assert(pidAt(4) == service.videoPid);

		// Without keeping audio, the same input starts at the picture.
		TransportStreamPidFilter plainFilter;
		plainFilter.reset(skippingService, TransportStreamStartMode::VideoRandomAccess);
		assert(plainFilter.filter(input).size() == 3 * PacketSize);
	}

	TransportStreamPidFilter payloadFilter;
	payloadFilter.reset(
		service,
		TransportStreamStartMode::VideoPayloadUnit);
	assert(payloadFilter.filter(startupPat).empty());
	assert(payloadFilter.filter(startupPmt).empty());
	auto continuedVideo = packet(200);
	continuedVideo[3] = std::byte {0x10};
	assert(payloadFilter.filter(continuedVideo).empty());
	auto videoPayloadStart = packet(200);
	videoPayloadStart[1] |= std::byte {0x40};
	videoPayloadStart[3] = std::byte {0x10};
	const auto alignedPayload = payloadFilter.filter(videoPayloadStart);
	assert(alignedPayload.size() == 3 * PacketSize);
	assert(!payloadFilter.waitingForVideoStart());

	auto teletextPacket = packet(35);
	teletextPacket[1] |= std::byte {0x40};
	teletextPacket[3] = std::byte {0x10};
	teletextPacket[4] = std::byte {0x00};
	teletextPacket[5] = std::byte {0x00};
	teletextPacket[6] = std::byte {0x01};
	teletextPacket[7] = std::byte {0xbd};
	teletextPacket[8] = std::byte {0x00};
	teletextPacket[9] = std::byte {0xb2};
	teletextPacket[10] = std::byte {0x80};
	teletextPacket[11] = std::byte {0x00};
	teletextPacket[12] = std::byte {0x24};
	for (std::size_t index = 13; index < 49; ++index)
	{
		teletextPacket[index] = std::byte {0x00};
	}
	teletextPacket[49] = std::byte {0x10};
	teletextPacket[50] = std::byte {0x02};
	TransportStreamSubtitleExtractor extractor;
	extractor.reset(35);
	assert(extractor.push(std::span {teletextPacket}.first(100)).empty());
	const auto subtitlePackets = extractor.push(
		std::span {teletextPacket}.subspan(100));
	assert(subtitlePackets.size() == 1);
	assert(subtitlePackets.front().payload.size() == 139);
	assert(subtitlePackets.front().payload[0] == std::byte {0x10});
	assert(subtitlePackets.front().payload[1] == std::byte {0x02});
	assert(!subtitlePackets.front().presentationTimestampMicroseconds);
	for (const auto [offset, value] : {std::pair {7, 0xe0}, std::pair {9, 0},
		std::pair {9, 1}, std::pair {9, 2}})
	{
		auto malformed = teletextPacket;
		malformed[offset] = static_cast<std::byte>(value);
		extractor.reset(35);
		assert(extractor.push(malformed).empty());
		auto continuation = packet(35);
		continuation[3] = std::byte {0x10};
		for (int index = 0; index < 1000; ++index)
		{
			assert(extractor.push(continuation).empty());
		}
		const auto recovered = extractor.push(teletextPacket);
		assert(recovered.size() == 1);
		assert(recovered.front().payload == subtitlePackets.front().payload);
	}
	{
		std::vector<std::byte> pes(6 + 0xffff, std::byte {0x55});
		const std::array<std::uint8_t, 9> header {0, 0, 1, 0xbd, 0xff, 0xff, 0x80, 0, 0};
		for (std::size_t index = 0; index < header.size(); ++index)
		{
			pes[index] = static_cast<std::byte>(header[index]);
		}
		extractor.reset(35);
		for (std::size_t offset = 0; offset < pes.size(); offset += 184)
		{
			auto next = packet(35);
			next[3] = std::byte {0x10};
			if (offset == 0)
			{
				next[1] |= std::byte {0x40};
			}
			const auto count = std::min<std::size_t>(184, pes.size() - offset);
			std::copy_n(pes.begin() + offset, count, next.begin() + 4);
			const auto extracted = extractor.push(next);
			if (offset + count < pes.size())
			{
				assert(extracted.empty());
			}
			else
			{
				assert(extracted.size() == 1);
				assert(extracted.front().payload == std::vector<std::byte>(pes.begin() + 9, pes.end()));
			}
		}
	}

	auto timestampPacket = packet(200);
	timestampPacket[1] |= std::byte {0x40};
	timestampPacket[3] = std::byte {0x10};
	timestampPacket[4] = std::byte {0x00};
	timestampPacket[5] = std::byte {0x00};
	timestampPacket[6] = std::byte {0x01};
	timestampPacket[7] = std::byte {0xe0};
	timestampPacket[8] = std::byte {0x00};
	timestampPacket[9] = std::byte {0x00};
	timestampPacket[10] = std::byte {0x80};
	timestampPacket[11] = std::byte {0x80};
	timestampPacket[12] = std::byte {0x05};
	const std::uint64_t timestamp = 90'000;
	timestampPacket[13] = static_cast<std::byte>(
		0x20U | ((timestamp >> 29U) & 0x0eU) | 1U);
	timestampPacket[14] = static_cast<std::byte>(timestamp >> 22U);
	timestampPacket[15] = static_cast<std::byte>(
		((timestamp >> 14U) & 0xfeU) | 1U);
	timestampPacket[16] = static_cast<std::byte>(timestamp >> 7U);
	timestampPacket[17] = static_cast<std::byte>((timestamp << 1U) | 1U);
	TransportStreamTimestampExtractor timestampExtractor;
	timestampExtractor.reset(200);
	assert(timestampExtractor.push(
		std::span {timestampPacket}.first(80)).empty());
	const auto timestamps = timestampExtractor.push(
		std::span {timestampPacket}.subspan(80));
	assert(timestamps.size() == 1);
	assert(timestamps.front() == 1'000'000);

	// Timestamps continue across the 33-bit wrap, like the demuxers' audio
	// and video timestamps, and late ones from before it keep their place.
	{
		auto withTimestamp = [timestampPacket](std::uint64_t ticks) mutable
		{
			timestampPacket[13] = static_cast<std::byte>(
				0x20U | ((ticks >> 29U) & 0x0eU) | 1U);
			timestampPacket[14] = static_cast<std::byte>(ticks >> 22U);
			timestampPacket[15] = static_cast<std::byte>(((ticks >> 14U) & 0xfeU) | 1U);
			timestampPacket[16] = static_cast<std::byte>(ticks >> 7U);
			timestampPacket[17] = static_cast<std::byte>((ticks << 1U) | 1U);
			return timestampPacket;
		};
		constexpr std::uint64_t Wrap = 1ULL << 33U;
		TransportStreamTimestampExtractor wrapping;
		wrapping.reset(200);
		const auto before = wrapping.push(withTimestamp(Wrap - 90'000));
		const auto after = wrapping.push(withTimestamp(90'000));
		const auto late = wrapping.push(withTimestamp(Wrap - 45'000));
		assert(before.size() == 1 && after.size() == 1 && late.size() == 1);
		assert(after.front() - before.front() == 2'000'000);
		assert(late.front() - before.front() == 500'000);
		wrapping.reset(200);
		assert(wrapping.push(withTimestamp(90'000)).front() == 1'000'000);
	}

	TransportStreamSubtitleBootstrapBuffer bootstrapBuffer {2 * PacketSize};
	auto firstBootstrapPacket = packet(400);
	firstBootstrapPacket[4] = std::byte {1};
	auto secondBootstrapPacket = packet(400);
	secondBootstrapPacket[4] = std::byte {2};
	const auto otherBootstrapPacket = packet(401);
	bootstrapBuffer.push(std::span {firstBootstrapPacket}.first(100));
	bootstrapBuffer.push(std::span {firstBootstrapPacket}.subspan(100));
	bootstrapBuffer.push(secondBootstrapPacket);
	bootstrapBuffer.push(otherBootstrapPacket);
	assert(bootstrapBuffer.snapshot(400).size() == 2 * PacketSize);
	assert(bootstrapBuffer.snapshot(400, PacketSize) == std::vector<std::byte>(
		secondBootstrapPacket.begin(),
		secondBootstrapPacket.end()));
	assert(bootstrapBuffer.snapshot(401) == std::vector<std::byte>(
		otherBootstrapPacket.begin(),
		otherBootstrapPacket.end()));
	bootstrapBuffer.clear();
	bootstrapBuffer.ignorePid(401);
	bootstrapBuffer.push(otherBootstrapPacket);
	assert(bootstrapBuffer.snapshot(400).empty());
	assert(bootstrapBuffer.snapshot(401).empty());
}
