#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <span>
#include <vector>

class TransportStreamInbox final
{
public:
	explicit TransportStreamInbox(std::size_t maximumBytes = 16 * 1024 * 1024)
		: _maximumBytes(maximumBytes)
	{
	}

	// True transfers responsibility for scheduling a drain to the producer.
	bool append(std::span<const std::byte> data)
	{
		const std::scoped_lock lock {_mutex};
		if (_failed || data.empty())
		{
			return false;
		}
		if (data.size() > _maximumBytes - _bufferedBytes)
		{
			_failed = true;
			_chunks.clear();
			_bufferedBytes = 0;
		}
		else
		{
			_chunks.emplace_back(data.begin(), data.end());
			_bufferedBytes += data.size();
		}
		const auto schedule = !_scheduled;
		_scheduled = true;
		return schedule;
	}

	struct Batch
	{
		std::vector<std::byte> data;
		bool failed {};
	};

	Batch take()
	{
		const std::scoped_lock lock {_mutex};
		if (_failed)
		{
			return {{}, true};
		}
		if (_chunks.empty())
		{
			_scheduled = false;
			return {};
		}
		auto data = std::move(_chunks.front());
		_chunks.pop_front();
		_bufferedBytes -= data.size();
		return {std::move(data), false};
	}

private:
	std::mutex _mutex;
	const std::size_t _maximumBytes;
	std::size_t _bufferedBytes {};
	std::deque<std::vector<std::byte>> _chunks;
	bool _scheduled {};
	bool _failed {};
};
