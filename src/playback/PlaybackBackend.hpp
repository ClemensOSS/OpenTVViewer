#pragma once

#include "HardwareDecoderDevice.hpp"
#include "PlaybackBackendTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <limits>
#include <span>

enum class PlaybackAudioSwitchMode
{
	InPlace,
	Restart
};

class PlaybackBackend
{
public:
	virtual ~PlaybackBackend() = default;

	[[nodiscard]] virtual bool start(
		const PlaybackServiceSelection& service,
		PlaybackEventCallback eventCallback,
		PlaybackSubtitleAvailabilityCallback subtitleAvailabilityCallback) = 0;
	virtual void push(std::span<const std::byte> transportStream) = 0;
	[[nodiscard]] virtual std::size_t inputCapacity() const
	{
		return std::numeric_limits<std::size_t>::max();
	}
	[[nodiscard]] virtual PlaybackDiagnostics diagnostics() const = 0;
	[[nodiscard]] virtual PlaybackAudioSwitchMode audioSwitchMode() const = 0;
	[[nodiscard]] virtual bool selectAudioPid(int)
	{
		return false;
	}
	[[nodiscard]] virtual bool selectSubtitleStream(
		std::optional<PlaybackSubtitleSelection>)
	{
		return false;
	}
	virtual void setSubtitleStreams(
		std::span<const PlaybackSubtitleSelection>)
	{
	}
	virtual void setHardwareDecoderPreference(
		const HardwareDecoderPreference& preference) = 0;
	virtual void setVolume(double volume) = 0;
	// Development hook: behave as if the audio output failed.
	virtual void simulateAudioOutputFailure()
	{
	}
	// Keeps the current picture and silences audio for the rest of this
	// session, for example while timeshift playback is paused. A held session
	// is not resumed: the controller restarts playback at the paused position.
	virtual void holdPresentation() = 0;
	// Position of the presented media in a file session, in milliseconds
	// from the start of the file, when the backend knows it.
	[[nodiscard]] virtual std::optional<std::int64_t> mediaPositionMilliseconds() const
	{
		return std::nullopt;
	}
	virtual void stop() = 0;
};
