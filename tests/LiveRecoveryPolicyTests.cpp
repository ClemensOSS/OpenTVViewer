#include "LiveRecoveryPolicy.hpp"

#include <cassert>

int main()
{
	using namespace std::chrono_literals;
	const auto start = LiveRecoveryPolicy::Clock::time_point {100s};
	LiveRecoveryPolicy policy;
	assert(!policy.recovering());

	// Growing delays, then playback stops after five failures in a row.
	assert(policy.failed(start) == 1000ms);
	assert(policy.recovering());
	assert(policy.failed(start + 2s) == 2000ms);
	assert(policy.failed(start + 5s) == 4000ms);
	assert(policy.failed(start + 10s) == 8000ms);
	assert(policy.failed(start + 20s) == 8000ms);
	assert(policy.attempts() == 5);
	assert(!policy.failed(start + 30s));

	// A failure long after the last one is a new incident.
	assert(policy.failed(start + 100s) == 1000ms);
	assert(policy.attempts() == 1);

	// A new request starts afresh.
	policy.reset();
	assert(!policy.recovering());
	assert(policy.failed(start + 101s) == 1000ms);
}
