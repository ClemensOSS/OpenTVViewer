#include "ServiceStream.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace
{
	constexpr std::size_t PacketSize = 188;

	[[nodiscard]] std::vector<std::byte> packets(std::initializer_list<int> pids)
	{
		std::vector<std::byte> result;
		for (const auto pid : pids)
		{
			std::array<std::byte, PacketSize> packet {};
			packet[0] = std::byte {0x47};
			packet[1] = static_cast<std::byte>((pid >> 8) & 0x1f);
			packet[2] = static_cast<std::byte>(pid & 0xff);
			packet[3] = std::byte {0x10};
			result.insert(result.end(), packet.begin(), packet.end());
		}
		return result;
	}

	// Collects the PIDs a consumer received, on the stream's thread.
	struct Collector
	{
		std::mutex mutex;
		std::multiset<int> pids;

		[[nodiscard]] std::shared_ptr<const ServiceStream::Delivery> delivery()
		{
			return std::make_shared<const ServiceStream::Delivery>(
				[this](std::span<const std::byte> data)
				{
					const std::scoped_lock lock {mutex};
					for (std::size_t offset = 0; offset + PacketSize <= data.size(); offset += PacketSize)
					{
						pids.insert((std::to_integer<int>(data[offset + 1]) & 0x1f) << 8
							| std::to_integer<int>(data[offset + 2]));
					}
				});
		}

		[[nodiscard]] std::size_t count(int pid)
		{
			const std::scoped_lock lock {mutex};
			return pids.count(pid);
		}

		[[nodiscard]] bool waitFor(int pid, std::size_t expected)
		{
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds {2};
			while (count(pid) < expected && std::chrono::steady_clock::now() < deadline)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds {1});
			}
			return count(pid) == expected;
		}
	};
}

int main()
{
	const ServiceStream::Request request {
		.service = {
			.serviceId = 1,
			.pmtPid = 100,
			.pcrPid = 200,
			.videoPid = 200,
			.audioPid = 300,
			.audioPids = {300},
			.streamPids = {200, 300},
			.expectsVideo = true
		},
		.descrambling = {}
	};
	ServiceStream stream {request};
	assert(stream.serves(request));
	auto otherService = request;
	otherService.service.serviceId = 2;
	assert(!stream.serves(otherService));
	auto encrypted = request;
	encrypted.descrambling = ServiceStream::Descrambling {.service = {}, .host = "127.0.0.1", .port = 1};
	assert(!stream.serves(encrypted));
	assert(stream.filtered());

	// Every consumer receives the service's packets once, without the other
	// services of the transponder.
	Collector first;
	Collector second;
	const auto firstDelivery = first.delivery();
	const auto secondDelivery = second.delivery();
	stream.addConsumer(firstDelivery);
	stream.addConsumer(secondDelivery);
	assert(stream.hasConsumers());
	stream.push(packets({100, 200, 300, 400, 500}));
	assert(first.waitFor(300, 1) && second.waitFor(300, 1));
	assert(first.count(100) == 1 && first.count(200) == 1);
	assert(first.count(400) == 0 && first.count(500) == 0);

	// A stream the live PMT announces is admitted.
	opentv::ProgramInformation program {.programNumber = 1, .pmtPid = 100, .pcrPid = 200};
	program.streams.push_back({.pid = 400});
	stream.admitProgram({program});
	stream.push(packets({400}));
	assert(first.waitFor(400, 1) && second.waitFor(400, 1));

	// A removed consumer is not called again.
	stream.removeConsumer(secondDelivery);
	stream.push(packets({300}));
	assert(first.waitFor(300, 2));
	assert(second.count(300) == 1);
	stream.removeConsumer(firstDelivery);
	assert(!stream.hasConsumers());
}
