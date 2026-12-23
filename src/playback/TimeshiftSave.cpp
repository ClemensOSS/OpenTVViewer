#include "TimeshiftSave.hpp"

#include "RecordingManager.hpp"

#include <QCoreApplication>
#include <QLoggingCategory>

#include <chrono>
#include <limits>
#include <thread>
#include <utility>

// Save messages share the playback controller's category.
Q_LOGGING_CATEGORY(timeshiftSaveLog, "opentv.playback.controller", QtWarningMsg)

namespace
{
	// The messages keep the translation context they had in the controller.
	[[nodiscard]] QString tr(const char *text)
	{
		return QCoreApplication::translate("PlaybackController", text);
	}
}

std::variant<std::unique_ptr<TimeshiftSave>, QString> TimeshiftSave::start(
	const TimeshiftBuffer& cache,
	qint64 startMilliseconds,
	qint64 endMilliseconds,
	const QString& path)
{
	const auto range = cache.range();
	if (!range.available)
	{
		return tr("The timeshift cache is not available");
	}
	const auto point = cache.seekPoint(startMilliseconds);
	const auto endOffset = endMilliseconds >= range.liveMilliseconds
		? cache.endOffset()
		: cache.offsetForTime(endMilliseconds);
	if (!point.has_value() || endOffset <= point->offset)
	{
		return tr("The selected range is empty");
	}
	auto writer = createRecordingWriter(path);
	if (!writer->open(path))
	{
		return writer->error();
	}
	qCInfo(timeshiftSaveLog).noquote()
		<< "Saving timeshift" << startMilliseconds << "to" << endMilliseconds << "ms,"
		<< (endOffset - point->offset) << "bytes, to" << path;
	return std::unique_ptr<TimeshiftSave> {
		new TimeshiftSave(std::move(writer), point->offset, endOffset)};
}

TimeshiftSave::TimeshiftSave(std::unique_ptr<RecordingWriter> writer,
	std::uint64_t startOffset, std::uint64_t endOffset)
	: _writer(std::move(writer)),
	  _startOffset(startOffset),
	  _readOffset(startOffset),
	  _endOffset(endOffset)
{
}

TimeshiftSave::Progress TimeshiftSave::advance(const TimeshiftBuffer& cache, bool drain)
{
	const auto& source = _detachedSource ? *_detachedSource : cache;
	QString error;
	std::uint64_t budget = drain ? std::numeric_limits<std::uint64_t>::max() : TickBudgetBytes;
	while (error.isEmpty() && _readOffset < _endOffset && budget > 0)
	{
		if (_writer->failed())
		{
			break;
		}
		if (_writer->queuedBytes() > MaximumQueuedBytes)
		{
			if (!drain)
			{
				break;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds {5});
			continue;
		}
		if (_readOffset < source.startOffset())
		{
			error = tr("Part of the selected range was removed from the timeshift cache");
			break;
		}
		auto data = source.read(_readOffset, _endOffset, ReadChunkBytes);
		if (data.empty())
		{
			error = tr("Unable to read the timeshift cache");
			break;
		}
		_readOffset += data.size();
		budget = data.size() >= budget ? 0 : budget - data.size();
		_writer->write(std::move(data));
	}
	if (error.isEmpty() && _writer->failed())
	{
		error = _writer->error();
	}
	const auto copied = _readOffset >= _endOffset;
	if (error.isEmpty() && !(copied && (drain || _writer->queuedBytes() == 0)))
	{
		return Progress {
			.finished = false,
			.share = static_cast<double>(_readOffset - _startOffset)
				/ static_cast<double>(_endOffset - _startOffset),
			.written = false,
			.error = {},
			.bytes = 0
		};
	}
	const auto written = _writer->finish() && error.isEmpty();
	if (!written)
	{
		if (error.isEmpty())
		{
			error = _writer->error();
		}
		_writer->discard();
	}
	_detachedSource.reset();
	qCInfo(timeshiftSaveLog).noquote()
		<< "Timeshift save finished:" << _writer->path() << _writer->writtenBytes() << "bytes" << error;
	return Progress {
		.finished = true,
		.share = 1.0,
		.written = written,
		.error = error,
		.bytes = _writer->writtenBytes()
	};
}

bool TimeshiftSave::detachFrom(TimeshiftBuffer& cache)
{
	if (!_detachedSource)
	{
		_detachedSource = cache.detachRange(_readOffset, _endOffset);
	}
	return _detachedSource != nullptr;
}

void TimeshiftSave::cancel()
{
	_writer->discard();
	_detachedSource.reset();
}

QString TimeshiftSave::path() const
{
	return _writer->path();
}

std::uint64_t TimeshiftSave::bytes() const
{
	return _writer->writtenBytes();
}
