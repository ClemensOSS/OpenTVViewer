#include "LiveInput.hpp"

#include "NetworkStreamPool.hpp"
#include "TunerPool.hpp"

#include <utility>

LiveInput::LiveInput(TunerPool& tunerPool, NetworkStreamPool& networkStreams, int owner)
	: _tunerPool(tunerPool),
	  _networkStreams(networkStreams),
	  _owner(owner)
{
}

LiveInput::~LiveInput()
{
	release();
}

LiveInput::Result LiveInput::openTuner(
	TunerServiceSource source,
	LiveSubscriber subscriber,
	const std::function<void(const TunerCandidate&)>& progress,
	const std::function<bool()>& cancelled)
{
	_lease.reset();
	_source = source;
	auto acquired = _tunerPool.acquire(
		source.transponder,
		source.candidates,
		std::move(source.service),
		std::move(subscriber),
		progress,
		cancelled);
	if (acquired.lease)
	{
		_waiting = false;
		_lease = std::move(acquired.lease);
		return {.outcome = Outcome::Receiving, .error = {}};
	}
	if (acquired.noFreeTuner)
	{
		_waiting = true;
		return {.outcome = Outcome::Waiting, .error = {}};
	}
	return {
		.outcome = acquired.cancelled ? Outcome::Cancelled : Outcome::Failed,
		.error = acquired.error
	};
}

void LiveInput::openStream(NetworkServiceSource source, LiveSubscriber subscriber)
{
	if (_waiting)
	{
		_waiting = false;
		_tunerPool.stopWaiting(_owner);
	}
	const auto url = source.url;
	const auto name = source.name;
	_source = std::move(source);
	_lease = _networkStreams.acquire(url, name, std::move(subscriber));
}

LiveInput::KeptTuner LiveInput::detachTuner()
{
	const auto *tuner = _source.has_value() ? std::get_if<TunerServiceSource>(&*_source) : nullptr;
	// Only a tuner is kept: a stream is not shared between channels.
	if (tuner == nullptr || !_lease)
	{
		return {};
	}
	return {.lease = std::move(_lease), .transponder = tuner->transponder};
}

void LiveInput::keep(KeptTuner tuner)
{
	_keptLease = std::move(tuner.lease);
	_keptTransponder = tuner.transponder;
}

std::unique_ptr<LiveLease> LiveInput::takeKeptTuner(const std::optional<TunerTransponder>& next)
{
	auto kept = std::move(_keptLease);
	if (kept && (!next.has_value() || *next != _keptTransponder))
	{
		kept.reset();
	}
	return kept;
}

void LiveInput::release()
{
	_lease.reset();
	_keptLease.reset();
	if (_waiting)
	{
		_waiting = false;
		_tunerPool.stopWaiting(_owner);
	}
	_source.reset();
}

const LiveLease *LiveInput::lease() const
{
	return _lease.get();
}

const LiveServiceSource *LiveInput::source() const
{
	return _source.has_value() ? &*_source : nullptr;
}

bool LiveInput::stream() const
{
	return _source.has_value() && std::holds_alternative<NetworkServiceSource>(*_source);
}

bool LiveInput::waiting() const
{
	return _waiting;
}

bool LiveInput::tunerMayBeFree() const
{
	const auto *tuner = _source.has_value() ? std::get_if<TunerServiceSource>(&*_source) : nullptr;
	return _waiting && tuner != nullptr && _tunerPool.available(tuner->transponder, tuner->candidates, _owner);
}
