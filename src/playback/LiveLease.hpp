#pragma once

#include "opentv/core/TsInspector.hpp"

#include <QString>

#include <cstddef>
#include <functional>
#include <span>
#include <string>

// Who receives a live service, from a tuner or a network stream, and what.
struct LiveSubscriber
{
	// Identifies the viewer or recording holding the lease, for
	// availability checks.
	int owner {};
	// The source's tables twice a second, and its status messages, on the
	// source's thread.
	std::function<void(opentv::TsInspectionResult)> statistics;
	std::function<void(std::string)> status;
	// The service's stream, descrambled and filtered where needed, on the
	// source's delivery thread. Must not block.
	std::function<void(std::span<const std::byte>)> transportStream;
};

// A viewer's or recording's use of a live service, from a tuner or a
// network stream. Releasing it (destroying it) stops its deliveries.
class LiveLease
{
public:
	virtual ~LiveLease() = default;

	// The tuner or the stream's source, for messages.
	[[nodiscard]] virtual QString sourceName() const = 0;
	// False once the tuner's capture or the stream ended.
	[[nodiscard]] virtual bool active() const = 0;
	// True when another viewer or recording receives through it too.
	[[nodiscard]] virtual bool shared() const = 0;
	// False when the stream carries more than the service: a whole
	// transponder.
	[[nodiscard]] virtual bool filtered() const = 0;
};
