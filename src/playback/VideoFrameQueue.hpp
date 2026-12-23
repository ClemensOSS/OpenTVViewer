#pragma once

#include "PlaybackTimeline.hpp"

#include <QImage>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <iterator>
#include <memory>
#include <mutex>
#include <stop_token>

struct AVFrame;

class VideoFrameQueue final
{
public:
	struct Frame
	{
		QImage image;
		qreal displayAspectRatio {};
		std::chrono::steady_clock::time_point target;
		std::shared_ptr<std::atomic_bool> sessionActive;
		std::shared_ptr<std::atomic_bool> presentationActive;
		std::shared_ptr<AVFrame> nativeFrame;
		qsizetype nativeBytes {};
		std::shared_ptr<PlaybackTimeline> timeline;
		std::int64_t timestamp {};

		bool due(std::chrono::steady_clock::time_point now) const
		{
			return timeline ? timeline->position(now).value_or(timestamp - 1) >= timestamp
				: target <= now;
		}

		qsizetype bytes() const
		{
			return nativeFrame ? nativeBytes : image.sizeInBytes();
		}

		bool active() const
		{
			return sessionActive && *sessionActive
				&& presentationActive && *presentationActive;
		}
	};

	bool appendWait(Frame frame, std::stop_token stop)
	{
		constexpr qsizetype maximumBytes = 1536 * 1024 * 1024;
		if (frame.bytes() > maximumBytes)
		{
			return false;
		}
		std::unique_lock lock {_mutex};
		if (!_available.wait(lock, stop, [&]()
			{
				removeCancelled();
				return !frame.active() || (_frames.size() < 64
					&& _bytes + frame.bytes() <= maximumBytes);
			}) || stop.stop_requested() || !frame.active())
		{
			return false;
		}
		lock.unlock();
		append(std::move(frame));
		return true;
	}

	void append(Frame frame,
		std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now())
	{
		// Destroy retired frames on the producer, after releasing the queue lock.
		std::deque<Frame> retired;
		const std::scoped_lock lock {_mutex};
		retired.swap(_retiredFrames);
		removeCancelled();
		// Cover the 700 ms startup lead at UHD 60 fps, including the larger
		// BGRA fallback (43 frames at about 32 MiB each). This is a ceiling,
		// not a reservation; native YUV frames consume less memory.
		constexpr qsizetype maximumBytes = 1536 * 1024 * 1024;
		if (!frame.active() || frame.bytes() > maximumBytes)
		{
			return;
		}
		_bytes += frame.bytes();
		const auto position = std::upper_bound(_frames.begin(), _frames.end(),
			frame, [](const Frame& pending, const Frame& entry)
			{
				return pending.timeline && pending.timeline == entry.timeline
					? pending.timestamp < entry.timestamp : pending.target < entry.target;
			});
		_frames.insert(position, std::move(frame));
		while (_frames.size() > 64 || _bytes > maximumBytes)
		{
			auto discard = _frames.begin();
			if (_frames.size() < 2 || _frames[1].target > now)
			{
				// Keep the next deadline and thin the densest part of the future
				// timeline. Evicting the oldest future frame can starve presentation.
				discard = std::prev(_frames.end());
				if (_frames.size() > 2)
				{
					auto smallestGap = std::chrono::steady_clock::duration::max();
					for (auto candidate = std::next(_frames.begin());
						std::next(candidate) != _frames.end(); ++candidate)
					{
						const auto gap = std::next(candidate)->target
							- std::prev(candidate)->target;
						if (gap < smallestGap)
						{
							smallestGap = gap;
							discard = candidate;
						}
					}
				}
			}
			_bytes -= discard->bytes();
			_frames.erase(discard);
		}
	}

	Frame takeDue(std::chrono::steady_clock::time_point now)
	{
		const std::unique_lock lock {_mutex, std::try_to_lock};
		if (!lock.owns_lock())
		{
			return {};
		}
		removeCancelled();
		Frame latest;
		while (!_frames.empty() && _frames.front().due(now))
		{
			_bytes -= _frames.front().bytes();
			if (latest.nativeFrame || !latest.image.isNull())
			{
				_retiredFrames.push_back(std::move(latest));
			}
			latest = std::move(_frames.front());
			_frames.pop_front();
		}
		if (latest.nativeFrame || !latest.image.isNull())
		{
			_lastTakenTimestamp = latest.timestamp;
		}
		removeStale(now);
		_available.notify_all();
		return latest;
	}

	// Frames queued before the source timestamps jumped backwards sort after
	// the new ones and would never become due, permanently occupying queue
	// slots. No frame can legitimately lead presentation by this much.
	void removeStale(std::chrono::steady_clock::time_point now)
	{
		constexpr std::int64_t StaleLeadMicroseconds = 10'000'000;
		while (!_frames.empty() && _frames.back().timeline)
		{
			const auto position = _frames.back().timeline->position(now);
			if (!position || _frames.back().timestamp - *position <= StaleLeadMicroseconds)
			{
				break;
			}
			_bytes -= _frames.back().bytes();
			_retiredFrames.push_back(std::move(_frames.back()));
			_frames.pop_back();
		}
	}

	void clear()
	{
		std::deque<Frame> frames;
		std::deque<Frame> retired;
		const std::scoped_lock lock {_mutex};
		frames.swap(_frames);
		retired.swap(_retiredFrames);
		_bytes = 0;
		_available.notify_all();
	}

	void delaySession(const std::shared_ptr<std::atomic_bool>& session,
		std::chrono::steady_clock::duration delay)
	{
		const std::scoped_lock lock {_mutex};
		removeCancelled();
		for (auto& frame : _frames)
		{
			if (frame.sessionActive == session)
			{
				frame.target += delay;
			}
		}
		std::stable_sort(_frames.begin(), _frames.end(),
			[](const Frame& left, const Frame& right) { return left.target < right.target; });
	}

	qsizetype bufferedBytes() const
	{
		const std::scoped_lock lock {_mutex};
		return _bytes;
	}

	void recordRenderedFrame()
	{
		++_renderedFrames;
	}

	void resetRenderedFrames()
	{
		_renderedFrames = 0;
	}

	// Media timestamp of the most recent frame taken for presentation.
	std::int64_t lastTakenTimestamp() const
	{
		return _lastTakenTimestamp.load();
	}

	std::uint64_t renderedFrames() const
	{
		return _renderedFrames.load();
	}

	bool gpuAvailable() const
	{
		return _gpuAvailable.load();
	}
	void setGpuAvailable(bool available)
	{
		_gpuAvailable = available;
	}
	bool hardwareImportAvailable() const
	{
		return _hardwareImportAvailable.load();
	}
	void disableHardwareImport()
	{
		_hardwareImportAvailable = false;
	}
	bool hardwareImported() const
	{
		return _hardwareImported.load();
	}
	void setHardwareImported(bool imported)
	{
		_hardwareImported = imported;
	}

private:
	void removeCancelled()
	{
		for (auto iterator = _frames.begin(); iterator != _frames.end();)
		{
			if (!iterator->active())
			{
				_bytes -= iterator->bytes();
				_retiredFrames.push_back(std::move(*iterator));
				iterator = _frames.erase(iterator);
			}
			else
			{
				++iterator;
			}
		}
	}

	mutable std::mutex _mutex;
	std::condition_variable_any _available;
	std::deque<Frame> _frames;
	std::deque<Frame> _retiredFrames;
	qsizetype _bytes {};
	std::atomic<std::uint64_t> _renderedFrames {};
	std::atomic<std::int64_t> _lastTakenTimestamp {};
	std::atomic_bool _gpuAvailable {};
	std::atomic_bool _hardwareImportAvailable {true};
	std::atomic_bool _hardwareImported {};
};
