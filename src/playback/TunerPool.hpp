#pragma once

#include "LiveLease.hpp"
#include "ServiceStream.hpp"
#include "opentv/dvb/LinuxDvbTuner.hpp"

#include <QObject>
#include <QString>

#include <condition_variable>
#include <deque>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// A transponder as seen by any tuner: viewers tuned to the same transponder
// share one tuner and its full transport stream.
struct TunerTransponder
{
	unsigned int frequencyKhz {};
	int polarization {};
	int satellitePosition {};
	unsigned int symbolRate {};
	int system {};

	bool operator==(const TunerTransponder&) const = default;
};

// The transponder of a channel entry.
template<typename Channel>
[[nodiscard]] TunerTransponder transponderOf(const Channel& channel)
{
	return {
		.frequencyKhz = channel.frequencyKhz,
		.polarization = channel.polarization,
		.satellitePosition = channel.satellitePosition,
		.symbolRate = channel.symbolRate,
		.system = channel.system
	};
}

// One tuner that may receive a transponder, with the request it would use.
struct TunerCandidate
{
	int index {};
	QString name;
	opentv::SatelliteTuneRequest request;
	// Tuners with the same cable group share one cable through a splitter.
	std::string cableGroup;
	// The LNB state the transponder needs on a shared cable; none when the
	// tuners on the cable work independently (single-cable distribution).
	std::optional<opentv::LnbState> cableState;
};

// Hands out tuners first come, first served. A tuner already receiving the
// requested transponder is shared; otherwise the first idle candidate is
// tuned. Tuners are never taken from a running user. Tuners that share a
// cable through a splitter are busy while another tuner on the cable needs a
// different LNB state; the first one powers the cable and sets its switch,
// later ones tune passively, and power passes to a remaining tuner when the
// powering one stops. Each lease receives one
// service of the transponder through a ServiceStream that all leases of that
// service on the tuner share, so it is descrambled and filtered once.
// Thread-safe: viewers acquire and release from their own playback workers.
class TunerPool final : public QObject
{
	Q_OBJECT
	struct Entry;

public:
	using StatisticsCallback = opentv::LinuxDvbSession::StatisticsCallback;
	using StatusCallback = opentv::LinuxDvbSession::StatusCallback;
	using TransportStreamCallback = opentv::LinuxDvbSession::TransportStreamCallback;

	using Subscriber = LiveSubscriber;
	// A subscriber with the service stream it receives through.
	struct Subscription : LiveSubscriber
	{
		std::shared_ptr<ServiceStream> service;
		std::shared_ptr<const ServiceStream::Delivery> delivery;
	};

	class Lease final : public LiveLease
	{
	public:
		~Lease() override;
		Lease(const Lease&) = delete;
		Lease& operator=(const Lease&) = delete;

		[[nodiscard]] int tunerIndex() const;
		[[nodiscard]] QString tunerName() const;
		[[nodiscard]] QString sourceName() const override;
		[[nodiscard]] bool active() const override;
		// True when another viewer shares this tuner.
		[[nodiscard]] bool shared() const override;
		// False when the service's PIDs are unknown and the stream carries
		// the complete transponder.
		[[nodiscard]] bool filtered() const override;

	private:
		friend class TunerPool;
		Lease(TunerPool& pool, std::shared_ptr<Entry> entry,
			std::shared_ptr<Subscription> subscriber, int tunerIndex, QString tunerName);

		TunerPool& _pool;
		std::shared_ptr<Entry> _entry;
		std::shared_ptr<Subscription> _subscriber;
		int _tunerIndex {};
		QString _tunerName;
	};

	struct AcquireResult
	{
		std::unique_ptr<Lease> lease;
		// Every candidate is in use by other viewers on other transponders.
		bool noFreeTuner {};
		// The caller cancelled the request before a tuner locked.
		bool cancelled {};
		QString error;
	};

	// The state of one tuner, for deciding which channels a viewer can use.
	struct TunerState
	{
		std::filesystem::path frontendPath;
		std::optional<TunerTransponder> transponder;
		std::vector<int> owners;
	};

	explicit TunerPool(QObject *parent = nullptr);
	~TunerPool() override;

	// Blocks while tuning. progress receives the tuner being tried.
	// cancelled is polled while waiting for a tuner or for lock; once it
	// returns true, acquire gives up and returns without a lease.
	[[nodiscard]] AcquireResult acquire(
		const TunerTransponder& transponder,
		const std::vector<TunerCandidate>& candidates,
		ServiceStream::Request service,
		Subscriber subscriber,
		const std::function<void(const TunerCandidate&)>& progress = {},
		const std::function<bool()>& cancelled = {});
	[[nodiscard]] std::vector<TunerState> states() const;
	// True if owner could receive the transponder through one of the
	// candidates: an idle tuner whose cable allows it, a tuner on that
	// transponder, or a tuner only the owner uses (switching releases it
	// first).
	[[nodiscard]] bool available(
		const TunerTransponder& transponder,
		const std::vector<TunerCandidate>& candidates,
		int owner) const;
	// When acquire finds no free tuner, the owner waits in line: tuners that
	// become free go to waiters first come, first served, among those that
	// can use them. An owner leaves the line when it gets a tuner or calls
	// this, for example when it no longer wants the channel.
	void stopWaiting(int owner);

signals:
	// Tuner use changed. Emitted on the pool's thread through the event loop.
	void changed();

private:
	struct Waiter
	{
		int owner {};
		std::vector<std::filesystem::path> frontends;
	};

	void release(const std::shared_ptr<Entry>& entry,
		const std::shared_ptr<Subscription>& subscriber);
	// Called with the pool mutex held.
	void addWaiter(int owner, const std::vector<TunerCandidate>& candidates);
	void removeWaiter(int owner);
	[[nodiscard]] bool reservedForEarlierWaiter(const std::filesystem::path& frontend, int owner) const;
	// Called with the pool mutex held. Another tuner on the candidate's
	// cable is being tuned or stopped.
	[[nodiscard]] bool cableSettling(const Entry& entry, const TunerCandidate& candidate) const;
	// Another tuner on the candidate's cable needs a different LNB state;
	// tuners used only by owner are ignored when owner is not zero.
	[[nodiscard]] bool cableConflict(const Entry& entry, const TunerCandidate& candidate,
		std::optional<int> owner = std::nullopt) const;
	// Another tuner on the candidate's cable powers it.
	[[nodiscard]] bool cablePowered(const Entry& entry, const TunerCandidate& candidate) const;
	void notifyChanged();
	[[nodiscard]] std::shared_ptr<Entry> entryFor(const std::filesystem::path& frontend);

	mutable std::mutex _mutex;
	std::condition_variable _settled;
	std::vector<std::shared_ptr<Entry>> _entries;
	std::deque<Waiter> _waiters;
};
