#pragma once

#include <QByteArray>
#include <QIODevice>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <utility>

class PcmAudioDevice final : public QIODevice
{
public:
	explicit PcmAudioDevice(QObject *parent = nullptr)
		: QIODevice(parent)
	{
		open(QIODevice::ReadOnly | QIODevice::Unbuffered);
	}

	// Appends PCM and returns the number of oldest bytes dropped to stay
	// within the bounded queue. Callers must account for dropped audio in
	// the timestamp of the queue's first sample.
	qint64 append(QByteArray data)
	{
		if (data.isEmpty())
		{
			return 0;
		}
		qint64 dropped = 0;
		{
			const std::scoped_lock lock {_mutex};
			_chunks.push_back(std::move(data));
			_bufferedBytes += _chunks.back().size();
			while (_bufferedBytes > MaximumBufferedBytes
				&& !_chunks.empty())
			{
				const auto removed = _chunks.front().size() - _chunkOffset;
				_bufferedBytes -= removed;
				dropped += removed;
				_droppedBytes += removed;
				_chunks.pop_front();
				_chunkOffset = 0;
			}
		}
		emit readyRead();
		return dropped;
	}

	// All bytes ever dropped by append(), for an output that is already
	// playing and must move its clock past them.
	[[nodiscard]] qint64 droppedBytes() const
	{
		const std::scoped_lock lock {_mutex};
		return _droppedBytes;
	}

	void clear()
	{
		const std::scoped_lock lock {_mutex};
		_chunks.clear();
		_chunkOffset = 0;
		_bufferedBytes = 0;
	}

	void discard(qint64 bytes)
	{
		const std::scoped_lock lock {_mutex};
		while (bytes > 0 && !_chunks.empty())
		{
			const auto available =
				_chunks.front().size() - _chunkOffset;
			const auto count = std::min(
				bytes,
				static_cast<qint64>(available));
			_chunkOffset += count;
			_bufferedBytes -= count;
			bytes -= count;
			if (_chunkOffset == _chunks.front().size())
			{
				_chunks.pop_front();
				_chunkOffset = 0;
			}
		}
	}

	[[nodiscard]] qint64 bytesAvailable() const override
	{
		const std::scoped_lock lock {_mutex};
		return _bufferedBytes + QIODevice::bytesAvailable();
	}

	[[nodiscard]] qint64 bufferedBytes() const
	{
		const std::scoped_lock lock {_mutex};
		return _bufferedBytes;
	}

	[[nodiscard]] bool isSequential() const override
	{
		return true;
	}

	bool seek(qint64 position) override
	{
		if (position != 0)
		{
			return false;
		}
		clear();
		return true;
	}

protected:
	qint64 readData(char *destination, qint64 maximum) override
	{
		const std::scoped_lock lock {_mutex};
		qint64 copied = 0;
		while (copied < maximum && !_chunks.empty())
		{
			const auto& chunk = _chunks.front();
			const auto available = chunk.size() - _chunkOffset;
			const auto count = std::min(
				maximum - copied,
				static_cast<qint64>(available));
			std::memcpy(
				destination + copied,
				chunk.constData() + _chunkOffset,
				static_cast<std::size_t>(count));
			copied += count;
			_chunkOffset += count;
			_bufferedBytes -= count;
			if (_chunkOffset == chunk.size())
			{
				_chunks.pop_front();
				_chunkOffset = 0;
			}
		}
		return copied;
	}

	qint64 writeData(const char *, qint64) override
	{
		return -1;
	}

private:
	static constexpr qint64 MaximumBufferedBytes =
		48000 * 2 * static_cast<qint64>(sizeof(std::int16_t)) * 3;

	mutable std::mutex _mutex;
	std::deque<QByteArray> _chunks;
	qint64 _chunkOffset {};
	qint64 _bufferedBytes {};
	qint64 _droppedBytes {};
};
