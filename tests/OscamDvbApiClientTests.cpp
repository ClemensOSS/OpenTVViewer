#include "OscamDvbApiClient.hpp"

#include <dvbcsa/dvbcsa.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <thread>
#include <vector>

namespace
{
	constexpr std::uint16_t ServiceId = 0x006c;
	constexpr std::uint16_t PmtPid = 0x006c;
	constexpr std::uint16_t EcmPid = 0x0100;
	constexpr std::uint16_t VideoPid = 0x006d;
	constexpr std::array<std::byte, 8> ControlWord {
		std::byte {0x11},
		std::byte {0x22},
		std::byte {0x33},
		std::byte {0x44},
		std::byte {0x55},
		std::byte {0x66},
		std::byte {0x77},
		std::byte {0x88}
	};

	struct KeyDeleter
	{
		void operator()(dvbcsa_key_s *key) const
		{
			dvbcsa_key_free(key);
		}
	};

	void appendUint16(std::vector<std::byte>& data, std::uint16_t value)
	{
		data.push_back(static_cast<std::byte>(value >> 8));
		data.push_back(static_cast<std::byte>(value));
	}

	void appendUint32(std::vector<std::byte>& data, std::uint32_t value)
	{
		data.push_back(static_cast<std::byte>(value >> 24));
		data.push_back(static_cast<std::byte>(value >> 16));
		data.push_back(static_cast<std::byte>(value >> 8));
		data.push_back(static_cast<std::byte>(value));
	}

	[[nodiscard]] bool receiveExact(
		int socket,
		std::span<std::byte> destination,
		int timeoutMilliseconds = 1000)
	{
		std::size_t offset = 0;
		while (offset < destination.size())
		{
			pollfd descriptor {
				.fd = socket,
				.events = POLLIN
			};
			if (::poll(&descriptor, 1, timeoutMilliseconds) <= 0)
			{
				return false;
			}
			const auto received = ::recv(
				socket,
				destination.data() + offset,
				destination.size() - offset,
				0);
			if (received <= 0)
			{
				return false;
			}
			offset += static_cast<std::size_t>(received);
		}
		return true;
	}

	void sendAll(int socket, std::span<const std::byte> data)
	{
		std::size_t offset = 0;
		while (offset < data.size())
		{
			const auto sent = ::send(
				socket,
				data.data() + offset,
				data.size() - offset,
				MSG_NOSIGNAL);
			assert(sent > 0);
			offset += static_cast<std::size_t>(sent);
		}
	}

	[[nodiscard]] std::vector<std::byte> framedMessage(
		std::uint32_t messageId,
		std::span<const std::byte> message)
	{
		std::vector<std::byte> framed;
		framed.reserve(message.size() + 5);
		framed.push_back(std::byte {0xa5});
		appendUint32(framed, messageId);
		framed.insert(framed.end(), message.begin(), message.end());
		return framed;
	}

	void sendFramed(
		int socket,
		std::uint32_t messageId,
		std::span<const std::byte> message)
	{
		sendAll(socket, framedMessage(messageId, message));
	}

	[[nodiscard]] std::uint32_t readUint32(
		std::span<const std::byte> data)
	{
		return (std::to_integer<std::uint32_t>(data[0]) << 24)
			| (std::to_integer<std::uint32_t>(data[1]) << 16)
			| (std::to_integer<std::uint32_t>(data[2]) << 8)
			| std::to_integer<std::uint32_t>(data[3]);
	}

	[[nodiscard]] std::uint32_t receiveEnvelope(int socket)
	{
		std::array<std::byte, 5> envelope {};
		assert(receiveExact(socket, envelope));
		assert(envelope[0] == std::byte {0xa5});
		return readUint32(std::span(envelope).subspan(1));
	}

	[[nodiscard]] std::array<std::byte, 188> sectionPacket(
		std::uint16_t pid,
		std::span<const std::byte> section)
	{
		assert(section.size() <= 183);
		std::array<std::byte, 188> packet;
		packet.fill(std::byte {0xff});
		packet[0] = std::byte {0x47};
		packet[1] = static_cast<std::byte>(0x40 | (pid >> 8));
		packet[2] = static_cast<std::byte>(pid);
		packet[3] = std::byte {0x10};
		packet[4] = std::byte {0x00};
		std::copy(section.begin(), section.end(), packet.begin() + 5);
		return packet;
	}

	[[nodiscard]] std::vector<std::byte> programMapSection()
	{
		std::vector<std::byte> section {
			std::byte {0x02},
			std::byte {0xb0},
			std::byte {0x1e}
		};
		appendUint16(section, ServiceId);
		section.insert(
			section.end(),
			{
				std::byte {0xc1},
				std::byte {0x00},
				std::byte {0x00},
				std::byte {0xe0},
				static_cast<std::byte>(VideoPid),
				std::byte {0xf0},
				std::byte {0x06},
				std::byte {0x09},
				std::byte {0x04},
				std::byte {0x0b},
				std::byte {0x00},
				static_cast<std::byte>(0xe0 | (EcmPid >> 8)),
				static_cast<std::byte>(EcmPid),
				std::byte {0x1b},
				static_cast<std::byte>(0xe0 | (VideoPid >> 8)),
				static_cast<std::byte>(VideoPid),
				std::byte {0xf0},
				std::byte {0x06},
				std::byte {0x09},
				std::byte {0x04},
				std::byte {0x0b},
				std::byte {0x00},
				static_cast<std::byte>(0xe0 | (EcmPid >> 8)),
				static_cast<std::byte>(EcmPid),
				std::byte {0x00},
				std::byte {0x00},
				std::byte {0x00},
				std::byte {0x00}
			});
		assert(section.size() == 33);
		return section;
	}

	[[nodiscard]] std::array<std::byte, 188> encryptedVideoPacket(
		std::array<std::byte, 188>& original)
	{
		original.fill(std::byte {0x00});
		original[0] = std::byte {0x47};
		original[1] = static_cast<std::byte>(VideoPid >> 8);
		original[2] = static_cast<std::byte>(VideoPid);
		original[3] = std::byte {0x10};
		for (std::size_t index = 4; index < original.size(); ++index)
		{
			original[index] = static_cast<std::byte>(
				(index * 29 + 7) & 0xff);
		}

		auto encrypted = original;
		std::unique_ptr<dvbcsa_key_s, KeyDeleter> key(dvbcsa_key_alloc());
		assert(key);
		dvbcsa_cw_t controlWord {};
		std::memcpy(
			controlWord,
			ControlWord.data(),
			ControlWord.size());
		dvbcsa_key_set(controlWord, key.get());
		dvbcsa_encrypt(
			key.get(),
			reinterpret_cast<unsigned char *>(encrypted.data() + 4),
			184);
		encrypted[3] = std::byte {0x90};
		return encrypted;
	}

	void testTransportStreamSynchronization()
	{
		OscamDvbApiClient client;
		const auto packet = sectionPacket(PmtPid, programMapSection());
		std::vector<std::byte> input(37, std::byte {0x11});
		input[5] = std::byte {0x47};
		for (int index = 0; index < 3; ++index)
		{
			input.insert(input.end(), packet.begin(), packet.end());
		}
		const auto synchronized = client.process(input);
		assert(synchronized.size() == 3 * packet.size());
		for (std::size_t offset = 0;
			offset < synchronized.size();
			offset += packet.size())
		{
			assert(std::ranges::equal(
				std::span(synchronized).subspan(offset, packet.size()),
				packet));
		}
	}
}

int main()
{
	testTransportStreamSynchronization();

	const auto listener = ::socket(AF_INET, SOCK_STREAM, 0);
	if (listener < 0 && (errno == EACCES || errno == EPERM))
	{
		return 77;
	}
	assert(listener >= 0);
	const int enabled = 1;
	assert(::setsockopt(
		listener,
		SOL_SOCKET,
		SO_REUSEADDR,
		&enabled,
		sizeof(enabled)) == 0);
	sockaddr_in address {
		.sin_family = AF_INET,
		.sin_port = 0,
		.sin_addr = {.s_addr = htonl(INADDR_LOOPBACK)}
	};
	assert(::bind(
		listener,
		reinterpret_cast<const sockaddr *>(&address),
		sizeof(address)) == 0);
	assert(::listen(listener, 1) == 0);
	socklen_t addressLength = sizeof(address);
	assert(::getsockname(
		listener,
		reinterpret_cast<sockaddr *>(&address),
		&addressLength) == 0);

	const OscamDvbApiClient::Service service {
		.serviceId = ServiceId,
		.pmtPid = PmtPid,
		.transportStreamId = 1,
		.originalNetworkId = 1,
		.dvbNamespace = 0x00c00000,
		.adapterIndex = 3
	};
	OscamDvbApiClient client;
	client.start(
		service,
		"localhost",
		ntohs(address.sin_port));
	const auto connection = ::accept(listener, nullptr, nullptr);
	assert(connection >= 0);

	std::array<std::byte, 7> greeting {};
	assert(receiveExact(connection, greeting));
	assert(greeting[0] == std::byte {0xff});
	assert(greeting[1] == std::byte {0xff});
	assert(greeting[2] == std::byte {0x00});
	assert(greeting[3] == std::byte {0x01});
	assert(greeting[4] == std::byte {0x00});
	assert(greeting[5] == std::byte {0x03});
	std::vector<std::byte> clientName(
		std::to_integer<std::size_t>(greeting[6]));
	assert(receiveExact(connection, clientName));
	assert(std::string(
		reinterpret_cast<const char *>(clientName.data()),
		clientName.size()) == "OpenTVViewer " OPENTV_VERSION " e1mk");

	const std::string serverName {"test-oscam"};
	std::vector<std::byte> serverInformation;
	appendUint32(serverInformation, 0xffff0002);
	appendUint16(serverInformation, 3);
	serverInformation.push_back(static_cast<std::byte>(serverName.size()));
	serverInformation.insert(
		serverInformation.end(),
		reinterpret_cast<const std::byte *>(serverName.data()),
		reinterpret_cast<const std::byte *>(
			serverName.data() + serverName.size()));
	sendFramed(connection, 0, serverInformation);

	const auto pmtPacket = sectionPacket(PmtPid, programMapSection());
	assert(client.process(std::span(pmtPacket).first(100)).empty());
	const auto completedPmtPacket =
		client.process(std::span(pmtPacket).subspan(100));
	assert(std::ranges::equal(completedPmtPacket, pmtPacket));
	for (int attempt = 0; attempt < 20; ++attempt)
	{
		static_cast<void>(client.process(pmtPacket));
		pollfd descriptor {
			.fd = connection,
			.events = POLLIN
		};
		if (::poll(&descriptor, 1, 20) > 0)
		{
			break;
		}
	}
	const auto caPmtMessageId = receiveEnvelope(connection);
	assert(caPmtMessageId != 0);
	std::array<std::byte, 4> caPmtHeader {};
	assert(receiveExact(connection, caPmtHeader));
	assert(caPmtHeader[0] == std::byte {0x9f});
	assert(caPmtHeader[1] == std::byte {0x80});
	assert(caPmtHeader[2] == std::byte {0x32});
	const auto caPmtSize =
		std::to_integer<std::size_t>(caPmtHeader[3]);
	std::vector<std::byte> caPmt(caPmtSize);
	assert(receiveExact(connection, caPmt));
	assert(std::ranges::find(caPmt, std::byte {0x81}) != caPmt.end());
	assert(std::ranges::find(caPmt, std::byte {0x83}) != caPmt.end());
	assert(std::ranges::find(caPmt, std::byte {0x84}) != caPmt.end());
	assert(std::ranges::find(caPmt, std::byte {0x86}) != caPmt.end());
	assert(std::ranges::find(caPmt, std::byte {0x87}) != caPmt.end());
	// Each client reports its own adapter, demux and CA device, so OSCam
	// descrambles a service for several clients at once.
	for (const auto tag : {std::byte {0x83}, std::byte {0x86}, std::byte {0x87}})
	{
		const std::array<std::byte, 3> descriptor {tag, std::byte {0x01}, std::byte {0x03}};
		assert(!std::ranges::search(caPmt, descriptor).empty());
	}

	std::vector<std::byte> filterCommand;
	appendUint32(filterCommand, 0x403c6f2b);
	filterCommand.insert(
		filterCommand.end(),
		{
			std::byte {0x00},
			std::byte {0x00},
			std::byte {0x03}
		});
	appendUint16(filterCommand, EcmPid);
	std::array<std::byte, 16> filterValue {};
	std::array<std::byte, 16> filterMask {};
	std::array<std::byte, 16> filterMode {};
	filterValue[0] = std::byte {0x80};
	filterMask[0] = std::byte {0xf0};
	filterCommand.insert(
		filterCommand.end(),
		filterValue.begin(),
		filterValue.end());
	filterCommand.insert(
		filterCommand.end(),
		filterMask.begin(),
		filterMask.end());
	filterCommand.insert(
		filterCommand.end(),
		filterMode.begin(),
		filterMode.end());
	appendUint32(filterCommand, 0);
	appendUint32(filterCommand, 4);
	assert(filterCommand.size() == 65);
	// OSCam starts initial ECM filters without associating them with a CA-PMT.
	sendFramed(connection, 0, filterCommand);

	const std::vector<std::byte> ecmSection {
		std::byte {0x80},
		std::byte {0x70},
		std::byte {0x08},
		std::byte {0x01},
		std::byte {0x02},
		std::byte {0x03},
		std::byte {0x04},
		std::byte {0x05},
		std::byte {0x06},
		std::byte {0x07},
		std::byte {0x08}
	};
	const auto ecmPacket = sectionPacket(EcmPid, ecmSection);
	for (int attempt = 0; attempt < 20; ++attempt)
	{
		static_cast<void>(client.process(ecmPacket));
		pollfd descriptor {
			.fd = connection,
			.events = POLLIN
		};
		if (::poll(&descriptor, 1, 20) > 0)
		{
			break;
		}
	}
	const auto filterDataMessageId = receiveEnvelope(connection);
	assert(filterDataMessageId == 0);
	std::array<std::byte, 6> filterDataHeader {};
	assert(receiveExact(connection, filterDataHeader));
	assert(filterDataHeader[0] == std::byte {0xff});
	assert(filterDataHeader[1] == std::byte {0xff});
	assert(filterDataHeader[2] == std::byte {0x00});
	assert(filterDataHeader[3] == std::byte {0x00});
	assert(filterDataHeader[4] == std::byte {0x00});
	assert(filterDataHeader[5] == std::byte {0x03});
	std::vector<std::byte> returnedEcm(ecmSection.size());
	assert(receiveExact(connection, returnedEcm));
	assert(returnedEcm == ecmSection);

	std::vector<std::byte> modeCommand;
	std::array<std::byte, 188> original {};
	const auto encrypted = encryptedVideoPacket(original);
	const auto withheld = client.process(encrypted);
	assert(withheld.size() == encrypted.size());
	assert(withheld[0] == std::byte {0x47});
	assert(withheld[1] == std::byte {0x1f});
	assert(withheld[2] == std::byte {0xff});
	assert((std::to_integer<unsigned int>(withheld[3]) & 0xc0U) == 0);

	// A packet without payload keeps its adaptation field (the PCR) and only
	// loses the scrambling bits.
	{
		std::array<std::byte, 188> adaptationOnly {};
		adaptationOnly.fill(std::byte {0xff});
		adaptationOnly[0] = std::byte {0x47};
		adaptationOnly[1] = static_cast<std::byte>(VideoPid >> 8);
		adaptationOnly[2] = static_cast<std::byte>(VideoPid);
		adaptationOnly[3] = std::byte {0xa5};
		adaptationOnly[4] = std::byte {183};
		adaptationOnly[5] = std::byte {0x10};
		const auto kept = client.process(adaptationOnly);
		assert(kept.size() == adaptationOnly.size());
		assert(kept[1] == adaptationOnly[1] && kept[2] == adaptationOnly[2]);
		assert(kept[3] == std::byte {0x25});
		assert(std::equal(kept.begin() + 4, kept.end(), adaptationOnly.begin() + 4));
	}

	appendUint32(modeCommand, 0x400c6f88);
	modeCommand.push_back(std::byte {0x00});
	appendUint32(modeCommand, 0);
	appendUint32(modeCommand, 0);
	appendUint32(modeCommand, 0);
	sendFramed(connection, caPmtMessageId, modeCommand);

	std::vector<std::byte> pidCommand;
	appendUint32(pidCommand, 0x40086f87);
	pidCommand.push_back(std::byte {0x00});
	appendUint32(pidCommand, VideoPid);
	appendUint32(pidCommand, 0);
	sendFramed(connection, caPmtMessageId, pidCommand);

	std::vector<std::byte> controlWordCommand;
	appendUint32(controlWordCommand, 0x40106f86);
	controlWordCommand.push_back(std::byte {0x00});
	appendUint32(controlWordCommand, 0);
	appendUint32(controlWordCommand, 0);
	controlWordCommand.insert(
		controlWordCommand.end(),
		ControlWord.begin(),
		ControlWord.end());
	sendFramed(connection, caPmtMessageId, controlWordCommand);

	std::vector<std::byte> descrambled;
	for (int attempt = 0; attempt < 20; ++attempt)
	{
		descrambled = client.process(encrypted);
		if (std::ranges::equal(descrambled, original))
		{
			break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	assert(std::ranges::equal(descrambled, original));

	client.deactivate();
	assert(receiveEnvelope(connection) == caPmtMessageId);
	std::array<std::byte, 8> stopCommand {};
	assert(receiveExact(connection, stopCommand));
	const std::array<std::byte, 8> expectedStopCommand {
		std::byte {0x9f},
		std::byte {0x80},
		std::byte {0x3f},
		std::byte {0x04},
		std::byte {0x83},
		std::byte {0x02},
		std::byte {0x03},
		std::byte {0xff}
	};
	assert(stopCommand == expectedStopCommand);
	client.start(service, "localhost", ntohs(address.sin_port));
	for (int attempt = 0; attempt < 20; ++attempt)
	{
		static_cast<void>(client.process(pmtPacket));
		pollfd descriptor {
			.fd = connection,
			.events = POLLIN
		};
		if (::poll(&descriptor, 1, 20) > 0)
		{
			break;
		}
	}
	const auto replacementCaPmtMessageId = receiveEnvelope(connection);
	assert(replacementCaPmtMessageId != caPmtMessageId);
	assert(receiveExact(connection, caPmtHeader));
	assert(caPmtHeader[0] == std::byte {0x9f});
	assert(caPmtHeader[1] == std::byte {0x80});
	assert(caPmtHeader[2] == std::byte {0x32});
	std::vector<std::byte> replacementCaPmt(
		std::to_integer<std::size_t>(caPmtHeader[3]));
	assert(receiveExact(connection, replacementCaPmt));

	client.stop();
	::close(connection);
	::close(listener);
}
