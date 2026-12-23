#pragma once

#include "PlaybackBackend.hpp"

#include <cstddef>
#include <memory>
#include <span>
#include <string>

class QQuickItem;
class SubtitleItem;

class GStreamerPlaybackBackend final : public PlaybackBackend
{
public:
	using Event = PlaybackEvent;
	using EventCallback = PlaybackEventCallback;

	GStreamerPlaybackBackend();
	~GStreamerPlaybackBackend();
	GStreamerPlaybackBackend(const GStreamerPlaybackBackend&) = delete;
	GStreamerPlaybackBackend& operator=(const GStreamerPlaybackBackend&) = delete;

	[[nodiscard]] static std::string initializeQtQuickVideo();
	[[nodiscard]] bool start(
		const PlaybackServiceSelection& service,
		EventCallback eventCallback,
		PlaybackSubtitleAvailabilityCallback subtitleAvailabilityCallback) override;
	void push(std::span<const std::byte> transportStream) override;
	[[nodiscard]] std::size_t inputCapacity() const override;
	[[nodiscard]] PlaybackDiagnostics diagnostics() const override;
	[[nodiscard]] PlaybackAudioSwitchMode audioSwitchMode() const override;
	[[nodiscard]] bool selectSubtitleStream(
		std::optional<PlaybackSubtitleSelection> selection) override;
	void setSubtitleStreams(
		std::span<const PlaybackSubtitleSelection> streams) override;
	void setHardwareDecoderPreference(
		const HardwareDecoderPreference& preference) override;
	void setVolume(double volume) override;
	void holdPresentation() override;
	[[nodiscard]] std::optional<std::int64_t> mediaPositionMilliseconds() const override;
	void stop() override;
	void setVideoItem(QQuickItem *videoItem);
	void setToneMappingEnabled(bool enabled);
	void setSubtitleItem(SubtitleItem *subtitleItem);

private:
	class Impl;
	std::unique_ptr<Impl> _impl;
	QQuickItem *_videoItem {};
	SubtitleItem *_subtitleItem {};
};
