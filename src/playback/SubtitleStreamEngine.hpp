#pragma once

#include "DvbSubtitleDecoder.hpp"
#include "PlaybackBackendTypes.hpp"
#include "TeletextSubtitleDecoder.hpp"
#include "TransportStreamSubtitleExtractor.hpp"

#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

struct SubtitleStreamSelectionResult
{
	std::optional<SubtitleCue> currentCue;
	std::vector<SubtitleCue> futureCues;
	bool ready {true};
};

struct SubtitleStreamPushResult
{
	std::vector<SubtitleCue> selectedCues;
	std::vector<PlaybackSubtitleSelection> newlyAvailableStreams;
};

class SubtitleStreamEngine final
{
public:
	void reset(const PlaybackServiceSelection& service);
	[[nodiscard]] std::vector<PlaybackSubtitleSelection> setStreams(
		std::span<const PlaybackSubtitleSelection> streams);
	[[nodiscard]] SubtitleStreamPushResult push(
		std::span<const std::byte> transportStream,
		std::int64_t fallbackTimestampMicroseconds);
	[[nodiscard]] SubtitleStreamSelectionResult select(
		std::optional<PlaybackSubtitleSelection> selection,
		std::optional<std::int64_t> currentTimestampMicroseconds);
	void clear();

private:
	static constexpr std::size_t MaximumCuesPerStream = 16;

	struct StreamState
	{
		PlaybackSubtitleSelection selection;
		DvbSubtitleDecoder dvbDecoder;
		TeletextSubtitleDecoder teletextDecoder;
		TransportStreamSubtitleExtractor extractor;
		std::deque<SubtitleCue> cues;
		bool hasProducedVisibleCue {};
	};

	[[nodiscard]] static bool sameStream(
		const PlaybackSubtitleSelection& left,
		const PlaybackSubtitleSelection& right);
	[[nodiscard]] std::unique_ptr<StreamState> createStream(
		const PlaybackSubtitleSelection& selection);
	[[nodiscard]] std::vector<SubtitleCue> decode(
		StreamState& stream,
		std::span<const std::byte> transportStream,
		std::int64_t fallbackTimestampMicroseconds);
	[[nodiscard]] std::vector<PlaybackSubtitleSelection> setStreamsLocked(
		std::span<const PlaybackSubtitleSelection> streams);

	mutable std::mutex _mutex;
	TransportStreamSubtitleBootstrapBuffer _bootstrapBuffer;
	std::vector<std::unique_ptr<StreamState>> _streams;
	std::optional<PlaybackSubtitleSelection> _selectedStream;
};
