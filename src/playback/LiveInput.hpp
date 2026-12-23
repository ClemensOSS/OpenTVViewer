#pragma once

#include "LiveLease.hpp"
#include "RecordingManager.hpp"

#include <QString>

#include <functional>
#include <memory>
#include <optional>

class NetworkStreamPool;
class TunerPool;

// Where a viewer's live service comes from: a tuner of the pool or a network
// stream. Holds the lease and its source, keeps the previous channel's tuner
// while the channel changes, so that a channel on the same transponder shares
// it, and knows whether the viewer waits in the pool's line for a tuner.
// Used on the viewer's playback thread.
class LiveInput final
{
public:
	enum class Outcome
	{
		// A tuner locked, or the stream connects.
		Receiving,
		// Every tuner is busy; the pool keeps the viewer in its line.
		Waiting,
		Cancelled,
		Failed
	};

	struct Result
	{
		Outcome outcome {Outcome::Failed};
		QString error;
	};

	LiveInput(TunerPool& tunerPool, NetworkStreamPool& networkStreams, int owner);
	~LiveInput();
	LiveInput(const LiveInput&) = delete;
	LiveInput& operator=(const LiveInput&) = delete;

	// Blocks while tuning. progress receives each tuner tried; cancelled is
	// polled while waiting and tuning.
	Result openTuner(
		TunerServiceSource source,
		LiveSubscriber subscriber,
		const std::function<void(const TunerCandidate&)>& progress,
		const std::function<bool()>& cancelled);
	// Connects at once; the subscriber's status reports a failure.
	void openStream(NetworkServiceSource source, LiveSubscriber subscriber);

	// A tuner kept for the next channel while the channel changes.
	struct KeptTuner
	{
		std::unique_ptr<LiveLease> lease;
		TunerTransponder transponder;
	};
	// Takes the tuner lease out, to keep it with keep() once the input is
	// released; empty for a stream.
	[[nodiscard]] KeptTuner detachTuner();
	void keep(KeptTuner tuner);
	// The kept tuner when the next channel is on its transponder, which
	// that channel then shares; otherwise it is released. The caller holds
	// it until the next channel received its own lease.
	[[nodiscard]] std::unique_ptr<LiveLease> takeKeptTuner(const std::optional<TunerTransponder>& next);
	// Releases everything, also a place in the pool's line.
	void release();

	[[nodiscard]] const LiveLease *lease() const;
	[[nodiscard]] const LiveServiceSource *source() const;
	[[nodiscard]] bool stream() const;
	[[nodiscard]] bool waiting() const;
	// While waiting: whether a tuner for the source could be free now.
	[[nodiscard]] bool tunerMayBeFree() const;

private:
	TunerPool& _tunerPool;
	NetworkStreamPool& _networkStreams;
	const int _owner;
	std::optional<LiveServiceSource> _source;
	std::unique_ptr<LiveLease> _lease;
	std::unique_ptr<LiveLease> _keptLease;
	TunerTransponder _keptTransponder;
	bool _waiting {};
};
