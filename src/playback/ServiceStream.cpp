#include "ServiceStream.hpp"

#include <QLoggingCategory>

#include <algorithm>
#include <bitset>
#include <utility>

Q_LOGGING_CATEGORY(serviceStreamLog, "opentv.playback.controller", QtWarningMsg)

namespace
{
	// OSCam tracks descrambling per CA device, as a bit mask. Streams of the
	// same service need different CA devices, or only the first one gets
	// control words. Each descrambled stream holds the lowest free one.
	class DvbApiDeviceSlots final
	{
	public:
		static constexpr int Count = 16;

		static int acquire()
		{
			const std::scoped_lock lock {mutex()};
			auto& used = usedSlots();
			for (int slot = 0; slot < Count; ++slot)
			{
				if (!used.test(static_cast<std::size_t>(slot)))
				{
					used.set(static_cast<std::size_t>(slot));
					return slot;
				}
			}
			return Count - 1;
		}

		static void release(int slot)
		{
			if (slot < 0)
			{
				return;
			}
			const std::scoped_lock lock {mutex()};
			usedSlots().reset(static_cast<std::size_t>(slot));
		}

	private:
		static std::mutex& mutex()
		{
			static std::mutex value;
			return value;
		}

		static std::bitset<Count>& usedSlots()
		{
			static std::bitset<Count> value;
			return value;
		}
	};
}

ServiceStream::ServiceStream(Request request)
	: _request(std::move(request))
{
	// The filter of a shared stream passes every stream of the service, so
	// it does not depend on any consumer's track choice.
	_filter.reset(_request.service);
	if (_request.descrambling.has_value())
	{
		_deviceSlot = DvbApiDeviceSlots::acquire();
		auto service = _request.descrambling->service;
		service.adapterIndex = static_cast<std::uint8_t>(_deviceSlot);
		_descrambler = std::make_unique<OscamDvbApiClient>();
		_descrambler->start(service, _request.descrambling->host, _request.descrambling->port);
	}
	_thread = std::jthread([this](std::stop_token stop) { run(stop); });
}

ServiceStream::~ServiceStream()
{
	_thread.request_stop();
	_queued.notify_all();
	if (_thread.joinable())
	{
		_thread.join();
	}
	if (_descrambler)
	{
		_descrambler->stop();
	}
	DvbApiDeviceSlots::release(_deviceSlot);
}

bool ServiceStream::serves(const Request& request) const
{
	const auto descrambledAlike = request.descrambling.has_value() == _request.descrambling.has_value()
		&& (!request.descrambling.has_value()
			|| (request.descrambling->host == _request.descrambling->host
				&& request.descrambling->port == _request.descrambling->port));
	return request.service.serviceId == _request.service.serviceId
		&& request.service.pmtPid == _request.service.pmtPid
		&& descrambledAlike;
}

bool ServiceStream::filtered() const
{
	return _filter.enabled();
}

void ServiceStream::push(std::span<const std::byte> transportStream)
{
	{
		const std::scoped_lock lock {_queueMutex};
		if (transportStream.size() > MaximumQueuedBytes - _queuedBytes)
		{
			// Losing a burst is better than stopping: decoders resynchronize.
			if (!_overflowing)
			{
				qCWarning(serviceStreamLog)
					<< "Service" << _request.service.serviceId
					<< "stream is behind; dropping transport-stream data";
			}
			_overflowing = true;
			return;
		}
		_overflowing = false;
		_queue.emplace_back(transportStream.begin(), transportStream.end());
		_queuedBytes += transportStream.size();
	}
	_queued.notify_one();
}

void ServiceStream::admitProgram(const std::vector<opentv::ProgramInformation>& programs)
{
	if (!_filter.enabled())
	{
		return;
	}
	const auto program = std::ranges::find(programs,
		static_cast<std::uint16_t>(_request.service.serviceId),
		&opentv::ProgramInformation::programNumber);
	if (program == programs.end())
	{
		return;
	}
	if (program->pcrPid != 0x1fff)
	{
		_filter.allowStream(program->pcrPid);
	}
	for (const auto& stream : program->streams)
	{
		_filter.allowStream(stream.pid);
	}
}

void ServiceStream::addConsumer(std::shared_ptr<const Delivery> delivery)
{
	const std::scoped_lock lock {_consumerMutex};
	_consumers.push_back(std::move(delivery));
}

void ServiceStream::removeConsumer(const std::shared_ptr<const Delivery>& delivery)
{
	const std::scoped_lock lock {_consumerMutex};
	std::erase(_consumers, delivery);
}

bool ServiceStream::hasConsumers() const
{
	const std::scoped_lock lock {_consumerMutex};
	return !_consumers.empty();
}

void ServiceStream::run(std::stop_token stop)
{
	while (!stop.stop_requested())
	{
		std::deque<std::vector<std::byte>> chunks;
		{
			std::unique_lock lock {_queueMutex};
			if (!_queued.wait(lock, stop, [this]() { return !_queue.empty(); }))
			{
				return;
			}
			chunks.swap(_queue);
			_queuedBytes = 0;
		}
		for (auto& chunk : chunks)
		{
			std::vector<std::byte> descrambled;
			std::span<const std::byte> data {chunk};
			if (_descrambler)
			{
				descrambled = _descrambler->process(data);
				data = descrambled;
			}
			std::vector<std::byte> service;
			if (_filter.enabled())
			{
				service = _filter.filter(data);
				data = service;
			}
			if (data.empty())
			{
				continue;
			}
			// Deliveries run under the lock, so a removed consumer is never
			// called afterwards.
			const std::scoped_lock lock {_consumerMutex};
			for (const auto& consumer : _consumers)
			{
				(*consumer)(data);
			}
		}
	}
}
