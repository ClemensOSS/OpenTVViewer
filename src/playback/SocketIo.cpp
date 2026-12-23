#include "SocketIo.hpp"

#include <fcntl.h>
#include <poll.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>

namespace
{
	using Clock = std::chrono::steady_clock;

	int pollWritable(int socket, Clock::time_point deadline)
	{
		const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
			deadline - Clock::now()).count();
		if (remaining <= 0)
		{
			return -1;
		}
		pollfd descriptor {.fd = socket, .events = POLLOUT};
		const auto result = ::poll(&descriptor, 1,
			static_cast<int>(std::min<std::int64_t>(remaining, 50)));
		return result < 0 && errno == EINTR ? 0 : result;
	}
}

bool connectSocket(
	int socket,
	const sockaddr* address,
	socklen_t addressSize,
	std::stop_token stop,
	std::chrono::milliseconds timeout)
{
	if (stop.stop_requested())
	{
		return false;
	}
	const auto flags = ::fcntl(socket, F_GETFL);
	if (flags < 0 || ::fcntl(socket, F_SETFL, flags | O_NONBLOCK) < 0)
	{
		return false;
	}
	const auto deadline = Clock::now() + timeout;
	const auto result = ::connect(socket, address, addressSize);
	auto connected = result == 0;
	if (!connected && errno == EINPROGRESS)
	{
		while (!stop.stop_requested())
		{
			const auto ready = pollWritable(socket, deadline);
			if (ready < 0)
			{
				break;
			}
			if (ready == 0)
			{
				continue;
			}
			int error = 0;
			socklen_t errorSize = sizeof(error);
			connected = ::getsockopt(socket, SOL_SOCKET, SO_ERROR,
				&error, &errorSize) == 0 && error == 0;
			break;
		}
	}
	const auto restored = ::fcntl(socket, F_SETFL, flags) == 0;
	return connected && restored && !stop.stop_requested();
}

bool sendSocketMessage(
	int socket,
	std::span<const std::byte> message,
	const std::atomic<bool>& running,
	std::chrono::milliseconds timeout)
{
	const auto deadline = Clock::now() + timeout;
	std::size_t offset = 0;
	while (offset < message.size() && running && Clock::now() < deadline)
	{
		const auto sent = ::send(socket, message.data() + offset,
			message.size() - offset, MSG_NOSIGNAL | MSG_DONTWAIT);
		if (sent > 0)
		{
			offset += static_cast<std::size_t>(sent);
			continue;
		}
		if (sent < 0 && errno == EINTR)
		{
			continue;
		}
		if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)
			&& pollWritable(socket, deadline) >= 0)
		{
			continue;
		}
		break;
	}
	if (offset == message.size())
	{
		return true;
	}
	// A partial command cannot be followed by another command on this stream.
	::shutdown(socket, SHUT_RDWR);
	return false;
}
