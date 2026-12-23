#pragma once

#include "OscamDvbApiClient.hpp"
#include "PlaybackBackendTypes.hpp"
#include "TransportStreamPidFilter.hpp"
#include "opentv/core/TsInspector.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

// One service of a tuned transponder, shared by every viewer and recording
// that uses it. The stream is descrambled once through OSCam when it is
// encrypted, reduced once to the service's PIDs, and delivered to each
// consumer on the stream's own thread, so the tuner's capture thread never
// waits for this work.
class ServiceStream final
{
public:
	struct Descrambling
	{
		OscamDvbApiClient::Service service;
		std::string host;
		std::uint16_t port {};
	};

	struct Request
	{
		PlaybackServiceSelection service;
		// Set for an encrypted service.
		std::optional<Descrambling> descrambling;
	};

	// Receives the service's stream on the stream thread. It must not block.
	using Delivery = std::function<void(std::span<const std::byte>)>;

	explicit ServiceStream(Request request);
	~ServiceStream();
	ServiceStream(const ServiceStream&) = delete;
	ServiceStream& operator=(const ServiceStream&) = delete;

	// Whether a request can share this stream: the same service, descrambled
	// the same way.
	[[nodiscard]] bool serves(const Request& request) const;
	// False when the service's PIDs are unknown and the complete transponder
	// passes through.
	[[nodiscard]] bool filtered() const;

	// Called on the capture thread; queues the data and never blocks.
	void push(std::span<const std::byte> transportStream);
	// Admits streams that the live PMT announces but the request did not list.
	void admitProgram(const std::vector<opentv::ProgramInformation>& programs);

	// After removeConsumer returns, the delivery is not called again.
	void addConsumer(std::shared_ptr<const Delivery> delivery);
	void removeConsumer(const std::shared_ptr<const Delivery>& delivery);
	[[nodiscard]] bool hasConsumers() const;

private:
	void run(std::stop_token stop);

	static constexpr std::size_t MaximumQueuedBytes = 16U * 1024U * 1024U;

	const Request _request;
	TransportStreamPidFilter _filter;
	std::unique_ptr<OscamDvbApiClient> _descrambler;
	int _deviceSlot {-1};

	std::mutex _queueMutex;
	std::condition_variable_any _queued;
	std::deque<std::vector<std::byte>> _queue;
	std::size_t _queuedBytes {};
	bool _overflowing {};

	mutable std::mutex _consumerMutex;
	std::vector<std::shared_ptr<const Delivery>> _consumers;

	std::jthread _thread;
};
