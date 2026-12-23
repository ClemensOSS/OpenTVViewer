#pragma once

#include <sys/socket.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <span>
#include <stop_token>

[[nodiscard]] bool connectSocket(
	int socket,
	const sockaddr* address,
	socklen_t addressSize,
	std::stop_token stop,
	std::chrono::milliseconds timeout = std::chrono::seconds {2});

[[nodiscard]] bool sendSocketMessage(
	int socket,
	std::span<const std::byte> message,
	const std::atomic<bool>& running,
	std::chrono::milliseconds timeout = std::chrono::milliseconds {500});
