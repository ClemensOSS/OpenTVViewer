#include "TunerPool.hpp"

#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <utility>

namespace
{
	// How often a waiting acquire checks whether it was cancelled.
	constexpr std::chrono::milliseconds CancellationPollInterval {50};
}

struct TunerPool::Entry
{
	enum class State
	{
		Idle,
		Tuning,
		Active,
		Stopping
	};

	std::filesystem::path frontend;
	std::unique_ptr<opentv::LinuxDvbSession> session {
		std::make_unique<opentv::LinuxDvbSession>()
	};
	// Guarded by the pool mutex.
	State state {State::Idle};
	std::optional<TunerTransponder> transponder;
	// The cable while tuning or active, and whether this tuner powers it
	// and holds its switch input.
	std::string cableGroup;
	std::optional<opentv::LnbState> cableState;
	bool controlsCable {};
	// Guarded by fanoutMutex, which the capture thread holds while it calls
	// subscribers, so a released subscriber is never called afterwards.
	mutable std::mutex fanoutMutex;
	std::vector<std::shared_ptr<Subscription>> subscribers;
	// The services that subscribers receive, each shared by its subscribers.
	std::vector<std::shared_ptr<ServiceStream>> services;
};

namespace
{
	// Attaches a subscriber to the entry's stream of its service, creating
	// it for the first one. Called with the entry's fanout mutex held.
	void attachService(
		std::vector<std::shared_ptr<ServiceStream>>& services,
		TunerPool::Subscription& subscriber,
		const ServiceStream::Request& request)
	{
		auto service = std::ranges::find_if(services,
			[&request](const auto& candidate) { return candidate->serves(request); });
		if (service == services.end())
		{
			services.push_back(std::make_shared<ServiceStream>(request));
			service = std::prev(services.end());
		}
		subscriber.service = *service;
		subscriber.delivery = std::make_shared<const ServiceStream::Delivery>(
			subscriber.transportStream);
		subscriber.service->addConsumer(subscriber.delivery);
	}

	// Detaches a subscriber and returns its service stream when no one else
	// uses it, to be destroyed outside the fanout mutex.
	[[nodiscard]] std::shared_ptr<ServiceStream> detachService(
		std::vector<std::shared_ptr<ServiceStream>>& services,
		TunerPool::Subscription& subscriber)
	{
		auto service = std::exchange(subscriber.service, nullptr);
		if (!service)
		{
			return nullptr;
		}
		service->removeConsumer(subscriber.delivery);
		if (service->hasConsumers())
		{
			return nullptr;
		}
		std::erase(services, service);
		return service;
	}
}

TunerPool::Lease::Lease(
	TunerPool& pool,
	std::shared_ptr<Entry> entry,
	std::shared_ptr<Subscription> subscriber,
	int tunerIndex,
	QString tunerName)
	: _pool(pool),
	  _entry(std::move(entry)),
	  _subscriber(std::move(subscriber)),
	  _tunerIndex(tunerIndex),
	  _tunerName(std::move(tunerName))
{
}

TunerPool::Lease::~Lease()
{
	_pool.release(_entry, _subscriber);
}

int TunerPool::Lease::tunerIndex() const
{
	return _tunerIndex;
}

QString TunerPool::Lease::tunerName() const
{
	return _tunerName;
}

QString TunerPool::Lease::sourceName() const
{
	return _tunerName;
}

bool TunerPool::Lease::active() const
{
	return _entry->session->isActive();
}

bool TunerPool::Lease::shared() const
{
	const std::scoped_lock lock {_entry->fanoutMutex};
	return _entry->subscribers.size() > 1;
}

bool TunerPool::Lease::filtered() const
{
	return _subscriber->service && _subscriber->service->filtered();
}

TunerPool::TunerPool(QObject *parent)
	: QObject(parent)
{
}

TunerPool::~TunerPool()
{
	for (const auto& entry : _entries)
	{
		entry->session->stop();
	}
}

std::shared_ptr<TunerPool::Entry> TunerPool::entryFor(
	const std::filesystem::path& frontend)
{
	const auto existing = std::ranges::find(_entries, frontend, &Entry::frontend);
	if (existing != _entries.end())
	{
		return *existing;
	}
	auto entry = std::make_shared<Entry>();
	entry->frontend = frontend;
	_entries.push_back(entry);
	return entry;
}

TunerPool::AcquireResult TunerPool::acquire(
	const TunerTransponder& transponder,
	const std::vector<TunerCandidate>& candidates,
	ServiceStream::Request service,
	Subscriber subscriber,
	const std::function<void(const TunerCandidate&)>& progress,
	const std::function<bool()>& cancelled)
{
	const auto isCancelled = [&cancelled]() { return cancelled && cancelled(); };
	auto shared = std::make_shared<Subscription>(Subscription {std::move(subscriber), {}, {}});
	const auto addSubscriber = [&shared, &service](Entry& entry)
	{
		const std::scoped_lock lock {entry.fanoutMutex};
		attachService(entry.services, *shared, service);
		entry.subscribers.push_back(shared);
	};
	const auto removeSubscriber = [&shared](Entry& entry)
	{
		std::shared_ptr<ServiceStream> unused;
		{
			const std::scoped_lock lock {entry.fanoutMutex};
			std::erase(entry.subscribers, shared);
			unused = detachService(entry.services, *shared);
		}
	};
	std::unique_lock lock {_mutex};
	// A tuner already receiving the transponder, to share. Checked again
	// before each tuning attempt: another viewer may have tuned it while this
	// one waited or tried another tuner. Called with the pool mutex held.
	const auto shareActive = [&]() -> std::unique_ptr<Lease>
	{
		for (const auto& candidate : candidates)
		{
			const auto entry = entryFor(candidate.request.frontendPath);
			if (entry->transponder == transponder
				&& entry->state == Entry::State::Active
				&& entry->session->isActive())
			{
				addSubscriber(*entry);
				return std::unique_ptr<Lease> {new Lease(
					*this, entry, shared, candidate.index, candidate.name)};
			}
		}
		return nullptr;
	};
	// Share a tuner that receives the transponder, waiting for one that is
	// being tuned or stopped to settle first.
	while (true)
	{
		if (auto lease = shareActive())
		{
			removeWaiter(shared->owner);
			lock.unlock();
			notifyChanged();
			return {.lease = std::move(lease)};
		}
		const auto settling = std::ranges::any_of(candidates,
			[&](const TunerCandidate& candidate)
			{
				const auto entry = entryFor(candidate.request.frontendPath);
				return entry->transponder == transponder
					&& (entry->state == Entry::State::Tuning
						|| entry->state == Entry::State::Stopping);
			});
		if (!settling)
		{
			break;
		}
		_settled.wait_for(lock, CancellationPollInterval);
		if (isCancelled())
		{
			return {.lease = nullptr, .noFreeTuner = false, .cancelled = true, .error = {}};
		}
	}
	// Otherwise tune the first idle candidate.
	QString error;
	auto triedTuner = false;
	auto wasCancelled = false;
	for (const auto& candidate : candidates)
	{
		const auto entry = entryFor(candidate.request.frontendPath);
		while ((entry->state == Entry::State::Stopping || cableSettling(*entry, candidate))
			&& !isCancelled())
		{
			_settled.wait_for(lock, CancellationPollInterval);
		}
		if (isCancelled())
		{
			wasCancelled = true;
			break;
		}
		if (auto lease = shareActive())
		{
			removeWaiter(shared->owner);
			lock.unlock();
			notifyChanged();
			return {.lease = std::move(lease)};
		}
		if (entry->state != Entry::State::Idle)
		{
			continue;
		}
		// An idle tuner that a viewer waiting longer could use is theirs.
		if (reservedForEarlierWaiter(candidate.request.frontendPath, shared->owner))
		{
			continue;
		}
		// Its cable carries another polarisation, band or satellite.
		if (cableConflict(*entry, candidate))
		{
			continue;
		}
		triedTuner = true;
		const auto passive = cablePowered(*entry, candidate);
		entry->state = Entry::State::Tuning;
		entry->transponder = transponder;
		entry->cableGroup = candidate.cableGroup;
		entry->cableState = candidate.cableState;
		entry->controlsCable = !passive;
		// Subscribe first, so the subscriber receives the stream from its start.
		addSubscriber(*entry);
		lock.unlock();
		if (progress)
		{
			progress(candidate);
		}
		const std::weak_ptr<Entry> weakEntry = entry;
		const auto forEachSubscriber = [weakEntry](const auto& call)
		{
			if (const auto target = weakEntry.lock())
			{
				const std::scoped_lock fanout {target->fanoutMutex};
				for (const auto& current : target->subscribers)
				{
					call(*current);
				}
			}
		};
		const auto forEachService = [weakEntry](const auto& call)
		{
			if (const auto target = weakEntry.lock())
			{
				const std::scoped_lock fanout {target->fanoutMutex};
				for (const auto& current : target->services)
				{
					call(*current);
				}
			}
		};
		auto request = candidate.request;
		request.cancelled = cancelled;
		request.passive = passive;
		const auto result = entry->session->start(
			request,
			[forEachSubscriber, forEachService](opentv::TsInspectionResult statistics)
			{
				forEachService([&statistics](ServiceStream& current)
				{
					current.admitProgram(statistics.programs);
				});
				forEachSubscriber([&statistics](Subscription& current)
				{
					if (current.statistics)
					{
						current.statistics(statistics);
					}
				});
			},
			[forEachSubscriber](std::string message)
			{
				forEachSubscriber([&message](Subscription& current)
				{
					if (current.status)
					{
						current.status(message);
					}
				});
			},
			[forEachService](std::span<const std::byte> transportStream)
			{
				forEachService([transportStream](ServiceStream& current)
				{
					current.push(transportStream);
				});
			});
		lock.lock();
		if (entry->session->isActive())
		{
			entry->state = Entry::State::Active;
			_settled.notify_all();
			removeWaiter(shared->owner);
			lock.unlock();
			notifyChanged();
			return {
				.lease = std::unique_ptr<Lease> {new Lease(
					*this, entry, shared, candidate.index, candidate.name)}
			};
		}
		removeSubscriber(*entry);
		entry->state = Entry::State::Idle;
		entry->transponder.reset();
		entry->cableState.reset();
		entry->controlsCable = false;
		_settled.notify_all();
		error = QString::fromStdString(result.message);
	}
	const auto noFreeTuner = !triedTuner && !wasCancelled;
	if (noFreeTuner)
	{
		// Wait in line for a tuner; nothing changed, so nobody is notified.
		addWaiter(shared->owner, candidates);
		lock.unlock();
	}
	else
	{
		lock.unlock();
		notifyChanged();
	}
	return {
		.lease = nullptr,
		.noFreeTuner = noFreeTuner,
		.cancelled = wasCancelled || isCancelled(),
		.error = error
	};
}

void TunerPool::release(
	const std::shared_ptr<Entry>& entry,
	const std::shared_ptr<Subscription>& subscriber)
{
	std::unique_lock lock {_mutex};
	bool unused = false;
	std::shared_ptr<ServiceStream> unusedService;
	{
		const std::scoped_lock fanout {entry->fanoutMutex};
		std::erase(entry->subscribers, subscriber);
		unusedService = detachService(entry->services, *subscriber);
		unused = entry->subscribers.empty();
	}
	if (unused && entry->state == Entry::State::Active)
	{
		if (entry->controlsCable && !entry->cableGroup.empty())
		{
			// A tuner joining the cable passively must lock first, so that
			// it can take over the power.
			_settled.wait(lock, [this, &entry]()
				{
					return std::ranges::none_of(_entries, [&entry](const auto& other)
						{
							return other != entry && other->cableGroup == entry->cableGroup
								&& other->state == Entry::State::Tuning;
						});
				});
			// Another tuner keeps receiving through this cable: it powers
			// the cable before this tuner's power goes off.
			for (const auto& other : _entries)
			{
				if (other != entry && other->cableGroup == entry->cableGroup
					&& other->state == Entry::State::Active && !other->controlsCable
					&& other->session->takeCableControl())
				{
					other->controlsCable = true;
					break;
				}
			}
		}
		entry->state = Entry::State::Stopping;
		entry->controlsCable = false;
		lock.unlock();
		entry->session->stop();
		lock.lock();
		entry->state = Entry::State::Idle;
		entry->transponder.reset();
		entry->cableState.reset();
		_settled.notify_all();
	}
	lock.unlock();
	// Stops the service's thread and OSCam connection outside the locks.
	unusedService.reset();
	notifyChanged();
}

std::vector<TunerPool::TunerState> TunerPool::states() const
{
	const std::scoped_lock lock {_mutex};
	std::vector<TunerState> result;
	result.reserve(_entries.size());
	for (const auto& entry : _entries)
	{
		TunerState state {
			.frontendPath = entry->frontend,
			.transponder = entry->state == Entry::State::Idle
				? std::nullopt : entry->transponder,
			.owners = {}
		};
		const std::scoped_lock fanout {entry->fanoutMutex};
		for (const auto& subscriber : entry->subscribers)
		{
			state.owners.push_back(subscriber->owner);
		}
		result.push_back(std::move(state));
	}
	return result;
}

bool TunerPool::available(
	const TunerTransponder& transponder,
	const std::vector<TunerCandidate>& candidates,
	int owner) const
{
	const std::scoped_lock lock {_mutex};
	for (const auto& candidate : candidates)
	{
		const auto existing = std::ranges::find(
			_entries, candidate.request.frontendPath, &Entry::frontend);
		if (existing == _entries.end())
		{
			return true;
		}
		const auto& entry = **existing;
		if (entry.state == Entry::State::Active && entry.transponder == transponder)
		{
			return true;
		}
		auto usable = entry.state == Entry::State::Idle
			|| entry.state == Entry::State::Stopping
			|| entry.transponder == transponder;
		if (!usable)
		{
			const std::scoped_lock fanout {entry.fanoutMutex};
			usable = std::ranges::all_of(entry.subscribers,
				[owner](const auto& subscriber) { return subscriber->owner == owner; });
		}
		if (usable && !cableConflict(entry, candidate, owner))
		{
			return true;
		}
	}
	return false;
}

bool TunerPool::cableSettling(const Entry& entry, const TunerCandidate& candidate) const
{
	return !candidate.cableGroup.empty()
		&& std::ranges::any_of(_entries, [&](const auto& other)
			{
				return other.get() != &entry && other->cableGroup == candidate.cableGroup
					&& (other->state == Entry::State::Tuning
						|| other->state == Entry::State::Stopping);
			});
}

bool TunerPool::cableConflict(
	const Entry& entry,
	const TunerCandidate& candidate,
	std::optional<int> owner) const
{
	if (candidate.cableGroup.empty() || !candidate.cableState)
	{
		return false;
	}
	return std::ranges::any_of(_entries, [&](const auto& other)
		{
			if (other.get() == &entry || other->cableGroup != candidate.cableGroup
				|| other->state == Entry::State::Idle
				|| other->state == Entry::State::Stopping
				|| other->cableState == candidate.cableState)
			{
				return false;
			}
			if (!owner)
			{
				return true;
			}
			const std::scoped_lock fanout {other->fanoutMutex};
			return !std::ranges::all_of(other->subscribers,
				[&owner](const auto& subscriber) { return subscriber->owner == *owner; });
		});
}

bool TunerPool::cablePowered(const Entry& entry, const TunerCandidate& candidate) const
{
	return !candidate.cableGroup.empty() && candidate.cableState
		&& std::ranges::any_of(_entries, [&](const auto& other)
			{
				return other.get() != &entry && other->cableGroup == candidate.cableGroup
					&& other->state == Entry::State::Active && other->controlsCable;
			});
}

void TunerPool::stopWaiting(int owner)
{
	const std::scoped_lock lock {_mutex};
	removeWaiter(owner);
}

void TunerPool::addWaiter(int owner, const std::vector<TunerCandidate>& candidates)
{
	if (std::ranges::find(_waiters, owner, &Waiter::owner) != _waiters.end())
	{
		return;
	}
	Waiter waiter {.owner = owner, .frontends = {}};
	for (const auto& candidate : candidates)
	{
		waiter.frontends.push_back(candidate.request.frontendPath);
	}
	_waiters.push_back(std::move(waiter));
}

void TunerPool::removeWaiter(int owner)
{
	std::erase_if(_waiters, [owner](const Waiter& waiter) { return waiter.owner == owner; });
}

bool TunerPool::reservedForEarlierWaiter(const std::filesystem::path& frontend, int owner) const
{
	for (const auto& waiter : _waiters)
	{
		if (waiter.owner == owner)
		{
			return false;
		}
		if (std::ranges::find(waiter.frontends, frontend) != waiter.frontends.end())
		{
			return true;
		}
	}
	return false;
}

void TunerPool::notifyChanged()
{
	QMetaObject::invokeMethod(this, [this]() { emit changed(); }, Qt::QueuedConnection);
}
