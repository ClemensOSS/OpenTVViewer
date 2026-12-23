#pragma once

#include "DvbCsaDescrambler.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

class OscamDvbApiClient final
{
public:
	struct Service
	{
		std::uint16_t serviceId {};
		std::uint16_t pmtPid {};
		std::uint16_t transportStreamId {};
		std::uint16_t originalNetworkId {};
		std::uint32_t dvbNamespace {};
		// The adapter this client reports to OSCam. OSCam assigns
		// descrambler indexes per adapter, so clients playing the same
		// service need different adapters; a stop also only affects its own
		// adapter.
		std::uint8_t adapterIndex {};
	};

	OscamDvbApiClient();
	~OscamDvbApiClient();

	OscamDvbApiClient(const OscamDvbApiClient&) = delete;
	OscamDvbApiClient& operator=(const OscamDvbApiClient&) = delete;

	void start(
		Service service,
		std::string host,
		std::uint16_t port);
	void deactivate();
	void stop();
	[[nodiscard]] std::vector<std::byte> process(
		std::span<const std::byte> transportStream);

private:
	struct Filter
	{
		std::uint8_t demux {};
		std::uint8_t number {};
		std::uint16_t pid {};
		std::uint32_t messageId {};
		std::array<std::byte, 16> value {};
		std::array<std::byte, 16> mask {};
		std::array<std::byte, 16> mode {};
	};

	struct SectionAssembler
	{
		std::vector<std::byte> data;
		std::size_t expectedSize {};
	};

	void connectionLoop(std::stop_token stopToken);
	bool receiveCommands(int socket);
	bool handleCommand(
		std::uint32_t command,
		std::uint32_t messageId,
		int socket);
	void resetConnectionState();
	void resetServiceState();
	[[nodiscard]] bool acceptsMessage(std::uint32_t messageId) const;
	void inspectTransportStream(std::span<const std::byte> transportStream);
	void inspectPacket(std::span<const std::byte, 188> packet);
	[[nodiscard]] bool shouldInspectPid(std::uint16_t pid);
	void appendSectionData(
		std::uint16_t pid,
		std::span<const std::byte> data);
	void startSections(
		std::uint16_t pid,
		std::span<const std::byte> data);
	void processSection(
		std::uint16_t pid,
		std::span<const std::byte> section);
	void updateProgramMap(std::span<const std::byte> section);
	void sendClientInformation();
	void sendCaPmt();
	void sendFilterData(
		const Filter& filter,
		std::span<const std::byte> section);
	[[nodiscard]] bool sendMessage(std::span<const std::byte> message);
	[[nodiscard]] bool sendFramedMessage(
		std::span<const std::byte> message,
		std::uint32_t messageId);
	[[nodiscard]] static bool sectionMatches(
		const Filter& filter,
		std::span<const std::byte> section);
	[[nodiscard]] std::vector<std::byte> createCaPmt(
		std::span<const std::byte> section) const;

	Service _service;
	std::string _host;
	std::uint16_t _port {};
	std::atomic_bool _running {};
	std::atomic_bool _serverReady {};
	std::atomic_bool _framingEnabled {};
	std::atomic_uint32_t _activeMessageId {};
	std::atomic_uint32_t _nextMessageId {1};
	std::jthread _connectionThread;
	std::mutex _socketMutex;
	int _socket {-1};
	std::mutex _retryMutex;
	std::condition_variable _retryCondition;
	std::mutex _filterMutex;
	std::unordered_map<std::uint8_t, Filter> _filters;
	std::vector<std::byte> _pendingTransportStream;
	bool _transportStreamAligned {};
	std::unordered_map<std::uint16_t, SectionAssembler> _sectionAssemblers;
	std::mutex _programMapMutex;
	std::vector<std::byte> _programMap;
	std::vector<std::byte> _caPmt;
	std::vector<std::byte> _sentCaPmt;
	DvbCsaDescrambler _descrambler;
};
