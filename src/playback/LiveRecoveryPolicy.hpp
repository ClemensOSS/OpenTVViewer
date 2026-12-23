#pragma once

#include <algorithm>
#include <chrono>
#include <optional>

// Decides how live playback recovers from failures: each failure is retried
// after a growing delay, and only repeated failures stop playback. Failures
// far apart count as separate incidents.
class LiveRecoveryPolicy final
{
public:
	using Clock = std::chrono::steady_clock;

	static constexpr int MaximumAttempts = 5;
	static constexpr std::chrono::milliseconds InitialDelay {1000};
	static constexpr std::chrono::milliseconds MaximumDelay {8000};
	static constexpr std::chrono::seconds IncidentGap {60};

	// Records a failure. Returns the delay before the next attempt, or none
	// when playback should stop.
	[[nodiscard]] std::optional<std::chrono::milliseconds> failed(Clock::time_point now = Clock::now())
	{
		if (!_lastFailure || now - *_lastFailure > IncidentGap)
		{
			_attempts = 0;
		}
		_lastFailure = now;
		if (_attempts >= MaximumAttempts)
		{
			return std::nullopt;
		}
		const auto delay = std::min(InitialDelay * (1 << _attempts), MaximumDelay);
		++_attempts;
		return delay;
	}

	// A new request from the user, or waiting for a tuner, starts afresh.
	void reset()
	{
		_attempts = 0;
		_lastFailure.reset();
	}

	// Whether playback is being restarted after a failure.
	[[nodiscard]] bool recovering() const
	{
		return _attempts > 0;
	}

	[[nodiscard]] int attempts() const
	{
		return _attempts;
	}

private:
	int _attempts {};
	std::optional<Clock::time_point> _lastFailure;
};
