#include "OscamDvbApiClient.hpp"
#include "SocketIo.hpp"

#include <QLoggingCategory>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <condition_variable>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

Q_LOGGING_CATEGORY(oscamDvbApiLog, "opentv.oscam.dvbapi", QtWarningMsg)

namespace
{
	constexpr std::uint32_t DvbApiFilterData = 0xffff0000;
	constexpr std::uint32_t DvbApiClientInfo = 0xffff0001;
	constexpr std::uint32_t DvbApiServerInfo = 0xffff0002;
	constexpr std::uint32_t DvbApiEcmInfo = 0xffff0003;
	constexpr std::uint32_t DvbApiCaSetDescr = 0x40106f86;
	constexpr std::uint32_t DvbApiCaSetPid = 0x40086f87;
	constexpr std::uint32_t DvbApiCaSetDescrMode = 0x400c6f88;
	constexpr std::uint32_t DvbApiCaSetDescrData = 0x40186f89;
	constexpr std::uint32_t DvbApiDmxStop = 0x00006f2a;
	constexpr std::uint32_t DvbApiDmxSetFilter = 0x403c6f2b;
	constexpr std::uint16_t SupportedProtocolVersion = 3;
	constexpr std::size_t MaximumSectionSize = 4096;
	constexpr std::size_t TransportStreamPacketSize = 188;

	void replaceRemainingEncryptedPackets(
		std::span<std::byte> transportStream)
	{
		for (std::size_t offset = 0;
			offset + TransportStreamPacketSize <= transportStream.size();
			offset += TransportStreamPacketSize)
		{
			auto packet = transportStream.subspan(
				offset,
				TransportStreamPacketSize);
			if (packet[0] != std::byte {0x47}
				|| (std::to_integer<unsigned int>(packet[3]) & 0xc0U) == 0)
			{
				continue;
			}
			// Only payload is scrambled. A packet without payload, such as
			// one carrying only the PCR, stays usable with the bits cleared.
			const auto adaptationControl =
				(std::to_integer<unsigned int>(packet[3]) >> 4U) & 0x03U;
			const auto adaptationFillsPacket = adaptationControl == 3
				&& std::to_integer<std::size_t>(packet[4]) >= TransportStreamPacketSize - 5;
			if (adaptationControl == 2 || adaptationFillsPacket)
			{
				packet[3] &= std::byte {0x3f};
				continue;
			}
			const auto continuityCounter =
				std::to_integer<unsigned int>(packet[3]) & 0x0fU;
			std::ranges::fill(packet, std::byte {0xff});
			packet[0] = std::byte {0x47};
			packet[1] = std::byte {0x1f};
			packet[2] = std::byte {0xff};
			packet[3] = static_cast<std::byte>(
				0x10U | continuityCounter);
		}
	}

	// Resolves a host name. getaddrinfo cannot be interrupted, so a name
	// lookup runs on a helper thread that is abandoned when stop is
	// requested; stopping the client, and with it a channel change, does not
	// wait for a slow or unreachable name server. Numeric addresses are
	// resolved directly.
	[[nodiscard]] addrinfo *resolve(
		const std::string& host,
		const std::string& service,
		addrinfo hints,
		std::stop_token stop)
	{
		addrinfo *addresses = nullptr;
		auto numericHints = hints;
		numericHints.ai_flags |= AI_NUMERICHOST;
		if (::getaddrinfo(host.c_str(), service.c_str(), &numericHints, &addresses) == 0)
		{
			return addresses;
		}
		struct Lookup
		{
			std::mutex mutex;
			std::condition_variable_any finished;
			bool done {};
			addrinfo *addresses {};

			~Lookup()
			{
				if (addresses != nullptr)
				{
					::freeaddrinfo(addresses);
				}
			}
		};
		const auto lookup = std::make_shared<Lookup>();
		std::thread([lookup, host, service, hints]()
			{
				addrinfo *result = nullptr;
				if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &result) != 0)
				{
					result = nullptr;
				}
				{
					const std::scoped_lock lock {lookup->mutex};
					lookup->addresses = result;
					lookup->done = true;
				}
				lookup->finished.notify_all();
			}).detach();
		std::unique_lock lock {lookup->mutex};
		if (!lookup->finished.wait(lock, stop, [&lookup]() { return lookup->done; }))
		{
			return nullptr;
		}
		return std::exchange(lookup->addresses, nullptr);
	}

	[[nodiscard]] int connectSocket(
		const std::string& host,
		std::uint16_t port,
		std::stop_token stop)
	{
		addrinfo hints {};
		hints.ai_family = AF_UNSPEC;
		hints.ai_socktype = SOCK_STREAM;
		hints.ai_protocol = IPPROTO_TCP;
		const auto service = std::to_string(port);
		auto *addresses = resolve(host, service, hints, stop);
		if (addresses == nullptr)
		{
			return -1;
		}

		auto socket = -1;
		for (auto *address = addresses;
			address != nullptr && !stop.stop_requested();
			address = address->ai_next)
		{
			socket = ::socket(
				address->ai_family,
				address->ai_socktype | SOCK_CLOEXEC,
				address->ai_protocol);
			if (socket < 0)
			{
				continue;
			}
			if (::connectSocket(socket, address->ai_addr, address->ai_addrlen, stop))
			{
				break;
			}
			::close(socket);
			socket = -1;
		}
		::freeaddrinfo(addresses);
		return socket;
	}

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

	[[nodiscard]] std::uint16_t readUint16(
		std::span<const std::byte> data,
		std::size_t offset)
	{
		return static_cast<std::uint16_t>(
			(std::to_integer<std::uint16_t>(data[offset]) << 8)
			| std::to_integer<std::uint16_t>(data[offset + 1]));
	}

	[[nodiscard]] std::uint32_t readUint32(
		std::span<const std::byte> data,
		std::size_t offset)
	{
		return (std::to_integer<std::uint32_t>(data[offset]) << 24)
			| (std::to_integer<std::uint32_t>(data[offset + 1]) << 16)
			| (std::to_integer<std::uint32_t>(data[offset + 2]) << 8)
			| std::to_integer<std::uint32_t>(data[offset + 3]);
	}

	[[nodiscard]] bool receiveExact(
		int socket,
		std::span<std::byte> destination)
	{
		std::size_t offset = 0;
		while (offset < destination.size())
		{
			const auto received = ::recv(
				socket,
				destination.data() + offset,
				destination.size() - offset,
				0);
			if (received == 0)
			{
				return false;
			}
			if (received < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}
				return false;
			}
			offset += static_cast<std::size_t>(received);
		}
		return true;
	}

	[[nodiscard]] bool receiveIgnored(int socket, std::size_t size)
	{
		std::array<std::byte, 256> buffer {};
		while (size > 0)
		{
			const auto chunk = std::min(size, buffer.size());
			if (!receiveExact(socket, std::span(buffer).first(chunk)))
			{
				return false;
			}
			size -= chunk;
		}
		return true;
	}

	void appendDescriptors(
		std::vector<std::byte>& destination,
		std::span<const std::byte> descriptors)
	{
		for (std::size_t offset = 0; offset + 2 <= descriptors.size();)
		{
			const auto length =
				std::to_integer<std::size_t>(descriptors[offset + 1]);
			const auto descriptorSize = length + 2;
			if (offset + descriptorSize > descriptors.size())
			{
				break;
			}
			if (descriptors[offset] == std::byte {0x09})
			{
				destination.insert(
					destination.end(),
					descriptors.begin() + static_cast<std::ptrdiff_t>(offset),
					descriptors.begin()
						+ static_cast<std::ptrdiff_t>(offset + descriptorSize));
			}
			offset += descriptorSize;
		}
	}
}

OscamDvbApiClient::OscamDvbApiClient() = default;

OscamDvbApiClient::~OscamDvbApiClient()
{
	stop();
}

void OscamDvbApiClient::start(
	Service service,
	std::string host,
	std::uint16_t port)
{
	if (_running && _host == host && _port == port)
	{
		resetServiceState();
		_service = service;
		qCInfo(oscamDvbApiLog)
			<< "Reusing OSCam DVBAPI connection for service"
			<< service.serviceId;
		return;
	}
	stop();
	_service = service;
	_host = std::move(host);
	_port = port;
	_running = true;
	_connectionThread = std::jthread(
		[this](std::stop_token stopToken)
		{
			connectionLoop(stopToken);
		});
}

void OscamDvbApiClient::deactivate()
{
	if (_serverReady)
	{
		const std::array<std::byte, 8> message {
			std::byte {0x9f},
			std::byte {0x80},
			std::byte {0x3f},
			std::byte {0x04},
			std::byte {0x83},
			std::byte {0x02},
			std::byte {_service.adapterIndex},
			std::byte {0xff}
		};
		const auto messageId = _activeMessageId.load();
		if (_framingEnabled && messageId != 0)
		{
			static_cast<void>(sendFramedMessage(message, messageId));
		}
		else if (!_framingEnabled)
		{
			static_cast<void>(sendMessage(message));
		}
	}
	resetServiceState();
}

void OscamDvbApiClient::stop()
{
	_running = false;
	_serverReady = false;
	_framingEnabled = false;
	if (_connectionThread.joinable())
	{
		_connectionThread.request_stop();
	}
	{
		const std::scoped_lock lock(_socketMutex);
		if (_socket >= 0)
		{
			::shutdown(_socket, SHUT_RDWR);
		}
	}
	_retryCondition.notify_all();
	if (_connectionThread.joinable())
	{
		_connectionThread.join();
	}
	resetServiceState();
}

std::vector<std::byte> OscamDvbApiClient::process(
	std::span<const std::byte> transportStream)
{
	constexpr std::size_t packetSize = 188;
	constexpr std::size_t validationPacketCount = 3;
	_pendingTransportStream.insert(
		_pendingTransportStream.end(),
		transportStream.begin(),
		transportStream.end());
	if (_transportStreamAligned
		&& !_pendingTransportStream.empty()
		&& _pendingTransportStream.front() != std::byte {0x47})
	{
		qCWarning(oscamDvbApiLog)
			<< "Lost transport-stream packet alignment";
		_transportStreamAligned = false;
	}
	if (!_transportStreamAligned && !_pendingTransportStream.empty())
	{
		if (_pendingTransportStream.front() == std::byte {0x47})
		{
			_transportStreamAligned = true;
		}
		else
		{
			const auto requiredSize =
				(validationPacketCount - 1) * packetSize + 1;
			auto syncOffset = _pendingTransportStream.size();
			for (std::size_t offset = 1;
				offset + requiredSize <= _pendingTransportStream.size();
				++offset)
			{
				if (_pendingTransportStream[offset] == std::byte {0x47}
					&& _pendingTransportStream[offset + packetSize]
						== std::byte {0x47}
					&& _pendingTransportStream[offset + 2 * packetSize]
						== std::byte {0x47})
				{
					syncOffset = offset;
					break;
				}
			}
			if (syncOffset < _pendingTransportStream.size())
			{
				qCInfo(oscamDvbApiLog)
					<< "Recovered transport-stream packet alignment after"
					<< syncOffset << "bytes";
				_pendingTransportStream.erase(
					_pendingTransportStream.begin(),
					_pendingTransportStream.begin()
						+ static_cast<std::ptrdiff_t>(syncOffset));
				_transportStreamAligned = true;
			}
			else if (_pendingTransportStream.size() > requiredSize)
			{
				_pendingTransportStream.erase(
					_pendingTransportStream.begin(),
					_pendingTransportStream.end()
						- static_cast<std::ptrdiff_t>(requiredSize));
			}
		}
	}

	std::size_t completeSize = 0;
	if (_transportStreamAligned)
	{
		while (completeSize + packetSize
			<= _pendingTransportStream.size()
			&& _pendingTransportStream[completeSize]
				== std::byte {0x47})
		{
			completeSize += packetSize;
		}
		if (completeSize < _pendingTransportStream.size()
			&& completeSize + packetSize
				<= _pendingTransportStream.size())
		{
			qCWarning(oscamDvbApiLog)
				<< "Detected a broken transport-stream packet boundary after"
				<< completeSize << "bytes";
			_transportStreamAligned = false;
		}
	}
	std::vector<std::byte> output(
		_pendingTransportStream.begin(),
		_pendingTransportStream.begin()
			+ static_cast<std::ptrdiff_t>(completeSize));
	_pendingTransportStream.erase(
		_pendingTransportStream.begin(),
		_pendingTransportStream.begin()
			+ static_cast<std::ptrdiff_t>(completeSize));
	inspectTransportStream(output);
	_descrambler.descramble(output);
	replaceRemainingEncryptedPackets(output);
	return output;
}

void OscamDvbApiClient::connectionLoop(std::stop_token stopToken)
{
	while (_running && !stopToken.stop_requested())
	{
		const auto socket = connectSocket(_host, _port, stopToken);
		if (socket >= 0)
		{
			{
				const std::scoped_lock lock(_socketMutex);
				if (!_running)
				{
					::close(socket);
					break;
				}
				_socket = socket;
			}
			qCInfo(oscamDvbApiLog)
				<< "Connected to OSCam DVBAPI at"
				<< QString::fromStdString(_host)
				<< "on port" << _port;
			sendClientInformation();
			receiveCommands(socket);
			_serverReady = false;
			_framingEnabled = false;
			{
				const std::scoped_lock lock(_socketMutex);
				if (_socket == socket)
				{
					_socket = -1;
				}
			}
			::close(socket);
			resetConnectionState();
			if (_running)
			{
				qCWarning(oscamDvbApiLog)
					<< "OSCam DVBAPI connection closed; retrying";
			}
		}

		std::unique_lock lock(_retryMutex);
		_retryCondition.wait_for(
			lock,
			std::chrono::milliseconds(500),
			[this, &stopToken]()
			{
				return !_running || stopToken.stop_requested();
			});
	}
}

bool OscamDvbApiClient::receiveCommands(int socket)
{
	while (_running)
	{
		std::array<std::byte, 1> firstByte {};
		if (!receiveExact(socket, firstByte))
		{
			return false;
		}
		std::uint32_t messageId = 0;
		std::uint32_t command = 0;
		if (firstByte[0] == std::byte {0xa5})
		{
			std::array<std::byte, 8> envelope {};
			if (!receiveExact(socket, envelope))
			{
				return false;
			}
			messageId = readUint32(envelope, 0);
			command = readUint32(envelope, 4);
		}
		else
		{
			std::array<std::byte, 3> remainingCommand {};
			if (!receiveExact(socket, remainingCommand))
			{
				return false;
			}
			std::array<std::byte, 4> commandData {
				firstByte[0],
				remainingCommand[0],
				remainingCommand[1],
				remainingCommand[2]
			};
			command = readUint32(commandData, 0);
		}
		if (!handleCommand(command, messageId, socket))
		{
			return false;
		}
	}
	return true;
}

bool OscamDvbApiClient::handleCommand(
	std::uint32_t command,
	std::uint32_t messageId,
	int socket)
{
	qCDebug(oscamDvbApiLog).noquote()
		<< "Service" << _service.serviceId << "received DVBAPI command"
		<< QString::number(command, 16) << "message" << messageId
		<< (acceptsMessage(messageId) ? "" : "(ignored: active message is "
			+ QString::number(_activeMessageId.load()) + ")");
	if (command == DvbApiServerInfo)
	{
		std::array<std::byte, 3> header {};
		if (!receiveExact(socket, header))
		{
			return false;
		}
		std::vector<std::byte> name(
			std::to_integer<std::size_t>(header[2]));
		if (!receiveExact(socket, name))
		{
			return false;
		}
		qCInfo(oscamDvbApiLog)
			<< "OSCam DVBAPI protocol"
			<< readUint16(header, 0);
		_framingEnabled =
			readUint16(header, 0) >= SupportedProtocolVersion;
		_serverReady = true;
		sendCaPmt();
		return true;
	}
	if (command == DvbApiDmxSetFilter)
	{
		std::array<std::byte, 61> data {};
		if (!receiveExact(socket, data))
		{
			return false;
		}
		if (!acceptsMessage(messageId))
		{
			return true;
		}
		Filter filter {
			.demux = std::to_integer<std::uint8_t>(data[1]),
			.number = std::to_integer<std::uint8_t>(data[2]),
			.pid = readUint16(data, 3),
			.messageId = messageId
		};
		std::copy_n(data.begin() + 5, 16, filter.value.begin());
		std::copy_n(data.begin() + 21, 16, filter.mask.begin());
		std::copy_n(data.begin() + 37, 16, filter.mode.begin());
		const std::scoped_lock lock(_filterMutex);
		_filters[filter.number] = filter;
		return true;
	}
	if (command == DvbApiDmxStop)
	{
		std::array<std::byte, 5> data {};
		if (!receiveExact(socket, data))
		{
			return false;
		}
		if (!acceptsMessage(messageId))
		{
			return true;
		}
		const auto demux = std::to_integer<std::uint8_t>(data[1]);
		const auto number = std::to_integer<std::uint8_t>(data[2]);
		const auto pid = readUint16(data, 3);
		const std::scoped_lock lock(_filterMutex);
		if (demux == 0xff)
		{
			_filters.clear();
		}
		else
		{
			const auto filter = _filters.find(number);
			if (filter != _filters.end()
				&& filter->second.demux == demux
				&& filter->second.pid == pid)
			{
				_filters.erase(filter);
			}
		}
		return true;
	}
	if (command == DvbApiCaSetPid)
	{
		std::array<std::byte, 9> data {};
		if (!receiveExact(socket, data))
		{
			return false;
		}
		if (!acceptsMessage(messageId))
		{
			return true;
		}
		qCDebug(oscamDvbApiLog)
			<< "Service" << _service.serviceId << "CA PID" << readUint32(data, 1)
			<< "index" << static_cast<std::int32_t>(readUint32(data, 5));
		_descrambler.setPid(
			static_cast<std::uint16_t>(readUint32(data, 1)),
			static_cast<std::int32_t>(readUint32(data, 5)));
		return true;
	}
	if (command == DvbApiCaSetDescrMode)
	{
		std::array<std::byte, 13> data {};
		if (!receiveExact(socket, data))
		{
			return false;
		}
		if (!acceptsMessage(messageId))
		{
			return true;
		}
		const auto index = readUint32(data, 1);
		const auto algorithm = readUint32(data, 5);
		_descrambler.setMode(index, algorithm);
		if (algorithm
				== static_cast<std::uint32_t>(
					DvbCsaDescrambler::Algorithm::CsaAlternate)
			&& !_descrambler.alternateCsaSupported())
		{
			qCWarning(oscamDvbApiLog)
				<< "Alternate CSA requested, but libdvbcsa lacks"
				<< "an extended ECM key-schedule entry point";
		}
		return true;
	}
	if (command == DvbApiCaSetDescr)
	{
		std::array<std::byte, 17> data {};
		if (!receiveExact(socket, data))
		{
			return false;
		}
		if (!acceptsMessage(messageId))
		{
			return true;
		}
		const auto index = readUint32(data, 1);
		const auto parity = readUint32(data, 5);
		qCDebug(oscamDvbApiLog)
			<< "Service" << _service.serviceId << "control word for index" << index
			<< "parity" << parity;
		const auto controlWord = std::span<const std::byte, 8>(
			data.data() + 9,
			8);
		if (!_descrambler.setControlWord(index, parity, controlWord))
		{
			qCWarning(oscamDvbApiLog)
				<< "Ignored unsupported OSCam control word for index"
				<< index;
		}
		return true;
	}
	if (command == DvbApiCaSetDescrData)
	{
		std::array<std::byte, 17> header {};
		if (!receiveExact(socket, header))
		{
			return false;
		}
		const auto size = readUint32(header, 13);
		if (size > MaximumSectionSize || !receiveIgnored(socket, size))
		{
			return false;
		}
		return true;
	}
	if (command == DvbApiEcmInfo)
	{
		std::array<std::byte, 15> fixedData {};
		if (!receiveExact(socket, fixedData))
		{
			return false;
		}
		for (int stringIndex = 0; stringIndex < 4; ++stringIndex)
		{
			std::array<std::byte, 1> length {};
			if (!receiveExact(socket, length)
				|| !receiveIgnored(
					socket,
					std::to_integer<std::size_t>(length[0])))
			{
				return false;
			}
		}
		return receiveIgnored(socket, 1);
	}

	qCWarning(oscamDvbApiLog)
		<< "Unknown OSCam DVBAPI command"
		<< Qt::hex << command;
	return false;
}

void OscamDvbApiClient::resetConnectionState()
{
	_framingEnabled = false;
	_activeMessageId = 0;
	{
		const std::scoped_lock lock(_filterMutex);
		_filters.clear();
	}
	_descrambler.reset();
	{
		const std::scoped_lock lock(_programMapMutex);
		_sentCaPmt.clear();
	}
}

void OscamDvbApiClient::resetServiceState()
{
	_activeMessageId = 0;
	{
		const std::scoped_lock lock(_filterMutex);
		_filters.clear();
	}
	_descrambler.reset();
	_pendingTransportStream.clear();
	_transportStreamAligned = false;
	_sectionAssemblers.clear();
	{
		const std::scoped_lock lock(_programMapMutex);
		_programMap.clear();
		_caPmt.clear();
		_sentCaPmt.clear();
	}
}

bool OscamDvbApiClient::acceptsMessage(std::uint32_t messageId) const
{
	return !_framingEnabled
		|| messageId == 0
		|| messageId == _activeMessageId;
}

void OscamDvbApiClient::inspectTransportStream(
	std::span<const std::byte> transportStream)
{
	for (std::size_t offset = 0;
		offset + 188 <= transportStream.size();
		offset += 188)
	{
		inspectPacket(std::span<const std::byte, 188>(
			transportStream.data() + offset,
			188));
	}
}

void OscamDvbApiClient::inspectPacket(
	std::span<const std::byte, 188> packet)
{
	if (packet[0] != std::byte {0x47}
		|| (std::to_integer<unsigned int>(packet[1]) & 0x80U) != 0)
	{
		return;
	}
	const auto pid = static_cast<std::uint16_t>(
		((std::to_integer<unsigned int>(packet[1]) & 0x1fU) << 8)
		| std::to_integer<unsigned int>(packet[2]));
	if (!shouldInspectPid(pid))
	{
		return;
	}
	const auto adaptationControl =
		(std::to_integer<unsigned int>(packet[3]) >> 4) & 0x03U;
	if (adaptationControl != 1 && adaptationControl != 3)
	{
		return;
	}
	std::size_t offset = 4;
	if (adaptationControl == 3)
	{
		offset += 1 + std::to_integer<std::size_t>(packet[4]);
	}
	if (offset >= packet.size())
	{
		return;
	}

	const auto payload = packet.subspan(offset);
	const auto payloadUnitStart =
		(std::to_integer<unsigned int>(packet[1]) & 0x40U) != 0;
	if (!payloadUnitStart)
	{
		appendSectionData(pid, payload);
		return;
	}
	const auto pointer = std::to_integer<std::size_t>(payload[0]);
	if (pointer + 1 > payload.size())
	{
		_sectionAssemblers.erase(pid);
		return;
	}
	if (pointer > 0)
	{
		appendSectionData(pid, payload.subspan(1, pointer));
	}
	_sectionAssemblers.erase(pid);
	startSections(pid, payload.subspan(pointer + 1));
}

bool OscamDvbApiClient::shouldInspectPid(std::uint16_t pid)
{
	if (pid == _service.pmtPid)
	{
		return true;
	}
	const std::scoped_lock lock(_filterMutex);
	return std::ranges::any_of(
		_filters,
		[pid](const auto& entry)
		{
			return entry.second.pid == pid;
		});
}

void OscamDvbApiClient::appendSectionData(
	std::uint16_t pid,
	std::span<const std::byte> data)
{
	auto assembler = _sectionAssemblers.find(pid);
	if (assembler == _sectionAssemblers.end())
	{
		return;
	}
	auto& state = assembler->second;
	const auto remaining = state.expectedSize - state.data.size();
	const auto copied = std::min(remaining, data.size());
	state.data.insert(
		state.data.end(),
		data.begin(),
		data.begin() + static_cast<std::ptrdiff_t>(copied));
	if (state.data.size() != state.expectedSize)
	{
		return;
	}
	auto section = std::move(state.data);
	_sectionAssemblers.erase(assembler);
	processSection(pid, section);
	if (copied < data.size())
	{
		startSections(pid, data.subspan(copied));
	}
}

void OscamDvbApiClient::startSections(
	std::uint16_t pid,
	std::span<const std::byte> data)
{
	while (data.size() >= 3 && data[0] != std::byte {0xff})
	{
		const auto sectionSize = 3
			+ static_cast<std::size_t>(
				((std::to_integer<unsigned int>(data[1]) & 0x0fU) << 8)
				| std::to_integer<unsigned int>(data[2]));
		if (sectionSize < 3 || sectionSize > MaximumSectionSize)
		{
			return;
		}
		if (data.size() < sectionSize)
		{
			auto& assembler = _sectionAssemblers[pid];
			assembler.data.assign(data.begin(), data.end());
			assembler.expectedSize = sectionSize;
			return;
		}
		processSection(pid, data.first(sectionSize));
		data = data.subspan(sectionSize);
	}
}

void OscamDvbApiClient::processSection(
	std::uint16_t pid,
	std::span<const std::byte> section)
{
	if (pid == _service.pmtPid
		&& !section.empty()
		&& section[0] == std::byte {0x02})
	{
		updateProgramMap(section);
	}

	std::vector<Filter> matchingFilters;
	{
		const std::scoped_lock lock(_filterMutex);
		for (const auto& [number, filter] : _filters)
		{
			static_cast<void>(number);
			if (filter.pid == pid && sectionMatches(filter, section))
			{
				matchingFilters.push_back(filter);
			}
		}
	}
	for (const auto& filter : matchingFilters)
	{
		sendFilterData(filter, section);
	}
}

void OscamDvbApiClient::updateProgramMap(
	std::span<const std::byte> section)
{
	if (section.size() < 16
		|| readUint16(section, 3) != _service.serviceId
		|| (std::to_integer<unsigned int>(section[5]) & 0x01U) == 0)
	{
		return;
	}
	std::vector<std::byte> programMap(section.begin(), section.end());
	{
		const std::scoped_lock lock(_programMapMutex);
		if (_programMap == programMap)
		{
			return;
		}
		_programMap = std::move(programMap);
		_caPmt = createCaPmt(_programMap);
	}
	sendCaPmt();
}

void OscamDvbApiClient::sendClientInformation()
{
	const std::string name {"OpenTVViewer " OPENTV_VERSION " e1mk"};
	std::vector<std::byte> message;
	appendUint32(message, DvbApiClientInfo);
	appendUint16(message, SupportedProtocolVersion);
	message.push_back(static_cast<std::byte>(name.size()));
	message.insert(
		message.end(),
		reinterpret_cast<const std::byte *>(name.data()),
		reinterpret_cast<const std::byte *>(name.data() + name.size()));
	static_cast<void>(sendMessage(message));
}

void OscamDvbApiClient::sendCaPmt()
{
	if (!_serverReady)
	{
		return;
	}
	std::vector<std::byte> caPmt;
	{
		const std::scoped_lock lock(_programMapMutex);
		if (_caPmt.empty() || _caPmt == _sentCaPmt)
		{
			return;
		}
		caPmt = _caPmt;
		_sentCaPmt = caPmt;
	}

	std::vector<std::byte> message {
		std::byte {0x9f},
		std::byte {0x80},
		std::byte {0x32}
	};
	if (caPmt.size() < 0x80)
	{
		message.push_back(static_cast<std::byte>(caPmt.size()));
	}
	else if (caPmt.size() <= 0xff)
	{
		message.push_back(std::byte {0x81});
		message.push_back(static_cast<std::byte>(caPmt.size()));
	}
	else
	{
		message.push_back(std::byte {0x82});
		appendUint16(message, static_cast<std::uint16_t>(caPmt.size()));
	}
	message.insert(message.end(), caPmt.begin(), caPmt.end());
	const auto messageId = _nextMessageId.fetch_add(1);
	if (_framingEnabled)
	{
		_activeMessageId = messageId;
	}
	const auto sent = _framingEnabled
		? sendFramedMessage(message, messageId)
		: sendMessage(message);
	if (sent)
	{
		qCInfo(oscamDvbApiLog)
			<< "Sent CA-PMT for service" << _service.serviceId;
	}
	else
	{
		if (_activeMessageId == messageId)
		{
			_activeMessageId = 0;
		}
		const std::scoped_lock lock(_programMapMutex);
		if (_sentCaPmt == caPmt)
		{
			_sentCaPmt.clear();
		}
	}
}

void OscamDvbApiClient::sendFilterData(
	const Filter& filter,
	std::span<const std::byte> section)
{
	std::vector<std::byte> message;
	if (section.size() > MaximumSectionSize)
	{
		return;
	}
	message.reserve(6 + section.size());
	appendUint32(message, DvbApiFilterData);
	message.push_back(static_cast<std::byte>(filter.demux));
	message.push_back(static_cast<std::byte>(filter.number));
	message.insert(message.end(), section.begin(), section.end());
	if (_framingEnabled)
	{
		static_cast<void>(sendFramedMessage(message, filter.messageId));
	}
	else
	{
		static_cast<void>(sendMessage(message));
	}
}

bool OscamDvbApiClient::sendMessage(
	std::span<const std::byte> message)
{
	const std::scoped_lock lock(_socketMutex);
	if (_socket < 0)
	{
		return false;
	}
	return sendSocketMessage(_socket, message, _running);
}

bool OscamDvbApiClient::sendFramedMessage(
	std::span<const std::byte> message,
	std::uint32_t messageId)
{
	std::vector<std::byte> framedMessage;
	if (message.size() > framedMessage.max_size() - 5)
	{
		return false;
	}
	framedMessage.reserve(message.size() + 5);
	framedMessage.push_back(std::byte {0xa5});
	appendUint32(framedMessage, messageId);
	framedMessage.insert(
		framedMessage.end(),
		message.begin(),
		message.end());
	return sendMessage(framedMessage);
}

bool OscamDvbApiClient::sectionMatches(
	const Filter& filter,
	std::span<const std::byte> section)
{
	for (std::size_t index = 0; index < filter.value.size(); ++index)
	{
		const auto mask = std::to_integer<unsigned int>(filter.mask[index]);
		if (mask == 0)
		{
			continue;
		}
		const auto sectionIndex = index == 0 ? 0 : index + 2;
		if (sectionIndex >= section.size())
		{
			return false;
		}
		const auto value = std::to_integer<unsigned int>(filter.value[index]);
		const auto mode = std::to_integer<unsigned int>(filter.mode[index]);
		const auto sectionValue =
			std::to_integer<unsigned int>(section[sectionIndex]);
		if (((sectionValue ^ mode) & mask) != (value & mask))
		{
			return false;
		}
	}
	return true;
}

std::vector<std::byte> OscamDvbApiClient::createCaPmt(
	std::span<const std::byte> section) const
{
	const auto sectionLength = static_cast<std::size_t>(
		((std::to_integer<unsigned int>(section[1]) & 0x0fU) << 8)
		| std::to_integer<unsigned int>(section[2]));
	const auto sectionEnd = std::min(section.size(), sectionLength + 3);
	if (sectionEnd < 16)
	{
		return {};
	}
	const auto programInformationLength = static_cast<std::size_t>(
		((std::to_integer<unsigned int>(section[10]) & 0x0fU) << 8)
		| std::to_integer<unsigned int>(section[11]));
	const auto programInformationEnd = 12 + programInformationLength;
	if (programInformationEnd > sectionEnd - 4)
	{
		return {};
	}

	std::vector<std::byte> result;
	result.push_back(std::byte {0x03});
	appendUint16(result, _service.serviceId);
	result.push_back(static_cast<std::byte>(
		std::to_integer<unsigned int>(section[5]) & 0x3fU));

	std::vector<std::byte> programInformation {
		std::byte {0x01},
		std::byte {0x81},
		std::byte {0x08}
	};
	appendUint32(programInformation, _service.dvbNamespace);
	appendUint16(programInformation, _service.transportStreamId);
	appendUint16(programInformation, _service.originalNetworkId);
	programInformation.insert(
		programInformation.end(),
		{
			std::byte {0x83}, std::byte {0x01}, std::byte {_service.adapterIndex},
			std::byte {0x86}, std::byte {0x01}, std::byte {_service.adapterIndex},
			std::byte {0x87}, std::byte {0x01}, std::byte {_service.adapterIndex},
			std::byte {0x84}, std::byte {0x02}
		});
	appendUint16(programInformation, _service.pmtPid);
	appendDescriptors(
		programInformation,
		section.subspan(12, programInformationLength));
	appendUint16(
		result,
		static_cast<std::uint16_t>(programInformation.size()));
	result.insert(
		result.end(),
		programInformation.begin(),
		programInformation.end());

	for (std::size_t offset = programInformationEnd;
		offset + 5 <= sectionEnd - 4;)
	{
		const auto elementaryInformationLength = static_cast<std::size_t>(
			((std::to_integer<unsigned int>(section[offset + 3]) & 0x0fU) << 8)
			| std::to_integer<unsigned int>(section[offset + 4]));
		const auto nextOffset = offset + 5 + elementaryInformationLength;
		if (nextOffset > sectionEnd - 4)
		{
			return {};
		}
		result.push_back(section[offset]);
		appendUint16(
			result,
			static_cast<std::uint16_t>(
				readUint16(section, offset + 1) & 0x1fffU));
		std::vector<std::byte> elementaryInformation;
		appendDescriptors(
			elementaryInformation,
			section.subspan(offset + 5, elementaryInformationLength));
		if (elementaryInformation.empty())
		{
			appendUint16(result, 0);
		}
		else
		{
			appendUint16(
				result,
				static_cast<std::uint16_t>(
					elementaryInformation.size() + 1));
			result.push_back(std::byte {0x01});
			result.insert(
				result.end(),
				elementaryInformation.begin(),
				elementaryInformation.end());
		}
		offset = nextOffset;
	}
	return result;
}
