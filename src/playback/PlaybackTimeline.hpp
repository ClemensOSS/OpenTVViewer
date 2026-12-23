#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>

class PlaybackTimeline final
{
public:
	using Clock = std::chrono::steady_clock;

	// How long the clock waits at the end of submitted audio before it runs
	// on wall time. Short underruns hold video back so it stays in sync; a
	// longer audio outage (a missing audio stream, a stalled output device)
	// must not stop video, or the full queues block the demuxer that would
	// deliver the audio again.
	static constexpr std::int64_t AudioStallLimitUs = 500'000;
	// Drift between the audio output and the clock that is tolerated before
	// the clock is corrected, and the window over which drift is measured.
	static constexpr std::int64_t AudioClockToleranceUs = 20'000;
	static constexpr Clock::duration DriftWindow = std::chrono::seconds {10};

	void start(std::int64_t timestamp, Clock::time_point wall)
	{
		const std::scoped_lock lock {_mutex};
		if (!_timestamp)
		{
			_timestamp = timestamp;
			_wall = wall;
		}
	}

	void delayStartup(Clock::duration delay)
	{
		const std::scoped_lock lock {_mutex};
		if (!_audio)
		{
			_wall += delay;
		}
	}

	Clock::time_point deadline(std::int64_t timestamp) const
	{
		const std::scoped_lock lock {_mutex};
		return _wall + std::chrono::microseconds(timestamp - _timestamp.value_or(timestamp));
	}

	void updateAudio(std::int64_t timestamp, std::int64_t submittedEnd,
		Clock::time_point now = Clock::now())
	{
		const std::scoped_lock lock {_mutex};
		if (!_audio || timestamp != _lastAudioTimestamp)
		{
			// Device reports are coarse and lag the audible output, so the
			// clock follows their upper envelope: a report behind the
			// interpolated clock is ignored. With a sound card slower than
			// the broadcast every report falls behind, and the envelope would
			// run on wall time forever. The smallest lead over a window
			// measures how far the clock is ahead; the second window, after the
			// output has settled, sets the baseline, which includes the
			// reports' usual lag. When a later
			// window's lead grows beyond the baseline by more than the
			// tolerance, the clock moves back by that growth.
			auto next = timestamp;
			if (_audio)
			{
				const auto interpolated = positionLocked(now).value_or(timestamp);
				const auto lead = interpolated - timestamp;
				if (lead > 0)
				{
					next = interpolated;
					_minimumLead = std::min(_minimumLead.value_or(lead), lead);
				}
				else
				{
					_minimumLead = 0;
				}
				if (now - _leadWindowStart >= DriftWindow && ++_leadWindows < 2)
				{
					// The output is still starting up.
					_minimumLead.reset();
					_leadWindowStart = now;
				}
				else if (now - _leadWindowStart >= DriftWindow)
				{
					if (_minimumLead && (!_baselineLead || *_minimumLead < *_baselineLead))
					{
						_baselineLead = _minimumLead;
					}
					else if (_minimumLead
						&& *_minimumLead - *_baselineLead > AudioClockToleranceUs)
					{
						next -= *_minimumLead - *_baselineLead;
					}
					_minimumLead.reset();
					_leadWindowStart = now;
				}
			}
			else
			{
				_minimumLead.reset();
				_baselineLead.reset();
				_leadWindows = 0;
				_leadWindowStart = now;
			}
			_timestamp = next;
			_wall = now;
			_lastAudioTimestamp = timestamp;
		}
		_audioEnd = std::max(timestamp, submittedEnd);
		_audio = true;
	}

	// Re-anchors the clock after a timestamp discontinuity: the old mapping no
	// longer relates the new timestamps to wall time. Audio must start again.
	void rebase(std::int64_t timestamp, Clock::time_point wall)
	{
		const std::scoped_lock lock {_mutex};
		_timestamp = timestamp;
		_wall = wall;
		_audio = false;
		_lastAudioTimestamp = 0;
	}

	void releaseAudio(Clock::time_point now = Clock::now())
	{
		const std::scoped_lock lock {_mutex};
		_timestamp = positionLocked(now);
		_wall = now;
		_audio = false;
	}

	std::optional<std::int64_t> position(Clock::time_point now = Clock::now()) const
	{
		const std::scoped_lock lock {_mutex};
		return positionLocked(now);
	}

private:
	std::optional<std::int64_t> positionLocked(Clock::time_point now) const
	{
		if (!_timestamp)
		{
			return std::nullopt;
		}
		const auto timestamp = *_timestamp
			+ std::chrono::duration_cast<std::chrono::microseconds>(now - _wall).count();
		if (!_audio || timestamp <= _audioEnd)
		{
			return timestamp;
		}
		const auto overshoot = timestamp - _audioEnd;
		return overshoot <= AudioStallLimitUs
			? _audioEnd
			: _audioEnd + overshoot - AudioStallLimitUs;
	}

	mutable std::mutex _mutex;
	std::optional<std::int64_t> _timestamp;
	Clock::time_point _wall;
	std::int64_t _audioEnd {};
	std::int64_t _lastAudioTimestamp {};
	// Smallest lead of the clock over audio reports in the current window.
	std::optional<std::int64_t> _minimumLead;
	// The usual lead, measured in the first window after audio started.
	std::optional<std::int64_t> _baselineLead;
	int _leadWindows {};
	Clock::time_point _leadWindowStart;
	bool _audio {};
};
