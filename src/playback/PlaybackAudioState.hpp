#pragma once

#include "PlaybackTimeline.hpp"

#include <QByteArray>
#include <QIODevice>
#include <QThread>
#include <algorithm>
#include <functional>
#include <memory>
#include <optional>

// All methods run on the output object's thread. The decoder only produces PCM.
class PlaybackAudioState final
{
public:
	PlaybackAudioState(QObject& owner, std::shared_ptr<PlaybackTimeline> timeline,
		qint64 bytesPerSecond)
		: _owner(owner), _timeline(std::move(timeline)), _bytesPerSecond(bytesPerSecond)
	{
	}
	PlaybackAudioState(const PlaybackAudioState&) = delete;
	PlaybackAudioState& operator=(const PlaybackAudioState&) = delete;

	std::optional<std::uint64_t> requestStart()
	{
		assertThread();
		if (_startPending || _output)
		{
			return std::nullopt;
		}
		_startPending = true;
		return ++_revision;
	}

	bool acceptsStart(std::uint64_t revision) const
	{
		assertThread();
		return _startPending && !_output && revision == _revision;
	}

	void retryStart()
	{
		assertThread();
		_startPending = false;
	}

	void started(QIODevice* output, std::optional<std::int64_t> timestamp)
	{
		assertThread();
		_output = output;
		_timestamp = timestamp;
		_writtenBytes = 0;
		_startPending = false;
		_droppedBaseline.reset();
	}

	// droppedBytes: the PCM queue's running total of audio it dropped. Audio
	// dropped while the output plays never reaches it, so the stream skips
	// ahead by that much; the clock origin moves with it.
	void write(QIODevice& pcm, qint64 capacity, qint64 droppedBytes = 0)
	{
		assertThread();
		if (_output)
		{
			if (!_droppedBaseline)
			{
				_droppedBaseline = droppedBytes;
			}
			else if (droppedBytes > *_droppedBaseline)
			{
				if (_timestamp)
				{
					*_timestamp += (droppedBytes - *_droppedBaseline) * 1'000'000 / _bytesPerSecond;
				}
				_droppedBaseline = droppedBytes;
			}
		}
		while (_output && capacity > 0)
		{
			if (_pending.isEmpty())
			{
				_pending = pcm.read(std::min<qint64>(capacity, 32 * 1024));
				if (_pending.isEmpty())
				{
					break;
				}
			}
			const auto written = _output->write(_pending.constData(),
				std::min<qint64>(capacity, _pending.size()));
			if (written <= 0)
			{
				break;
			}
			_pending.remove(0, written);
			_writtenBytes += written;
			capacity -= written;
		}
	}

	// Diagnostics: the clock origin and the duration written to the output.
	[[nodiscard]] std::optional<std::int64_t> origin() const
	{
		return _timestamp;
	}

	[[nodiscard]] std::int64_t writtenMicroseconds() const
	{
		return _writtenBytes * 1'000'000 / _bytesPerSecond;
	}

	void updateClock(qint64 processedMicroseconds)
	{
		assertThread();
		if (_output && _timestamp)
		{
			const auto submitted = _writtenBytes * 1'000'000 / _bytesPerSecond;
			const auto processed = std::clamp<qint64>(processedMicroseconds, 0, submitted);
			_timeline->updateAudio(*_timestamp + processed, *_timestamp + submitted);
		}
	}

	void reset(const std::function<void()>& resetDevice)
	{
		assertThread();
		++_revision;
		_startPending = false;
		_output = nullptr;
		_pending.clear();
		_writtenBytes = 0;
		_timestamp.reset();
		resetDevice();
		// The old writer and device are gone before the timeline loses its owner.
		_timeline->releaseAudio();
	}

private:
	void assertThread() const
	{
		Q_ASSERT(QThread::currentThread() == _owner.thread());
	}

	QObject& _owner;
	std::shared_ptr<PlaybackTimeline> _timeline;
	qint64 _bytesPerSecond;
	QIODevice* _output {};
	QByteArray _pending;
	qint64 _writtenBytes {};
	std::optional<std::int64_t> _timestamp;
	std::optional<qint64> _droppedBaseline;
	std::uint64_t _revision {};
	bool _startPending {};
};
