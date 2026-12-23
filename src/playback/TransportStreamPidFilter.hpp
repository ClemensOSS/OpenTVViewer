#pragma once

#include "PlaybackBackendTypes.hpp"
#include "VideoRandomAccess.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

enum class TransportStreamStartMode
{
	Immediate,
	VideoPayloadUnit,
	VideoRandomAccess
};

class TransportStreamPidFilter final
{
public:
	// With keepAudioBeforeVideoStart, audio (and other non-video streams)
	// that arrives while waiting for the video start is passed on after the
	// programme tables, from the start of each stream's next PES packet, so
	// a decoder has the audio the stream carries ahead of the picture.
	void reset(
		const PlaybackServiceSelection& service,
		TransportStreamStartMode startMode =
			TransportStreamStartMode::Immediate,
		bool keepAudioBeforeVideoStart = false);
	[[nodiscard]] bool enabled() const;
	[[nodiscard]] bool allows(int pid) const;
	[[nodiscard]] bool waitingForVideoStart() const;
	[[nodiscard]] std::vector<std::byte> filter(
		std::span<const std::byte> data);
	// Returns and clears an incomplete trailing packet held for the next
	// call. A caller that stops filtering must forward these bytes ahead of
	// its next input, or the packet split across the two calls is lost.
	[[nodiscard]] std::vector<std::byte> takePendingBytes();
	void allowAudio(int pid);
	void allowStream(int pid);

private:
	static constexpr std::size_t PacketSize = 188;
	static constexpr std::uint8_t SyncByte = 0x47;
	static constexpr std::size_t MaximumStartupStreamBytes = 4U * 1024U * 1024U;

	void allow(int pid);
	[[nodiscard]] std::array<std::uint8_t, PacketSize> programAssociation(
		const std::uint8_t *source) const;
	[[nodiscard]] bool isVideoStart(const std::uint8_t *packet) const;
	void appendStartup(
		std::vector<std::byte>& destination,
		const std::uint8_t *videoPacket) const;
	void rememberProgramTable(
		std::vector<std::uint8_t>& table,
		const std::uint8_t *packet);
	void appendPacket(
		std::vector<std::byte>& destination,
		const std::uint8_t *packet) const;

	std::array<bool, 8192> _allowed {};
	std::vector<std::uint8_t> _pending;
	std::vector<std::uint8_t> _startupPat;
	std::vector<std::uint8_t> _startupPmt;
	std::vector<std::uint8_t> _startupStreams;
	std::array<bool, 8192> _startupStreamBegun {};
	std::uint64_t _consumedBytes {};
	std::uint64_t _videoStartSkipBytes {};
	bool _keepAudioBeforeVideoStart {};
	mutable std::mutex _mutex;
	int _serviceId {};
	int _pmtPid {-1};
	int _videoPid {-1};
	VideoCodec _videoCodec {VideoCodec::Unknown};
	TransportStreamStartMode _startMode {
		TransportStreamStartMode::Immediate
	};
	bool _enabled {};
	bool _waitingForVideoStart {};
};
