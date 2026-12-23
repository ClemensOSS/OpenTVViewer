#include "TimeshiftBuffer.hpp"

#include "SystemMemoryInfo.hpp"

#include <QDir>
#include <QStorageInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <utility>
#include <limits>

#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace
{
	[[nodiscard]] std::uint64_t saturatingAdd(
		std::uint64_t left,
		std::uint64_t right)
	{
		return right > std::numeric_limits<std::uint64_t>::max() - left
			? std::numeric_limits<std::uint64_t>::max()
			: left + right;
	}
}

TimeshiftBuffer::TimeshiftBuffer() = default;

TimeshiftBuffer::~TimeshiftBuffer()
{
	clear();
}

bool TimeshiftBuffer::reset(
	const TimeshiftBufferConfiguration& configuration,
	int pcrPid,
	int videoPid,
	int pmtPid,
	VideoCodec videoCodec)
{
	clear();
	_configuration = configuration;
	_storageMode = configuration.storageMode;
	_pcrPid = pcrPid;
	_videoPid = videoPid;
	_videoCodec = videoCodec;
	_pmtPid = pmtPid;
	if (_storageMode == TimeshiftStorageMode::Memory)
	{
		return true;
	}

	QDir storageDirectory {configuration.storagePath};
	if (!storageDirectory.exists()
		&& !storageDirectory.mkpath(QStringLiteral(".")))
	{
		_error = QStringLiteral("Unable to create the timeshift directory");
		return false;
	}
	QTemporaryDir sessionDirectory {
		storageDirectory.filePath(QStringLiteral("opentv-timeshift-XXXXXX"))
	};
	sessionDirectory.setAutoRemove(false);
	if (!sessionDirectory.isValid())
	{
		_error = QStringLiteral("Unable to create the timeshift cache");
		return false;
	}
	_sessionPath = sessionDirectory.path();
	return openFileSegment(_writeOffset);
}

bool TimeshiftBuffer::openFile(
	const QString& path,
	int pcrPid,
	int videoPid,
	int pmtPid,
	VideoCodec videoCodec)
{
	clear();
	_indexedFile.setFileName(path);
	if (!_indexedFile.open(QIODevice::ReadOnly))
	{
		_error = QStringLiteral("Unable to open %1: %2")
			.arg(path, _indexedFile.errorString());
		return false;
	}
	_externalFile = true;
	_storageMode = TimeshiftStorageMode::File;
	_pcrPid = pcrPid;
	_videoPid = videoPid;
	_videoCodec = videoCodec;
	_pmtPid = pmtPid;
	_indexedFileSize = static_cast<std::uint64_t>(_indexedFile.size());
	_fileSegments.push_back(FileSegment {
		.path = path,
		.offset = 0,
		.size = _indexedFileSize
	});
	_retainedBytes = _indexedFileSize;
	buildFileTimeMap();
	return true;
}

// Samples PCRs across the file: the first PCR after evenly spaced offsets
// and the last one in the file. Their differences give each sample's time;
// a difference the byte distance makes implausible (a PCR reset or a gap)
// is replaced by the file's typical byte rate, as when indexing re-anchors.
void TimeshiftBuffer::buildFileTimeMap()
{
	_fileTimeMap.clear();
	if (_pcrPid < 0 || _indexedFileSize < 2 * PacketSize)
	{
		return;
	}
	struct Sample
	{
		std::uint64_t offset {};
		std::uint64_t pcr {};
	};
	// Finds the first or last PCR of the PCR PID in a range of the file.
	const auto findPcr = [this](std::uint64_t begin, std::uint64_t end, bool last)
		-> std::optional<Sample>
	{
		constexpr std::uint64_t BlockBytes = 64ULL * 1024ULL;
		std::optional<Sample> found;
		for (auto blockStart = begin; blockStart < end; blockStart += BlockBytes)
		{
			// Reading one packet more lets a packet straddle two blocks.
			const auto blockEnd = std::min(end, blockStart + BlockBytes + PacketSize);
			if (!_indexedFile.seek(static_cast<qint64>(blockStart)))
			{
				return found;
			}
			const auto data = _indexedFile.read(static_cast<qint64>(blockEnd - blockStart));
			const auto *bytes = reinterpret_cast<const std::byte *>(data.constData());
			const auto size = static_cast<std::size_t>(data.size());
			const auto synchronised = [bytes, size](std::size_t at)
			{
				return at + PacketSize <= size && bytes[at] == std::byte {0x47}
					&& (at + 2 * PacketSize > size || bytes[at + PacketSize] == std::byte {0x47});
			};
			std::size_t at = 0;
			while (at + PacketSize <= size && at < BlockBytes)
			{
				if (!synchronised(at))
				{
					++at;
					continue;
				}
				if (packetPid(bytes + at) == _pcrPid)
				{
					if (const auto pcr = pcrTicks(bytes + at))
					{
						found = Sample {blockStart + at, *pcr};
						if (!last)
						{
							return found;
						}
					}
				}
				at += PacketSize;
			}
		}
		return found;
	};
	constexpr std::uint64_t SampleSpacingBytes = 8ULL * 1024ULL * 1024ULL;
	constexpr std::uint64_t MaximumSamples = 256;
	constexpr std::uint64_t ProbeBytes = 256ULL * 1024ULL;
	constexpr std::uint64_t TailBytes = 2ULL * 1024ULL * 1024ULL;
	const auto sampleCount = std::clamp<std::uint64_t>(
		_indexedFileSize / SampleSpacingBytes, 1, MaximumSamples);
	std::vector<Sample> samples;
	for (std::uint64_t index = 0; index < sampleCount; ++index)
	{
		const auto begin = _indexedFileSize / sampleCount * index;
		if (const auto sample = findPcr(begin, std::min(_indexedFileSize, begin + ProbeBytes), false))
		{
			if (samples.empty() || sample->offset > samples.back().offset)
			{
				samples.push_back(*sample);
			}
		}
	}
	const auto tailBegin = _indexedFileSize > TailBytes ? _indexedFileSize - TailBytes : 0;
	if (const auto sample = findPcr(tailBegin, _indexedFileSize, true);
		sample.has_value() && (samples.empty() || sample->offset > samples.back().offset))
	{
		samples.push_back(*sample);
	}
	if (samples.size() < 2)
	{
		return;
	}
	// Bytes per PCR tick of each step that looks like ordinary playback.
	std::vector<double> rates;
	for (std::size_t index = 1; index < samples.size(); ++index)
	{
		const auto forward = (samples[index].pcr + PcrWrapTicks - samples[index - 1].pcr)
			% PcrWrapTicks;
		if (forward > 0 && forward < PcrWrapTicks / 2)
		{
			rates.push_back(static_cast<double>(samples[index].offset - samples[index - 1].offset)
				/ static_cast<double>(forward));
		}
	}
	if (rates.empty())
	{
		return;
	}
	std::nth_element(rates.begin(), rates.begin() + static_cast<std::ptrdiff_t>(rates.size() / 2),
		rates.end());
	const auto typicalRate = rates[rates.size() / 2];
	if (typicalRate <= 0)
	{
		return;
	}
	std::uint64_t ticks = 0;
	_fileTimeMap.push_back({samples.front().offset, 0});
	for (std::size_t index = 1; index < samples.size(); ++index)
	{
		const auto bytes = samples[index].offset - samples[index - 1].offset;
		auto forward = (samples[index].pcr + PcrWrapTicks - samples[index - 1].pcr)
			% PcrWrapTicks;
		const auto rate = forward > 0
			? static_cast<double>(bytes) / static_cast<double>(forward) : 0.0;
		if (forward == 0 || forward >= PcrWrapTicks / 2
			|| rate < typicalRate / 4 || rate > typicalRate * 4)
		{
			forward = static_cast<std::uint64_t>(static_cast<double>(bytes) / typicalRate);
		}
		ticks += forward;
		_fileTimeMap.push_back({samples[index].offset,
			static_cast<std::int64_t>(ticks / 27000ULL)});
	}
}

std::int64_t TimeshiftBuffer::fileTimeForOffset(std::uint64_t offset) const
{
	if (_fileTimeMap.empty())
	{
		return 0;
	}
	const auto next = std::upper_bound(_fileTimeMap.begin(), _fileTimeMap.end(), offset,
		[](std::uint64_t value, const TimelinePoint& point) { return value < point.offset; });
	if (next == _fileTimeMap.begin())
	{
		return _fileTimeMap.front().milliseconds;
	}
	if (next == _fileTimeMap.end())
	{
		return _fileTimeMap.back().milliseconds;
	}
	const auto& previous = *std::prev(next);
	const auto fraction = static_cast<double>(offset - previous.offset)
		/ static_cast<double>(next->offset - previous.offset);
	return previous.milliseconds + static_cast<std::int64_t>(
		fraction * static_cast<double>(next->milliseconds - previous.milliseconds));
}

std::uint64_t TimeshiftBuffer::fileOffsetForTime(std::int64_t milliseconds) const
{
	if (_fileTimeMap.empty() || milliseconds <= _fileTimeMap.front().milliseconds)
	{
		return 0;
	}
	const auto next = std::upper_bound(_fileTimeMap.begin(), _fileTimeMap.end(), milliseconds,
		[](std::int64_t value, const TimelinePoint& point) { return value < point.milliseconds; });
	if (next == _fileTimeMap.end())
	{
		return _fileTimeMap.back().offset;
	}
	const auto& previous = *std::prev(next);
	const auto fraction = static_cast<double>(milliseconds - previous.milliseconds)
		/ static_cast<double>(std::max<std::int64_t>(1, next->milliseconds - previous.milliseconds));
	const auto offset = previous.offset + static_cast<std::uint64_t>(
		fraction * static_cast<double>(next->offset - previous.offset));
	return offset / PacketSize * PacketSize;
}

// Restarts the exact index at an offset, with the time the coarse map gives
// for it, so the window's times continue the file's timeline.
void TimeshiftBuffer::anchorFileIndex(std::uint64_t offset)
{
	_timeline.clear();
	_randomAccessPoints.clear();
	_patOffsets.clear();
	_pmtOffsets.clear();
	_scanPending.clear();
	_writeOffset = offset;
	_scanPendingOffset = offset;
	_indexStartOffset = offset;
	_hasPcr = false;
	_timelineTicks = static_cast<std::uint64_t>(std::max<std::int64_t>(0,
		fileTimeForOffset(offset))) * 27000ULL;
}

// The window holds a picture to start decoding from at or before the time,
// unless it starts with the file, where playback starts at its first picture.
bool TimeshiftBuffer::fileIndexCovers(std::int64_t milliseconds) const
{
	if (_timeline.empty() || _randomAccessPoints.empty())
	{
		return false;
	}
	const auto startsBefore = _indexStartOffset == 0
		|| (_timeline.front().milliseconds <= milliseconds
			&& _randomAccessPoints.front().milliseconds <= milliseconds);
	return startsBefore
		&& (_timeline.back().milliseconds >= milliseconds || indexingComplete());
}

bool TimeshiftBuffer::prepareFileSeek(std::int64_t milliseconds)
{
	if (!_externalFile)
	{
		return true;
	}
	milliseconds = std::clamp<std::int64_t>(milliseconds, 0,
		std::max<std::int64_t>(0, range().liveMilliseconds));
	if (fileIndexCovers(milliseconds))
	{
		return true;
	}
	// Ahead of the window by less than this, indexing on is quicker than a
	// new window and keeps what is indexed.
	constexpr std::int64_t ExtendMilliseconds = 30'000;
	// A new window starts this much earlier, so it holds a picture to start
	// decoding from and the programme tables before the time.
	constexpr std::int64_t LeadMilliseconds = 5'000;
	constexpr std::uint64_t MaximumSeekIndexBytes = 128ULL * 1024ULL * 1024ULL;
	constexpr std::size_t ChunkBytes = 1024U * 1024U;
	const auto extend = !_fileTimeMap.empty() && !_timeline.empty()
		&& _timeline.front().milliseconds <= milliseconds
		&& milliseconds - _timeline.back().milliseconds <= ExtendMilliseconds;
	if (!extend && !_fileTimeMap.empty())
	{
		anchorFileIndex(fileOffsetForTime(milliseconds - LeadMilliseconds));
	}
	const auto limit = _writeOffset + MaximumSeekIndexBytes;
	while (!fileIndexCovers(milliseconds) && !indexingComplete() && _writeOffset < limit)
	{
		if (!indexFile(ChunkBytes))
		{
			return false;
		}
	}
	return fileIndexCovers(milliseconds);
}

bool TimeshiftBuffer::indexFile(std::size_t maximumBytes)
{
	if (!_externalFile || indexingComplete())
	{
		return _externalFile;
	}
	if (!_indexedFile.seek(static_cast<qint64>(_writeOffset)))
	{
		_error = _indexedFile.errorString();
		return false;
	}
	const auto count = std::min<std::uint64_t>(
		maximumBytes,
		_indexedFileSize - _writeOffset);
	const auto data = _indexedFile.read(static_cast<qint64>(count));
	if (data.size() != static_cast<qint64>(count))
	{
		_error = QStringLiteral("Unable to read %1: %2")
			.arg(_indexedFile.fileName(), _indexedFile.errorString());
		return false;
	}
	const auto offset = _writeOffset;
	_writeOffset += count;
	scan(
		std::span {reinterpret_cast<const std::byte *>(data.constData()),
			static_cast<std::size_t>(data.size())},
		offset);
	return true;
}

bool TimeshiftBuffer::indexingComplete() const
{
	return _externalFile && _writeOffset >= _indexedFileSize;
}

bool TimeshiftBuffer::fileBacked() const
{
	return _externalFile;
}

void TimeshiftBuffer::clear()
{
	closeFileSegment();
	_memoryBlocks.clear();
	if (!_externalFile)
	{
		for (const auto& segment : _fileSegments)
		{
			QFile::remove(segment.path);
		}
	}
	_externalFile = false;
	_indexedFile.close();
	_indexedFileSize = 0;
	_indexStartOffset = 0;
	_fileTimeMap.clear();
	_fileSegments.clear();
	if (!_sessionPath.isEmpty())
	{
		QDir {_sessionPath}.removeRecursively();
	}
	_sessionPath.clear();
	_timeline.clear();
	_randomAccessPoints.clear();
	_patOffsets.clear();
	_pmtOffsets.clear();
	_scanPending.clear();
	_error.clear();
	_writeOffset = 0;
	_retainedBytes = 0;
	_scanPendingOffset = 0;
	_timelineTicks = 0;
	_lastRawPcrTicks = 0;
	_nextFileSegment = 0;
	_hasPcr = false;
	_memoryCapacity = {};
	_diskCapacity = {};
}

bool TimeshiftBuffer::append(std::span<const std::byte> data)
{
	if (_externalFile)
	{
		_error = QStringLiteral("A file opened for playback is read-only");
		return false;
	}
	if (data.empty())
	{
		return true;
	}
	const auto offset = _writeOffset;
	const auto appended = _storageMode == TimeshiftStorageMode::Memory
		? appendMemory(data)
		: appendFile(data);
	if (!appended)
	{
		return false;
	}
	_writeOffset += data.size();
	scan(data, offset);
	pruneTimeline();
	return true;
}

TimeshiftRange TimeshiftBuffer::range() const
{
	TimeshiftRange result {
		.retainedBytes = retainedBytes()
	};
	if (_externalFile && _fileTimeMap.size() >= 2)
	{
		// The whole file, whatever part of it is indexed exactly.
		result.earliestMilliseconds = 0;
		result.liveMilliseconds = std::max(_fileTimeMap.back().milliseconds,
			_timeline.empty() ? 0 : _timeline.back().milliseconds);
		result.available = result.liveMilliseconds > 0;
		return result;
	}
	if (_timeline.size() < 2)
	{
		return result;
	}
	result.earliestMilliseconds = _timeline.front().milliseconds;
	result.liveMilliseconds = _timeline.back().milliseconds;
	result.available = result.liveMilliseconds
		> result.earliestMilliseconds;
	return result;
}

std::optional<TimeshiftSeekPoint> TimeshiftBuffer::seekPoint(
	std::int64_t milliseconds) const
{
	const auto currentRange = range();
	if (!currentRange.available)
	{
		return std::nullopt;
	}
	const auto target = std::clamp(
		milliseconds,
		currentRange.earliestMilliseconds,
		currentRange.liveMilliseconds);
	const auto targetOffset = offsetForTime(target);
	std::uint64_t playbackOffset = targetOffset;
	const auto accessPoint = std::upper_bound(_randomAccessPoints.begin(),
		_randomAccessPoints.end(), targetOffset,
		[](auto offset, const TimelinePoint& point) { return offset < point.offset; });
	if (accessPoint != _randomAccessPoints.begin())
	{
		playbackOffset = std::prev(accessPoint)->offset;
	}
	const auto latestTableOffset = [playbackOffset](
		const std::deque<std::uint64_t>& offsets)
	{
		const auto next = std::upper_bound(offsets.begin(), offsets.end(), playbackOffset);
		return next == offsets.begin() ? std::optional<std::uint64_t> {}
			: std::optional<std::uint64_t> {*std::prev(next)};
	};
	if (const auto patOffset = latestTableOffset(_patOffsets))
	{
		playbackOffset = std::min(playbackOffset, *patOffset);
	}
	if (const auto pmtOffset = latestTableOffset(_pmtOffsets))
	{
		playbackOffset = std::min(playbackOffset, *pmtOffset);
	}
	playbackOffset = std::max(playbackOffset, startOffset());
	return TimeshiftSeekPoint {
		.offset = playbackOffset,
		.milliseconds = target
	};
}

std::uint64_t TimeshiftBuffer::offsetForTime(
	std::int64_t milliseconds) const
{
	if (_timeline.empty())
	{
		return startOffset();
	}
	const auto point = std::lower_bound(
		_timeline.begin(),
		_timeline.end(),
		milliseconds,
		[](const TimelinePoint& candidate, std::int64_t value)
		{
			return candidate.milliseconds < value;
		});
	if (point == _timeline.end())
	{
		return endOffset();
	}
	return point->offset;
}

std::int64_t TimeshiftBuffer::timeForOffset(std::uint64_t offset) const
{
	if (_timeline.empty())
	{
		return 0;
	}
	const auto point = std::lower_bound(
		_timeline.begin(),
		_timeline.end(),
		offset,
		[](const TimelinePoint& candidate, std::uint64_t value)
		{
			return candidate.offset < value;
		});
	return point == _timeline.end()
		? _timeline.back().milliseconds
		: point->milliseconds;
}

std::vector<std::byte> TimeshiftBuffer::read(
	std::uint64_t offset,
	std::uint64_t requestedEndOffset,
	std::size_t maximumBytes) const
{
	offset = std::max(offset, startOffset());
	const auto limitedEnd = std::min({
		requestedEndOffset,
		endOffset(),
		saturatingAdd(offset, maximumBytes)
	});
	if (offset >= limitedEnd)
	{
		return {};
	}
	if (_storageMode == TimeshiftStorageMode::File
		&& _currentFile.isOpen() && !_fileSegments.empty()
		&& limitedEnd > _fileSegments.back().offset)
	{
		if (!_currentFile.flush())
		{
			return {};
		}
	}
	std::vector<std::byte> result;
	result.reserve(static_cast<std::size_t>(limitedEnd - offset));
	if (_storageMode == TimeshiftStorageMode::Memory)
	{
		auto iterator = std::lower_bound(_memoryBlocks.begin(), _memoryBlocks.end(), offset,
			[](const MemoryBlock& block, auto position)
			{
				return block.offset + block.data.size() <= position;
			});
		for (; iterator != _memoryBlocks.end() && iterator->offset < limitedEnd; ++iterator)
		{
			const auto& block = *iterator;
			const auto blockEnd = block.offset + block.data.size();
			const auto begin = std::max(offset, block.offset) - block.offset;
			const auto end = std::min(limitedEnd, blockEnd) - block.offset;
			result.insert(
				result.end(),
				block.data.begin() + static_cast<std::ptrdiff_t>(begin),
				block.data.begin() + static_cast<std::ptrdiff_t>(end));
		}
		return result;
	}

	auto segmentIterator = std::lower_bound(_fileSegments.begin(), _fileSegments.end(), offset,
		[](const FileSegment& segment, auto position)
		{
			return segment.offset + segment.size <= position;
		});
	for (; segmentIterator != _fileSegments.end() && segmentIterator->offset < limitedEnd;
		++segmentIterator)
	{
		const auto& segment = *segmentIterator;
		const auto segmentEnd = segment.offset + segment.size;
		if (segmentEnd <= offset || segment.offset >= limitedEnd)
		{
			continue;
		}
		QFile file {segment.path};
		if (!file.open(QIODevice::ReadOnly))
		{
			return {};
		}
		const auto begin = std::max(offset, segment.offset) - segment.offset;
		const auto count = std::min(limitedEnd, segmentEnd)
			- segment.offset - begin;
		if (!file.seek(static_cast<qint64>(begin)))
		{
			return {};
		}
		const auto data = file.read(static_cast<qint64>(count));
		if (data.size() != static_cast<qint64>(count))
		{
			return {};
		}
		const auto *bytes = reinterpret_cast<const std::byte *>(data.constData());
		result.insert(result.end(), bytes, bytes + data.size());
	}
	return result;
}

std::unique_ptr<TimeshiftBuffer> TimeshiftBuffer::detachRange(
	std::uint64_t start,
	std::uint64_t end)
{
	if (_externalFile)
	{
		return nullptr;
	}
	closeFileSegment();
	auto detached = std::make_unique<TimeshiftBuffer>();
	detached->_storageMode = _storageMode;
	detached->_writeOffset = std::min(end, _writeOffset);
	const auto overlaps = [start, end](std::uint64_t offset, std::uint64_t size)
	{
		return offset + size > start && offset < end;
	};
	std::deque<MemoryBlock> keptBlocks;
	for (auto& block : _memoryBlocks)
	{
		(overlaps(block.offset, block.data.size()) ? detached->_memoryBlocks : keptBlocks)
			.push_back(std::move(block));
	}
	_memoryBlocks = std::move(keptBlocks);
	std::deque<FileSegment> keptSegments;
	for (auto& segment : _fileSegments)
	{
		(overlaps(segment.offset, segment.size) ? detached->_fileSegments : keptSegments)
			.push_back(std::move(segment));
	}
	_fileSegments = std::move(keptSegments);
	// The detached segments stay in this session's directory, which the
	// detached buffer now removes; the new session uses a new directory.
	detached->_sessionPath = std::exchange(_sessionPath, {});
	return detached;
}

std::uint64_t TimeshiftBuffer::startOffset() const
{
	if (_externalFile)
	{
		return _indexStartOffset;
	}
	if (_storageMode == TimeshiftStorageMode::Memory)
	{
		return _memoryBlocks.empty()
			? _writeOffset
			: _memoryBlocks.front().offset;
	}
	return _fileSegments.empty()
		? _writeOffset
		: _fileSegments.front().offset;
}

std::uint64_t TimeshiftBuffer::endOffset() const
{
	return _writeOffset;
}

QString TimeshiftBuffer::error() const
{
	return _error;
}

bool TimeshiftBuffer::appendMemory(std::span<const std::byte> data)
{
	if (data.size() > _configuration.maximumMemoryBytes)
	{
		_error = QStringLiteral("A timeshift block exceeds the maximum cache size");
		return false;
	}
	if (!enforceStorageLimit(data.size()))
	{
		return false;
	}
	MemoryBlock block {
		.offset = _writeOffset,
		.data = std::vector<std::byte> {data.begin(), data.end()}
	};
	_memoryBlocks.push_back(std::move(block));
	_retainedBytes += data.size();
	return true;
}

bool TimeshiftBuffer::appendFile(std::span<const std::byte> data)
{
	if (data.size() > _configuration.maximumFileBytes)
	{
		_error = QStringLiteral("A timeshift block exceeds the maximum cache size");
		return false;
	}
	if (!enforceStorageLimit(data.size()))
	{
		return false;
	}
	std::size_t consumed = 0;
	while (consumed < data.size())
	{
		if (!_currentFile.isOpen()
			&& !openFileSegment(_writeOffset + consumed))
		{
			return false;
		}
		auto& segment = _fileSegments.back();
		const auto available = FileSegmentSize - segment.size;
		const auto count = std::min<std::uint64_t>(
			available,
			data.size() - consumed);
		const auto written = _currentFile.write(
			reinterpret_cast<const char *>(data.data() + consumed),
			static_cast<qint64>(count));
		if (written != static_cast<qint64>(count))
		{
			_error = QStringLiteral("Unable to write the timeshift cache");
			return false;
		}
		segment.size += count;
		_retainedBytes += count;
		consumed += static_cast<std::size_t>(count);
		if (segment.size == FileSegmentSize)
		{
			closeFileSegment();
		}
	}
	return true;
}

bool TimeshiftBuffer::openFileSegment(std::uint64_t offset)
{
	if (_sessionPath.isEmpty())
	{
		return false;
	}
	const auto path = QDir {_sessionPath}.filePath(
		QStringLiteral("segment-%1.ts").arg(_nextFileSegment++, 8, 10, QLatin1Char {'0'}));
	_currentFile.setFileName(path);
	if (!_currentFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		_error = QStringLiteral("Unable to open the timeshift cache");
		return false;
	}
	_fileSegments.push_back(FileSegment {
		.path = path,
		.offset = offset,
		.size = 0
	});
	return true;
}

void TimeshiftBuffer::closeFileSegment()
{
	if (_currentFile.isOpen())
	{
		_currentFile.flush();
		_currentFile.close();
	}
}

void TimeshiftBuffer::removeOldestStorage()
{
	if (_storageMode == TimeshiftStorageMode::Memory)
	{
		if (!_memoryBlocks.empty())
		{
			_retainedBytes -= _memoryBlocks.front().data.size();
			_memoryBlocks.pop_front();
		}
		return;
	}
	if (_fileSegments.empty())
	{
		return;
	}
	if (_fileSegments.size() == 1 && _currentFile.isOpen())
	{
		closeFileSegment();
	}
	QFile::remove(_fileSegments.front().path);
	_retainedBytes -= _fileSegments.front().size;
	_fileSegments.pop_front();
}

bool TimeshiftBuffer::enforceStorageLimit(std::uint64_t incomingBytes)
{
	const auto memory = _storageMode == TimeshiftStorageMode::Memory;
	const auto maximumBytes = memory
		? _configuration.maximumMemoryBytes
		: _configuration.maximumFileBytes;
	auto evictedForSystemCapacity = false;
	// One loop decides both eviction and failure, so a capacity sample taken
	// during the loop is always acted upon before the block is accepted.
	while (true)
	{
		const auto exceedsMaximum =
			saturatingAdd(retainedBytes(), incomingBytes) > maximumBytes;
		const auto exceedsSystem = !exceedsMaximum
			&& (memory ? availableMemory() : availableDisk()) < incomingBytes;
		if (!exceedsMaximum && !exceedsSystem)
		{
			break;
		}
		if (memory ? _memoryBlocks.empty() : _fileSegments.empty())
		{
			_error = memory
				? QStringLiteral("The configured system-memory reserve was reached")
				: QStringLiteral("The configured free-disk reserve was reached");
			return false;
		}
		removeOldestStorage();
		evictedForSystemCapacity = evictedForSystemCapacity || exceedsSystem;
	}
#ifdef __GLIBC__
	const auto now = std::chrono::steady_clock::now();
	if (memory && evictedForSystemCapacity
		&& now - _lastMemoryTrim >= CapacitySampleInterval)
	{
		// Small freed blocks normally stay in the allocator's arena, so the
		// next system sample would still report low memory and trigger
		// further evictions. Return freed pages before that sample is taken.
		malloc_trim(0);
		_lastMemoryTrim = now;
	}
#else
	Q_UNUSED(evictedForSystemCapacity)
#endif
	return true;
}

void TimeshiftBuffer::scan(
	std::span<const std::byte> data,
	std::uint64_t offset)
{
	if (_scanPending.empty())
	{
		_scanPendingOffset = offset;
	}
	_scanPending.insert(_scanPending.end(), data.begin(), data.end());
	std::size_t consumed = 0;
	while (_scanPending.size() - consumed >= PacketSize)
	{
		// A packet starts with a sync byte, and so does the next one when
		// it is already here; a lone 0x47 inside payload is not a packet.
		if (_scanPending[consumed] != std::byte {0x47}
			|| (consumed + PacketSize < _scanPending.size()
				&& _scanPending[consumed + PacketSize] != std::byte {0x47}))
		{
			++consumed;
			continue;
		}
		scanPacket(
			_scanPending.data() + consumed,
			_scanPendingOffset + consumed);
		consumed += PacketSize;
	}
	if (consumed > 0)
	{
		_scanPending.erase(
			_scanPending.begin(),
			_scanPending.begin() + static_cast<std::ptrdiff_t>(consumed));
		_scanPendingOffset += consumed;
	}
}

void TimeshiftBuffer::scanPacket(
	const std::byte *packet,
	std::uint64_t offset)
{
	const auto pid = packetPid(packet);
	const auto payloadStart = (std::to_integer<unsigned int>(packet[1]) & 0x40U)
		!= 0;
	if (payloadStart && pid == 0)
	{
		_patOffsets.push_back(offset);
	}
	if (payloadStart && pid == _pmtPid)
	{
		_pmtOffsets.push_back(offset);
	}
	if (pid == _videoPid
		&& isVideoRandomAccess(reinterpret_cast<const std::uint8_t *>(packet), _videoCodec))
	{
		// Before the first PCR, the time the timeline starts from: zero, or
		// where a file's index window was anchored.
		const auto milliseconds = _timeline.empty()
			? static_cast<std::int64_t>(_timelineTicks / 27000ULL)
			: _timeline.back().milliseconds;
		_randomAccessPoints.push_back({offset, milliseconds});
	}
	if (pid != _pcrPid)
	{
		return;
	}
	const auto rawPcr = pcrTicks(packet);
	if (!rawPcr.has_value())
	{
		return;
	}
	// The timeline accumulates the time between consecutive PCRs, so it
	// keeps advancing through the 33-bit wrap and through discontinuities:
	// a broadcaster reset, a joined recording, a false sync byte. Such a
	// jump, backwards or implausibly far forwards, or one the stream marks
	// as a discontinuity, only re-anchors the clock to the new PCR.
	if (_hasPcr)
	{
		const auto forward = (*rawPcr + PcrWrapTicks - _lastRawPcrTicks) % PcrWrapTicks;
		const auto discontinuity =
			(std::to_integer<unsigned int>(packet[5]) & 0x80U) != 0;
		if (!discontinuity && forward <= MaximumPcrStepTicks)
		{
			_timelineTicks += forward;
		}
	}
	_hasPcr = true;
	_lastRawPcrTicks = *rawPcr;
	const auto milliseconds = static_cast<std::int64_t>(_timelineTicks / 27000ULL);
	if (!_timeline.empty()
		&& milliseconds <= _timeline.back().milliseconds)
	{
		return;
	}
	if (_timeline.empty()
		|| milliseconds - _timeline.back().milliseconds >= 100)
	{
		_timeline.push_back(TimelinePoint {
			.offset = offset,
			.milliseconds = milliseconds
		});
	}
}

void TimeshiftBuffer::pruneTimeline()
{
	const auto retainedStart = startOffset();
	const auto prunePoints = [retainedStart](auto& points)
	{
		while (!points.empty() && points.front().offset < retainedStart)
		{
			points.pop_front();
		}
	};
	prunePoints(_timeline);
	prunePoints(_randomAccessPoints);
	const auto pruneOffsets = [retainedStart](auto& offsets)
	{
		while (!offsets.empty() && offsets.front() < retainedStart)
		{
			offsets.pop_front();
		}
	};
	pruneOffsets(_patOffsets);
	pruneOffsets(_pmtOffsets);
}

std::uint64_t TimeshiftBuffer::retainedBytes() const
{
	return _retainedBytes;
}

std::uint64_t TimeshiftBuffer::availableMemory() const
{
	return estimatedAvailable(
		_memoryCapacity,
		_configuration.memoryReserveBytes,
		&TimeshiftBuffer::sampleMemory);
}

std::uint64_t TimeshiftBuffer::availableDisk() const
{
	return estimatedAvailable(
		_diskCapacity,
		_configuration.diskReserveBytes,
		&TimeshiftBuffer::sampleDisk);
}

std::uint64_t TimeshiftBuffer::estimatedAvailable(
	CapacityEstimate& estimate,
	std::uint64_t reserveBytes,
	std::optional<std::uint64_t> (*sample)(const TimeshiftBuffer&)) const
{
	const auto now = std::chrono::steady_clock::now();
	if (!estimate.sampled || now - estimate.sampledAt >= CapacitySampleInterval)
	{
		estimate.sampledBytes = sample(*this);
		estimate.retainedBytesAtSample = retainedBytes();
		estimate.sampledAt = now;
		estimate.sampled = true;
	}
	if (!estimate.sampledBytes.has_value())
	{
		// The system value is unavailable; only the configured maximum size
		// bounds the cache.
		return std::numeric_limits<std::uint64_t>::max();
	}
	// Growth since the sample consumed capacity; evictions released it.
	const auto retained = retainedBytes();
	auto available = *estimate.sampledBytes;
	if (retained > estimate.retainedBytesAtSample)
	{
		const auto consumed = retained - estimate.retainedBytesAtSample;
		available = available > consumed ? available - consumed : 0;
	}
	else
	{
		available = saturatingAdd(
			available, estimate.retainedBytesAtSample - retained);
	}
	return available > reserveBytes ? available - reserveBytes : 0;
}

std::optional<std::uint64_t> TimeshiftBuffer::sampleMemory(
	const TimeshiftBuffer& buffer)
{
	return buffer._configuration.availableMemoryProbe
		? buffer._configuration.availableMemoryProbe()
		: SystemMemoryInfo::availableBytes();
}

std::optional<std::uint64_t> TimeshiftBuffer::sampleDisk(
	const TimeshiftBuffer& buffer)
{
	if (buffer._configuration.availableDiskProbe)
	{
		return buffer._configuration.availableDiskProbe();
	}
	QStorageInfo storage {buffer._sessionPath.isEmpty()
		? buffer._configuration.storagePath
		: buffer._sessionPath};
	storage.refresh();
	if (!storage.isValid() || storage.bytesAvailable() < 0)
	{
		return std::nullopt;
	}
	return static_cast<std::uint64_t>(storage.bytesAvailable());
}

std::optional<std::uint64_t> TimeshiftBuffer::pcrTicks(
	const std::byte *packet) const
{
	const auto adaptationControl =
		(std::to_integer<unsigned int>(packet[3]) >> 4U) & 0x03U;
	if (adaptationControl != 2 && adaptationControl != 3)
	{
		return std::nullopt;
	}
	const auto adaptationLength = std::to_integer<unsigned int>(packet[4]);
	if (adaptationLength < 7
		|| (std::to_integer<unsigned int>(packet[5]) & 0x10U) == 0)
	{
		return std::nullopt;
	}
	const auto byte = [packet](std::size_t index)
	{
		return std::to_integer<std::uint64_t>(packet[index]);
	};
	const auto base =
		(byte(6) << 25U)
		| (byte(7) << 17U)
		| (byte(8) << 9U)
		| (byte(9) << 1U)
		| (byte(10) >> 7U);
	const auto extension = ((byte(10) & 0x01U) << 8U) | byte(11);
	return base * 300ULL + extension;
}

int TimeshiftBuffer::packetPid(const std::byte *packet) const
{
	return static_cast<int>(
		((std::to_integer<unsigned int>(packet[1]) & 0x1fU) << 8U)
		| std::to_integer<unsigned int>(packet[2]));
}
