#pragma once

#include "VideoRandomAccess.hpp"

#include <QFile>
#include <QString>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

enum class TimeshiftStorageMode
{
	Memory,
	File
};

struct TimeshiftBufferConfiguration
{
	TimeshiftStorageMode storageMode {TimeshiftStorageMode::Memory};
	QString storagePath;
	std::uint64_t memoryReserveBytes {2ULL * 1024ULL * 1024ULL * 1024ULL};
	std::uint64_t maximumMemoryBytes {8ULL * 1024ULL * 1024ULL * 1024ULL};
	std::uint64_t maximumFileBytes {8ULL * 1024ULL * 1024ULL * 1024ULL};
	std::uint64_t diskReserveBytes {2ULL * 1024ULL * 1024ULL * 1024ULL};
	// Optional replacements for the system capacity queries, for tests.
	// Empty probes query available memory and free disk space.
	std::function<std::optional<std::uint64_t>()> availableMemoryProbe;
	std::function<std::optional<std::uint64_t>()> availableDiskProbe;
};

struct TimeshiftRange
{
	std::int64_t earliestMilliseconds {};
	std::int64_t liveMilliseconds {};
	std::uint64_t retainedBytes {};
	bool available {};
};

struct TimeshiftSeekPoint
{
	std::uint64_t offset {};
	std::int64_t milliseconds {};
};

class TimeshiftBuffer final
{
public:
	TimeshiftBuffer();
	~TimeshiftBuffer();
	TimeshiftBuffer(const TimeshiftBuffer&) = delete;
	TimeshiftBuffer& operator=(const TimeshiftBuffer&) = delete;

	[[nodiscard]] bool reset(
		const TimeshiftBufferConfiguration& configuration,
		int pcrPid,
		int videoPid,
		int pmtPid,
		VideoCodec videoCodec = VideoCodec::Unknown);
	// Uses an existing transport-stream file, for example a recording, as
	// read-only storage. The file is never modified. Opening samples PCRs
	// across the file into a coarse time map, so range() covers the whole
	// file at once, as players derive a duration from first and last
	// timestamps. The exact index is a window that indexFile() extends
	// forwards; prepareFileSeek() moves it to a seek target. Only the window
	// is readable.
	[[nodiscard]] bool openFile(
		const QString& path,
		int pcrPid,
		int videoPid,
		int pmtPid,
		VideoCodec videoCodec = VideoCodec::Unknown);
	// Indexes up to maximumBytes more of an opened file. Returns false on a
	// read error.
	[[nodiscard]] bool indexFile(std::size_t maximumBytes);
	// Makes seekPoint() exact for a time in an opened file: indexes forwards
	// when the time lies just ahead of the window, otherwise restarts the
	// window shortly before the time estimated from the coarse map. Returns
	// false when the time could not be indexed.
	[[nodiscard]] bool prepareFileSeek(std::int64_t milliseconds);
	[[nodiscard]] bool indexingComplete() const;
	[[nodiscard]] bool fileBacked() const;
	void clear();
	[[nodiscard]] bool append(std::span<const std::byte> data);
	[[nodiscard]] TimeshiftRange range() const;
	[[nodiscard]] std::optional<TimeshiftSeekPoint> seekPoint(
		std::int64_t milliseconds) const;
	[[nodiscard]] std::uint64_t offsetForTime(
		std::int64_t milliseconds) const;
	// Stream time of the first timeline point at or after a byte offset.
	[[nodiscard]] std::int64_t timeForOffset(std::uint64_t offset) const;
	[[nodiscard]] std::vector<std::byte> read(
		std::uint64_t offset,
		std::uint64_t endOffset,
		std::size_t maximumBytes) const;
	[[nodiscard]] std::uint64_t startOffset() const;
	[[nodiscard]] std::uint64_t endOffset() const;
	[[nodiscard]] QString error() const;
	// Moves the stored data that covers [start, end) into a separate,
	// read-only buffer, which deletes it when destroyed. This buffer can then
	// be cleared at once while a save of that range continues. Returns null
	// for an external file, which is never moved.
	[[nodiscard]] std::unique_ptr<TimeshiftBuffer> detachRange(
		std::uint64_t start,
		std::uint64_t end);

private:
	struct MemoryBlock
	{
		std::uint64_t offset {};
		std::vector<std::byte> data;
	};

	struct FileSegment
	{
		QString path;
		std::uint64_t offset {};
		std::uint64_t size {};
	};

	// System capacity is sampled periodically. Between samples, the buffer's
	// own growth and evictions are applied to the last sample, so eviction
	// takes effect immediately without querying the system for every block.
	struct CapacityEstimate
	{
		std::optional<std::uint64_t> sampledBytes;
		std::uint64_t retainedBytesAtSample {};
		std::chrono::steady_clock::time_point sampledAt;
		bool sampled {};
	};

	struct TimelinePoint
	{
		std::uint64_t offset {};
		std::int64_t milliseconds {};
	};

	[[nodiscard]] bool appendMemory(std::span<const std::byte> data);
	[[nodiscard]] bool appendFile(std::span<const std::byte> data);
	[[nodiscard]] bool openFileSegment(std::uint64_t offset);
	void closeFileSegment();
	void removeOldestStorage();
	[[nodiscard]] bool enforceStorageLimit(std::uint64_t incomingBytes);
	void scan(std::span<const std::byte> data, std::uint64_t offset);
	void buildFileTimeMap();
	void anchorFileIndex(std::uint64_t offset);
	[[nodiscard]] std::int64_t fileTimeForOffset(std::uint64_t offset) const;
	[[nodiscard]] std::uint64_t fileOffsetForTime(std::int64_t milliseconds) const;
	[[nodiscard]] bool fileIndexCovers(std::int64_t milliseconds) const;
	void scanPacket(const std::byte *packet, std::uint64_t offset);
	void pruneTimeline();
	[[nodiscard]] std::uint64_t retainedBytes() const;
	[[nodiscard]] std::uint64_t availableMemory() const;
	[[nodiscard]] std::uint64_t availableDisk() const;
	[[nodiscard]] std::uint64_t estimatedAvailable(
		CapacityEstimate& estimate,
		std::uint64_t reserveBytes,
		std::optional<std::uint64_t> (*sample)(const TimeshiftBuffer&)) const;
	[[nodiscard]] static std::optional<std::uint64_t> sampleMemory(
		const TimeshiftBuffer& buffer);
	[[nodiscard]] static std::optional<std::uint64_t> sampleDisk(
		const TimeshiftBuffer& buffer);
	[[nodiscard]] std::optional<std::uint64_t> pcrTicks(
		const std::byte *packet) const;
	[[nodiscard]] int packetPid(const std::byte *packet) const;

	static constexpr std::size_t PacketSize = 188;
	static constexpr std::uint64_t FileSegmentSize = 8ULL * 1024ULL * 1024ULL;
	static constexpr std::uint64_t PcrWrapTicks = (1ULL << 33U) * 300ULL;
	// The largest gap between PCRs taken as elapsed time. PCRs repeat at
	// least every 100 ms; this covers short reception losses.
	static constexpr std::uint64_t MaximumPcrStepTicks = 10ULL * 27'000'000ULL;
	static constexpr std::chrono::milliseconds CapacitySampleInterval {250};

	TimeshiftBufferConfiguration _configuration;
	TimeshiftStorageMode _storageMode {TimeshiftStorageMode::Memory};
	std::deque<MemoryBlock> _memoryBlocks;
	std::deque<FileSegment> _fileSegments;
	std::deque<TimelinePoint> _timeline;
	// For an opened file: sampled PCR times across the whole file, by offset.
	std::vector<TimelinePoint> _fileTimeMap;
	std::deque<TimelinePoint> _randomAccessPoints;
	std::deque<std::uint64_t> _patOffsets;
	std::deque<std::uint64_t> _pmtOffsets;
	std::vector<std::byte> _scanPending;
	mutable QFile _currentFile;
	QFile _indexedFile;
	std::uint64_t _indexedFileSize {};
	// Where the exact index of an opened file starts.
	std::uint64_t _indexStartOffset {};
	bool _externalFile {};
	mutable CapacityEstimate _memoryCapacity;
	mutable CapacityEstimate _diskCapacity;
	std::chrono::steady_clock::time_point _lastMemoryTrim;
	QString _sessionPath;
	QString _error;
	std::uint64_t _writeOffset {};
	std::uint64_t _retainedBytes {};
	std::uint64_t _scanPendingOffset {};
	// Time since the first PCR, in 27 MHz ticks.
	std::uint64_t _timelineTicks {};
	std::uint64_t _lastRawPcrTicks {};
	int _pcrPid {-1};
	int _videoPid {-1};
	VideoCodec _videoCodec {VideoCodec::Unknown};
	int _pmtPid {-1};
	int _nextFileSegment {};
	bool _hasPcr {};
};
