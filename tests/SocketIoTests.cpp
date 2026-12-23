#include "SocketIo.hpp"

#include <fcntl.h>
#include <poll.h>

#include <array>
#include <cassert>
#include <cerrno>
#include <cstdarg>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
	enum class PollMode { Ready, Timeout, Interrupt, Cancel };
	constexpr int TestSocket = 99;
	int socketFlags = O_APPEND;
	int connectError = EINPROGRESS;
	int completionError = 0;
	int connectCalls = 0;
	int shutdownCalls = 0;
	PollMode pollMode = PollMode::Ready;
	std::stop_source stopSource;
	std::atomic<bool> running {true};
	std::vector<int> sendResults;
	std::size_t sendIndex = 0;
	std::vector<std::byte> sentBytes;

	void reset()
	{
		socketFlags = O_APPEND;
		connectError = EINPROGRESS;
		completionError = 0;
		connectCalls = 0;
		shutdownCalls = 0;
		pollMode = PollMode::Ready;
		stopSource = std::stop_source {};
		running = true;
		sendResults.clear();
		sendIndex = 0;
		sentBytes.clear();
	}

	bool connectTestSocket()
	{
		const sockaddr address {};
		const auto connected = connectSocket(TestSocket, &address, sizeof(address),
			stopSource.get_token(), std::chrono::milliseconds {15});
		assert(socketFlags == O_APPEND);
		return connected;
	}
}

extern "C" int __wrap_fcntl(int socket, int command, ...)
{
	assert(socket == TestSocket);
	if (command == F_GETFL)
	{
		return socketFlags;
	}
	assert(command == F_SETFL);
	va_list arguments;
	va_start(arguments, command);
	socketFlags = va_arg(arguments, int);
	va_end(arguments);
	return 0;
}

extern "C" int __wrap_connect(int socket, const sockaddr*, socklen_t)
{
	assert(socket == TestSocket);
	assert((socketFlags & O_NONBLOCK) != 0);
	++connectCalls;
	errno = connectError;
	return connectError == 0 ? 0 : -1;
}

extern "C" int __wrap_poll(pollfd* descriptors, nfds_t count, int timeout)
{
	assert(count == 1 && descriptors[0].fd == TestSocket);
	assert(descriptors[0].events == POLLOUT);
	assert(timeout > 0 && timeout <= 50);
	switch (pollMode)
	{
	case PollMode::Ready:
		descriptors[0].revents = completionError == 0 ? POLLOUT : POLLERR;
		return 1;
	case PollMode::Timeout:
		std::this_thread::sleep_for(std::chrono::milliseconds {timeout});
		return 0;
	case PollMode::Interrupt:
		pollMode = PollMode::Ready;
		errno = EINTR;
		return -1;
	case PollMode::Cancel:
		stopSource.request_stop();
		running = false;
		return 0;
	}
	return -1;
}

extern "C" int __wrap_getsockopt(int socket, int level, int option,
	void* value, socklen_t* size)
{
	assert(socket == TestSocket && level == SOL_SOCKET && option == SO_ERROR);
	assert(*size == sizeof(completionError));
	std::memcpy(value, &completionError, sizeof(completionError));
	return 0;
}

extern "C" ssize_t __wrap_send(int socket, const void* data, size_t size, int flags)
{
	assert(socket == TestSocket);
	assert(flags == (MSG_NOSIGNAL | MSG_DONTWAIT));
	const auto result = sendIndex < sendResults.size() ? sendResults[sendIndex++] : -EAGAIN;
	if (result < 0)
	{
		errno = -result;
		return -1;
	}
	assert(static_cast<std::size_t>(result) <= size);
	const auto* bytes = static_cast<const std::byte*>(data);
	sentBytes.insert(sentBytes.end(), bytes, bytes + result);
	return result;
}

extern "C" int __wrap_shutdown(int socket, int how)
{
	assert(socket == TestSocket && how == SHUT_RDWR);
	++shutdownCalls;
	return 0;
}

int main()
{
	reset();
	stopSource.request_stop();
	assert(!connectTestSocket());
	assert(connectCalls == 0);
	reset();
	connectError = 0;
	assert(connectTestSocket());
	reset();
	assert(connectTestSocket());
	reset();
	pollMode = PollMode::Interrupt;
	assert(connectTestSocket());
	reset();
	completionError = ECONNREFUSED;
	assert(!connectTestSocket());
	reset();
	connectError = ENETUNREACH;
	assert(!connectTestSocket());
	reset();
	pollMode = PollMode::Cancel;
	assert(!connectTestSocket());
	reset();
	pollMode = PollMode::Timeout;
	assert(!connectTestSocket());

	const std::array message {std::byte {1}, std::byte {2}, std::byte {3}, std::byte {4}};
	reset();
	sendResults = {1, -EINTR, -EAGAIN, 3};
	assert(sendSocketMessage(TestSocket, message, running));
	assert(sentBytes == std::vector<std::byte>(message.begin(), message.end()));
	assert(shutdownCalls == 0);

	for (const auto failure : {0, -EPIPE})
	{
		reset();
		sendResults = {1, failure};
		assert(!sendSocketMessage(TestSocket, message, running));
		assert(shutdownCalls == 1 && sentBytes.size() == 1);
	}
	reset();
	pollMode = PollMode::Timeout;
	assert(!sendSocketMessage(TestSocket, message, running, std::chrono::milliseconds {15}));
	assert(shutdownCalls == 1);
	reset();
	sendResults = {1, -EAGAIN};
	pollMode = PollMode::Cancel;
	assert(!sendSocketMessage(TestSocket, message, running));
	assert(shutdownCalls == 1 && sentBytes.size() == 1);
	reset();
	running = false;
	assert(!sendSocketMessage(TestSocket, message, running));
	assert(shutdownCalls == 1 && sentBytes.empty());
	return 0;
}
