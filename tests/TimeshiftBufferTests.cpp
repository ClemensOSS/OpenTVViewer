#include "TimeshiftBuffer.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace
{
	constexpr std::size_t PacketSize = 188;

	[[nodiscard]] std::array<std::byte, PacketSize> packet(
		int pid,
		bool payloadStart = false)
	{
		std::array<std::byte, PacketSize> result;
		result.fill(std::byte {0xff});
		result[0] = std::byte {0x47};
		result[1] = static_cast<std::byte>(
			((pid >> 8) & 0x1f) | (payloadStart ? 0x40 : 0));
		result[2] = static_cast<std::byte>(pid & 0xff);
		result[3] = std::byte {0x10};
		return result;
	}

	[[nodiscard]] std::array<std::byte, PacketSize> pcrPacket(
		int pid,
		std::int64_t milliseconds)
	{
		auto result = packet(pid);
		const auto base = static_cast<std::uint64_t>(milliseconds) * 90ULL;
		result[3] = std::byte {0x30};
		result[4] = std::byte {0x07};
		result[5] = std::byte {0x10};
		result[6] = static_cast<std::byte>(base >> 25U);
		result[7] = static_cast<std::byte>(base >> 17U);
		result[8] = static_cast<std::byte>(base >> 9U);
		result[9] = static_cast<std::byte>(base >> 1U);
		result[10] = static_cast<std::byte>((base & 0x01U) << 7U);
		result[11] = std::byte {0};
		return result;
	}

	[[nodiscard]] std::array<std::byte, PacketSize> randomAccessPacket(int pid)
	{
		auto result = packet(pid);
		result[3] = std::byte {0x30};
		result[4] = std::byte {0x01};
		result[5] = std::byte {0x40};
		return result;
	}

	void append(
		std::vector<std::byte>& destination,
		const std::array<std::byte, PacketSize>& source)
	{
		destination.insert(destination.end(), source.begin(), source.end());
	}
}

int main()
{
	constexpr auto PmtPid = 100;
	constexpr auto VideoPid = 200;
	std::vector<std::byte> stream;
	append(stream, packet(0, true));
	append(stream, packet(PmtPid, true));
	append(stream, pcrPacket(VideoPid, 0));
	append(stream, randomAccessPacket(VideoPid));
	append(stream, pcrPacket(VideoPid, 1000));
	append(stream, randomAccessPacket(VideoPid));
	append(stream, pcrPacket(VideoPid, 2000));

	TimeshiftBuffer memoryBuffer;
	TimeshiftBufferConfiguration memoryConfiguration {
		.storageMode = TimeshiftStorageMode::Memory,
		.memoryReserveBytes = 0
	};
	assert(memoryBuffer.reset(
		memoryConfiguration,
		VideoPid,
		VideoPid,
		PmtPid));
	assert(memoryBuffer.append(stream));
	const auto memoryRange = memoryBuffer.range();
	assert(memoryRange.available);
	assert(memoryRange.earliestMilliseconds == 0);
	assert(memoryRange.liveMilliseconds == 2000);
	assert(memoryRange.retainedBytes == stream.size());
	const auto seekPoint = memoryBuffer.seekPoint(1500);
	assert(seekPoint.has_value());
	assert(seekPoint->milliseconds == 1500);
	assert(seekPoint->offset == 0);
	assert(memoryBuffer.offsetForTime(1500) == 6 * PacketSize);
	assert(memoryBuffer.read(
		memoryBuffer.startOffset(),
		memoryBuffer.endOffset(),
		stream.size()) == stream);
	for (std::size_t offset = 0; offset < stream.size(); ++offset)
	{
		const auto end = std::min(stream.size(), offset + 73);
		assert(memoryBuffer.read(offset, end, 73)
			== std::vector<std::byte>(stream.begin() + offset, stream.begin() + end));
	}
	memoryBuffer.clear();
	assert(!memoryBuffer.range().available);
	assert(memoryBuffer.range().retainedBytes == 0);

	TimeshiftBuffer limitedMemoryBuffer;
	TimeshiftBufferConfiguration limitedMemoryConfiguration {
		.storageMode = TimeshiftStorageMode::Memory,
		.memoryReserveBytes = 0,
		.maximumMemoryBytes = 2 * PacketSize
	};
	assert(limitedMemoryBuffer.reset(
		limitedMemoryConfiguration,
		VideoPid,
		VideoPid,
		PmtPid));
	const auto firstPacket = packet(0);
	const auto secondPacket = packet(PmtPid);
	const auto thirdPacket = packet(VideoPid);
	assert(limitedMemoryBuffer.append(firstPacket));
	assert(limitedMemoryBuffer.append(secondPacket));
	assert(limitedMemoryBuffer.append(thirdPacket));
	assert(limitedMemoryBuffer.range().retainedBytes == 2 * PacketSize);
	assert(limitedMemoryBuffer.startOffset() == PacketSize);
	std::vector<std::byte> retainedPackets;
	append(retainedPackets, secondPacket);
	append(retainedPackets, thirdPacket);
	assert(limitedMemoryBuffer.read(
		limitedMemoryBuffer.startOffset(),
		limitedMemoryBuffer.endOffset(),
		2 * PacketSize) == retainedPackets);
	for (int index = 0; index < 1000; ++index)
	{
		assert(limitedMemoryBuffer.append(thirdPacket));
		assert(limitedMemoryBuffer.range().retainedBytes == 2 * PacketSize);
		assert(limitedMemoryBuffer.read(limitedMemoryBuffer.startOffset() + PacketSize - 10,
			limitedMemoryBuffer.endOffset(), 20).size() == 20);
	}

	QTemporaryDir temporaryDirectory;
	assert(temporaryDirectory.isValid());
	TimeshiftBuffer fileBuffer;
	TimeshiftBufferConfiguration fileConfiguration {
		.storageMode = TimeshiftStorageMode::File,
		.storagePath = temporaryDirectory.path(),
		.maximumFileBytes = 256ULL * 1024ULL,
		.diskReserveBytes = 0
	};
	assert(fileBuffer.reset(
		fileConfiguration,
		VideoPid,
		VideoPid,
		PmtPid));
	assert(fileBuffer.append(stream));
	assert(fileBuffer.read(
		fileBuffer.startOffset(),
		fileBuffer.endOffset(),
		stream.size()) == stream);
	fileBuffer.clear();
	assert(fileBuffer.range().retainedBytes == 0);
	assert(QDir {temporaryDirectory.path()}.entryList(
		QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());

	// Read both closed segments and the still-buffered live segment, including
	// reads spanning a segment boundary after indexed lookup.
	fileConfiguration.maximumFileBytes = 32ULL * 1024ULL * 1024ULL;
	assert(fileBuffer.reset(fileConfiguration, VideoPid, VideoPid, PmtPid));
	constexpr std::size_t segmentSize = 8 * 1024 * 1024;
	std::vector<std::byte> segmented(segmentSize * 2 + 1000);
	for (std::size_t index = 0; index < segmented.size(); ++index)
	{
		segmented[index] = static_cast<std::byte>(index % 251);
	}
	assert(fileBuffer.append(segmented));
	for (const auto offset : {std::size_t{123}, segmentSize - 73,
		segmentSize + 123, segmentSize * 2 - 73, segmentSize * 2 + 123})
	{
		assert(fileBuffer.read(offset, offset + 200, 200)
			== std::vector<std::byte>(segmented.begin() + offset, segmented.begin() + offset + 200));
	}

	const auto sessions = QDir(temporaryDirectory.path()).entryList(
		{QStringLiteral("opentv-timeshift-*")}, QDir::Dirs | QDir::NoDotAndDotDot);
	assert(sessions.size() == 1);
	const QDir sessionDirectory(temporaryDirectory.filePath(sessions.front()));
	const auto segments = sessionDirectory.entryList({QStringLiteral("segment-*.ts")},
		QDir::Files, QDir::Name);
	assert(segments.size() == 3);
	QFile truncatedSegment(sessionDirectory.filePath(segments.front()));
	assert(truncatedSegment.open(QIODevice::ReadWrite));
	assert(truncatedSegment.resize(segmentSize - 100));
	truncatedSegment.close();
	assert(fileBuffer.read(segmentSize - 200, segmentSize + 200, 400).empty());
	assert(fileBuffer.read(segmentSize - 50, segmentSize + 50, 100).empty());
	assert(fileBuffer.read(segmentSize, segmentSize + 200, 200)
		== std::vector<std::byte>(segmented.begin() + segmentSize,
			segmented.begin() + segmentSize + 200));

	// A system-memory reserve shrinks the cache to the remaining headroom
	// instead of emptying it, and the system is not queried for every block.
	{
		constexpr std::uint64_t Reserve = 1024ULL * 1024ULL * 1024ULL;
		constexpr std::uint64_t Headroom = 32ULL * 1024ULL * 1024ULL;
		constexpr std::size_t BlockPackets = 1394;
		std::vector<std::byte> block;
		for (std::size_t index = 0; index < BlockPackets; ++index)
		{
			append(block, packet(VideoPid));
		}
		TimeshiftBuffer pressuredBuffer;
		int probeCalls = 0;
		TimeshiftBufferConfiguration pressuredConfiguration {
			.storageMode = TimeshiftStorageMode::Memory,
			.memoryReserveBytes = Reserve,
			.maximumMemoryBytes = 1024ULL * 1024ULL * 1024ULL
		};
		// The simulated system has Reserve + Headroom available before the
		// cache allocates anything, and gets evicted memory back.
		pressuredConfiguration.availableMemoryProbe =
			[&pressuredBuffer, &probeCalls]() -> std::optional<std::uint64_t>
			{
				++probeCalls;
				return Reserve + Headroom - pressuredBuffer.range().retainedBytes;
			};
		assert(pressuredBuffer.reset(pressuredConfiguration, VideoPid, VideoPid, PmtPid));
		const auto appends = 3 * static_cast<int>(Headroom / block.size());
		for (int index = 0; index < appends; ++index)
		{
			assert(pressuredBuffer.append(block));
			const auto retained = pressuredBuffer.range().retainedBytes;
			assert(retained <= Headroom);
			assert(retained + block.size() > Headroom || index < appends / 3);
		}
		assert(probeCalls < appends / 4);
	}

	// An unavailable system value bounds the cache only by its maximum size.
	{
		TimeshiftBuffer unknownBuffer;
		TimeshiftBufferConfiguration unknownConfiguration {
			.storageMode = TimeshiftStorageMode::Memory,
			.memoryReserveBytes = 1024ULL * 1024ULL * 1024ULL
		};
		unknownConfiguration.availableMemoryProbe =
			[]() -> std::optional<std::uint64_t> { return std::nullopt; };
		assert(unknownBuffer.reset(unknownConfiguration, VideoPid, VideoPid, PmtPid));
		assert(unknownBuffer.append(stream));
		assert(unknownBuffer.range().retainedBytes == stream.size());
	}

	// A recording is indexed incrementally as read-only storage.
	{
		QTemporaryDir recordingDirectory;
		assert(recordingDirectory.isValid());
		const auto recordingPath = QDir {recordingDirectory.path()}.filePath(
			QStringLiteral("recording.ts"));
		{
			QFile recording {recordingPath};
			assert(recording.open(QIODevice::WriteOnly));
			assert(recording.write(reinterpret_cast<const char *>(stream.data()),
				static_cast<qint64>(stream.size())) == static_cast<qint64>(stream.size()));
		}
		TimeshiftBuffer fileSource;
		assert(fileSource.openFile(recordingPath, VideoPid, VideoPid, PmtPid));
		assert(fileSource.fileBacked());
		assert(!fileSource.indexingComplete());
		// The first and last PCR give the whole file's range before indexing.
		assert(fileSource.range().available);
		assert(fileSource.range().earliestMilliseconds == 0);
		assert(fileSource.range().liveMilliseconds == 2000);
		// Chunks deliberately split transport packets.
		while (!fileSource.indexingComplete())
		{
			assert(fileSource.indexFile(100));
		}
		const auto fileRange = fileSource.range();
		assert(fileRange.available);
		assert(fileRange.earliestMilliseconds == 0);
		assert(fileRange.liveMilliseconds == 2000);
		assert(fileSource.endOffset() == stream.size());
		assert(fileSource.read(0, fileSource.endOffset(), stream.size()) == stream);
		const auto fileSeekPoint = fileSource.seekPoint(1500);
		assert(fileSeekPoint.has_value() && fileSeekPoint->offset == 0);
		assert(!fileSource.append(stream));
		fileSource.clear();
		assert(QFile::exists(recordingPath));
		assert(QFile {recordingPath}.size() == static_cast<qint64>(stream.size()));
	}

	// A long recording covers its whole length at once, and a seek indexes
	// only a window around the target, at the time the file's PCRs give.
	{
		constexpr std::int64_t DurationMilliseconds = 600'000;
		constexpr int FillerPacketsPer100Milliseconds = 35;
		const auto recording = [&](bool pcrReset)
		{
			std::vector<std::byte> data;
			for (std::int64_t time = 0; time <= DurationMilliseconds; time += 100)
			{
				if (time % 1000 == 0)
				{
					append(data, packet(0, true));
					append(data, packet(PmtPid, true));
				}
				// The broadcaster's clock restarts halfway through.
				const auto pcrTime = pcrReset && time >= DurationMilliseconds / 2
					? time - DurationMilliseconds / 2 + 50
					: time;
				append(data, pcrPacket(VideoPid, pcrTime));
				if (time % 1000 == 0)
				{
					append(data, randomAccessPacket(VideoPid));
				}
				for (int filler = 0; filler < FillerPacketsPer100Milliseconds; ++filler)
				{
					append(data, packet(VideoPid));
				}
			}
			return data;
		};
		const auto bytesPerSecond = 10 * (FillerPacketsPer100Milliseconds + 1) * PacketSize;
		QTemporaryDir directory;
		assert(directory.isValid());
		const auto write = [&](const QString& name, const std::vector<std::byte>& data)
		{
			const auto path = QDir {directory.path()}.filePath(name);
			QFile file {path};
			assert(file.open(QIODevice::WriteOnly));
			assert(file.write(reinterpret_cast<const char *>(data.data()),
				static_cast<qint64>(data.size())) == static_cast<qint64>(data.size()));
			return path;
		};
		const auto longPath = write(QStringLiteral("long.ts"), recording(false));
		TimeshiftBuffer file;
		assert(file.openFile(longPath, VideoPid, VideoPid, PmtPid));
		assert(file.range().available);
		assert(file.range().liveMilliseconds == DurationMilliseconds);
		assert(file.endOffset() == 0);

		assert(file.prepareFileSeek(400'000));
		const auto windowStart = file.startOffset();
		assert(windowStart > 0);
		// Only a few seconds before the target are indexed.
		assert(file.endOffset() - windowStart < 20ULL * bytesPerSecond);
		const auto point = file.seekPoint(400'000);
		assert(point.has_value());
		assert(point->offset >= windowStart);
		assert(std::abs(file.timeForOffset(point->offset) - 400'000) <= 1000);
		assert(file.read(point->offset, file.endOffset(), PacketSize).front()
			== std::byte {0x47});

		// A little further on, the window grows instead of moving.
		assert(file.prepareFileSeek(410'000));
		assert(file.startOffset() == windowStart);
		assert(std::abs(file.timeForOffset(file.seekPoint(410'000)->offset) - 410'000) <= 1000);

		// Back near the start, the window moves there.
		assert(file.prepareFileSeek(2000));
		assert(file.startOffset() < windowStart);
		assert(std::abs(file.timeForOffset(file.seekPoint(2000)->offset) - 2000) <= 1000);

		// A PCR reset in the middle keeps the duration from the byte rate.
		const auto resetPath = write(QStringLiteral("reset.ts"), recording(true));
		TimeshiftBuffer resetFile;
		assert(resetFile.openFile(resetPath, VideoPid, VideoPid, PmtPid));
		assert(std::abs(resetFile.range().liveMilliseconds - DurationMilliseconds) <= 10'000);
	}

	// PCR jumps re-anchor the timeline instead of freezing it: a reset back
	// to an earlier PCR, an implausible forward jump, a marked discontinuity
	// and the 33-bit wrap.
	{
		const auto liveAfter = [&](const std::vector<std::array<std::byte, PacketSize>>& packets)
		{
			std::vector<std::byte> jumps;
			append(jumps, packet(0, true));
			for (const auto& current : packets)
			{
				append(jumps, current);
			}
			TimeshiftBuffer buffer;
			assert(buffer.reset(memoryConfiguration, VideoPid, VideoPid, PmtPid));
			assert(buffer.append(jumps));
			return buffer.range().liveMilliseconds;
		};
		assert(liveAfter({pcrPacket(VideoPid, 0), pcrPacket(VideoPid, 500),
			pcrPacket(VideoPid, 1000), pcrPacket(VideoPid, 100),
			pcrPacket(VideoPid, 600), pcrPacket(VideoPid, 1100)}) == 2000);
		assert(liveAfter({pcrPacket(VideoPid, 0), pcrPacket(VideoPid, 500),
			pcrPacket(VideoPid, 1'000'000), pcrPacket(VideoPid, 1'000'500)}) == 1000);
		auto marked = pcrPacket(VideoPid, 700);
		marked[5] |= std::byte {0x80};
		assert(liveAfter({pcrPacket(VideoPid, 0), pcrPacket(VideoPid, 300),
			marked, pcrPacket(VideoPid, 1000)}) == 600);
		constexpr std::int64_t WrapMilliseconds = (1LL << 33) / 90;
		assert(liveAfter({pcrPacket(VideoPid, WrapMilliseconds - 400),
			pcrPacket(VideoPid, WrapMilliseconds - 100),
			pcrPacket(VideoPid, WrapMilliseconds + 100),
			pcrPacket(VideoPid, WrapMilliseconds + 300)}) == 700);
	}

	// A pending save keeps the part of the cache it needs while the cache is
	// cleared for the next channel, in memory and on disk.
	const auto entriesBefore = QDir {temporaryDirectory.path()}.entryList(
		QDir::NoDotAndDotDot | QDir::AllEntries);
	for (const auto& configuration : {memoryConfiguration, fileConfiguration})
	{
		TimeshiftBuffer cache;
		assert(cache.reset(configuration, VideoPid, VideoPid, PmtPid));
		assert(cache.append(stream));
		auto detached = cache.detachRange(PacketSize, stream.size());
		assert(detached);
		cache.clear();
		assert(cache.read(0, stream.size(), stream.size()).empty());
		assert(detached->startOffset() <= PacketSize);
		assert(detached->read(PacketSize, stream.size(), stream.size())
			== std::vector<std::byte>(stream.begin() + PacketSize, stream.end()));
		// The cleared cache starts a new session that does not share files.
		assert(cache.reset(configuration, VideoPid, VideoPid, PmtPid));
		assert(cache.append(stream));
		assert(detached->read(PacketSize, stream.size(), stream.size()).size()
			== stream.size() - PacketSize);
		detached.reset();
		assert(cache.read(0, stream.size(), stream.size()) == stream);
	}
	// Nothing of the file sessions is left on disk.
	assert(QDir {temporaryDirectory.path()}.entryList(
		QDir::NoDotAndDotDot | QDir::AllEntries) == entriesBefore);
}
