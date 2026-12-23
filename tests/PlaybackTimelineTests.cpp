#include "PlaybackTimeline.hpp"

#include <cassert>

int main()
{
	using namespace std::chrono_literals;
	const auto now = PlaybackTimeline::Clock::time_point {10s};
	PlaybackTimeline timeline;
	assert(!timeline.position(now));
	timeline.start(1'000'000, now + 250ms);
	assert(timeline.position(now) == 750'000);
	assert(timeline.deadline(1'500'000) == now + 750ms);
	timeline.start(9'000'000, now);
	assert(timeline.deadline(1'500'000) == now + 750ms);
	timeline.delayStartup(150ms);
	assert(timeline.deadline(1'500'000) == now + 900ms);

	// Coarse device reports must not reset interpolation on every poll.
	timeline.updateAudio(1'000'000, 1'200'000, now + 400ms);
	timeline.updateAudio(1'000'000, 1'200'000, now + 420ms);
	assert(timeline.position(now + 440ms) == 1'040'000);
	timeline.updateAudio(1'030'000, 1'200'000, now + 440ms);
	assert(timeline.position(now + 440ms) == 1'040'000);
	timeline.delayStartup(1s);
	assert(timeline.deadline(1'100'000) == now + 500ms);

	// Do not advance beyond submitted audio during an underrun.
	assert(timeline.position(now + 1s) == 1'200'000);
	// A longer audio outage lets the clock run on wall time again, starting
	// from where it waited, so video keeps playing.
	{
		PlaybackTimeline stalled;
		stalled.start(0, now);
		stalled.updateAudio(0, 200'000, now);
		assert(stalled.position(now + 600ms) == 200'000);
		assert(stalled.position(now + 800ms) == 300'000);
		// Audio that resumes later does not move the clock backwards.
		stalled.updateAudio(250'000, 500'000, now + 800ms);
		assert(stalled.position(now + 800ms) == 300'000);
		assert(stalled.position(now + 900ms) == 400'000);
	}
	timeline.releaseAudio(now + 1s);
	assert(timeline.position(now + 1100ms) == 1'300'000);
	timeline.updateAudio(1'400'000, 1'600'000, now + 1200ms);
	assert(timeline.position(now + 1250ms) == 1'450'000);
	assert(timeline.deadline(1'500'000) == now + 1300ms);

	// A sound card 100 ppm slower than the broadcast: the clock follows the
	// audio instead of running ahead with wall time (0.36 s after an hour).
	{
		PlaybackTimeline drifting;
		drifting.start(0, now);
		drifting.updateAudio(0, 1'000'000, now);
		std::int64_t reported = 0;
		for (int second = 1; second <= 3600; ++second)
		{
			reported = static_cast<std::int64_t>(second) * 999'900;
			drifting.updateAudio(reported, reported + 1'000'000,
				now + std::chrono::seconds {second});
		}
		const auto lead = *drifting.position(now + std::chrono::seconds {3600}) - reported;
		assert(lead >= 0 && lead <= 30'000);
	}

	// Reports that lag the clock by a steady amount, as real device reports
	// do, are not drift: the lead stays, also with a slow card on top.
	{
		PlaybackTimeline lagging;
		lagging.start(0, now);
		lagging.updateAudio(0, 1'000'000, now);
		std::int64_t clockAhead = 0;
		for (int tick = 1; tick <= 36000; ++tick)
		{
			const auto wall = now + std::chrono::milliseconds {tick * 100};
			const auto audible = static_cast<std::int64_t>(tick) * 99'990;
			const auto reported = audible - 150'000 - (tick % 3) * 10'000;
			lagging.updateAudio(reported, reported + 2'000'000, wall);
			clockAhead = *lagging.position(wall) - audible;
		}
		assert(clockAhead >= -5'000 && clockAhead <= 30'000);
	}

	// Reports that jitter around the true position keep the upper envelope:
	// no correction, however long it runs.
	{
		PlaybackTimeline jittering;
		jittering.start(0, now);
		jittering.updateAudio(0, 1'000'000, now);
		for (int tick = 1; tick <= 6000; ++tick)
		{
			const auto truth = static_cast<std::int64_t>(tick) * 100'000;
			const auto reported = truth - (tick % 2 == 0 ? 0 : 30'000);
			jittering.updateAudio(reported, reported + 1'000'000,
				now + std::chrono::milliseconds {tick * 100});
			assert(*jittering.position(now + std::chrono::milliseconds {tick * 100}) == truth);
		}
	}

	// A discontinuity re-anchors the clock to the new timestamps.
	{
		PlaybackTimeline gap;
		gap.start(1'000'000, now);
		gap.updateAudio(1'500'000, 1'600'000, now + 500ms);
		gap.rebase(40'000'000, now + 1s);
		assert(gap.deadline(40'000'000) == now + 1s);
		assert(gap.deadline(40'300'000) == now + 1300ms);
		// Without audio the clock advances with wall time again.
		assert(gap.position(now + 1200ms) == 40'200'000);
		gap.updateAudio(40'100'000, 40'500'000, now + 1100ms);
		assert(gap.position(now + 1100ms) == 40'100'000);
	}

	// A seek creates a new timeline, without changing an old session's clock.
	PlaybackTimeline sought;
	sought.start(500'000, now + 2s);
	assert(sought.deadline(600'000) == now + 2100ms);
	assert(timeline.deadline(1'500'000) == now + 1300ms);
}
