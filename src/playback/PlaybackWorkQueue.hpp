#pragma once

#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <stop_token>

template<typename Value>
class PlaybackWorkQueue final
{
public:
	bool push(Value value, std::size_t bytes, std::stop_token stop)
	{
		if (bytes > maximumBytes)
		{
			return false;
		}
		std::unique_lock lock {_mutex};
		if (!_changed.wait(lock, stop, [&]()
			{
				return _closed || (_entries.size() < 128 && _bytes + bytes <= maximumBytes);
			}) || stop.stop_requested() || _closed)
		{
			return false;
		}
		_entries.push_back({std::move(value), bytes});
		_bytes += bytes;
		_changed.notify_all();
		return true;
	}

	std::optional<Value> take(std::stop_token stop)
	{
		std::unique_lock lock {_mutex};
		if (!_changed.wait(lock, stop, [&]() { return _closed || !_entries.empty(); })
			|| stop.stop_requested() || _entries.empty())
		{
			return std::nullopt;
		}
		auto entry = std::move(_entries.front());
		_entries.pop_front();
		_bytes -= entry.bytes;
		_changed.notify_all();
		return std::move(entry.value);
	}

	void close()
	{
		const std::scoped_lock lock {_mutex};
		_closed = true;
		_changed.notify_all();
	}

private:
	struct Entry
	{
		Value value;
		std::size_t bytes;
	};
	static constexpr std::size_t maximumBytes = 16 * 1024 * 1024;
	std::mutex _mutex;
	std::condition_variable_any _changed;
	std::deque<Entry> _entries;
	std::size_t _bytes {};
	bool _closed {};
};
