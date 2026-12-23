#pragma once

#include "PlaybackBackend.hpp"

#include <cstddef>
#include <memory>
#include <span>

class FfmpegVideoItem;
class SubtitleItem;

class FFmpegPlaybackBackend final : public PlaybackBackend
{
public:
	FFmpegPlaybackBackend();
	~FFmpegPlaybackBackend();
	FFmpegPlaybackBackend(const FFmpegPlaybackBackend&) = delete;
	FFmpegPlaybackBackend& operator=(const FFmpegPlaybackBackend&) = delete;

	[[nodiscard]] bool start(
		const PlaybackServiceSelection& service,
		PlaybackEventCallback eventCallback,
		PlaybackSubtitleAvailabilityCallback subtitleAvailabilityCallback) override;
	void push(std::span<const std::byte> transportStream) override;
	[[nodiscard]] std::size_t inputCapacity() const override;
	[[nodiscard]] PlaybackDiagnostics diagnostics() const override;
	[[nodiscard]] PlaybackAudioSwitchMode audioSwitchMode() const override;
	[[nodiscard]] bool selectAudioPid(int pid) override;
	[[nodiscard]] bool selectSubtitleStream(
		std::optional<PlaybackSubtitleSelection> selection) override;
	void setSubtitleStreams(
		std::span<const PlaybackSubtitleSelection> streams) override;
	void setHardwareDecoderPreference(
		const HardwareDecoderPreference& preference) override;
	void setVolume(double volume) override;
	void holdPresentation() override;
	void simulateAudioOutputFailure() override;
	[[nodiscard]] std::optional<std::int64_t> mediaPositionMilliseconds() const override;
	void stop() override;
	void setVideoItem(FfmpegVideoItem *videoItem);
	void setSubtitleItem(SubtitleItem *subtitleItem);

private:
	class Impl;
	std::unique_ptr<Impl> _impl;
	FfmpegVideoItem *_videoItem {};
	SubtitleItem *_subtitleItem {};
};
