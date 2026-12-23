#include "SubtitleStreamEngine.hpp"

#include <algorithm>
#include <iterator>

bool SubtitleStreamEngine::sameStream(
	const PlaybackSubtitleSelection& left,
	const PlaybackSubtitleSelection& right)
{
	return left == right;
}

std::unique_ptr<SubtitleStreamEngine::StreamState>
SubtitleStreamEngine::createStream(
	const PlaybackSubtitleSelection& selection)
{
	if (selection.pid < 0 || selection.pid >= 0x1fff)
	{
		return {};
	}
	auto stream = std::make_unique<StreamState>();
	stream->selection = selection;
	stream->extractor.reset(selection.pid);
	const auto ready = selection.teletext
		? stream->teletextDecoder.reset(selection.teletextPage)
		: stream->dvbDecoder.reset(
			selection.compositionPageId,
			selection.ancillaryPageId);
	if (!ready)
	{
		return {};
	}
	return stream;
}

std::vector<SubtitleCue> SubtitleStreamEngine::decode(
	StreamState& stream,
	std::span<const std::byte> transportStream,
	std::int64_t fallbackTimestampMicroseconds)
{
	std::vector<SubtitleCue> cues;
	for (auto& packet : stream.extractor.push(transportStream))
	{
		std::vector<SubtitleCue> decodedCues;
		const auto timestamp =
			packet.presentationTimestampMicroseconds.value_or(
				fallbackTimestampMicroseconds);
		if (stream.selection.teletext)
		{
			decodedCues = stream.teletextDecoder.decode(
				packet.payload,
				timestamp);
		}
		else if (auto cue = stream.dvbDecoder.decode(packet.payload, timestamp))
		{
			decodedCues.push_back(std::move(*cue));
		}
		for (const auto& cue : decodedCues)
		{
			stream.hasProducedVisibleCue =
				stream.hasProducedVisibleCue
				|| subtitleCueHasVisibleContent(cue);
			stream.cues.push_back(cue);
			while (stream.cues.size() > MaximumCuesPerStream)
			{
				stream.cues.pop_front();
			}
		}
		cues.insert(
			cues.end(),
			std::make_move_iterator(decodedCues.begin()),
			std::make_move_iterator(decodedCues.end()));
	}
	return cues;
}

std::vector<PlaybackSubtitleSelection> SubtitleStreamEngine::setStreamsLocked(
	std::span<const PlaybackSubtitleSelection> streams)
{
	std::vector<std::unique_ptr<StreamState>> preparedStreams;
	std::vector<PlaybackSubtitleSelection> newlyAvailableStreams;
	preparedStreams.reserve(streams.size());
	for (const auto& selection : streams)
	{
		const auto duplicate = std::ranges::any_of(
			preparedStreams,
			[&selection](const auto& stream)
			{
				return sameStream(stream->selection, selection);
			});
		if (duplicate)
		{
			continue;
		}
		auto existing = std::ranges::find_if(
			_streams,
			[&selection](const auto& stream)
			{
				return stream != nullptr
					&& sameStream(stream->selection, selection);
			});
		if (existing != _streams.end())
		{
			preparedStreams.push_back(std::move(*existing));
			continue;
		}
		auto stream = createStream(selection);
		if (stream == nullptr)
		{
			continue;
		}
		const auto bootstrapTransportStream =
			_bootstrapBuffer.snapshot(selection.pid);
		(void)decode(*stream, bootstrapTransportStream, 0);
		if (stream->hasProducedVisibleCue)
		{
			newlyAvailableStreams.push_back(selection);
		}
		preparedStreams.push_back(std::move(stream));
	}
	_streams = std::move(preparedStreams);
	return newlyAvailableStreams;
}

void SubtitleStreamEngine::reset(const PlaybackServiceSelection& service)
{
	const std::scoped_lock lock {_mutex};
	_selectedStream = service.subtitleStream;
	_streams.clear();
	_bootstrapBuffer.clear();
	_bootstrapBuffer.ignorePid(service.videoPid);
	_bootstrapBuffer.ignorePid(service.pcrPid);
	_bootstrapBuffer.ignorePid(service.audioPid);
	for (const auto pid : service.audioPids)
	{
		_bootstrapBuffer.ignorePid(pid);
	}
	(void)setStreamsLocked(service.subtitleStreams);
}

std::vector<PlaybackSubtitleSelection> SubtitleStreamEngine::setStreams(
	std::span<const PlaybackSubtitleSelection> streams)
{
	const std::scoped_lock lock {_mutex};
	return setStreamsLocked(streams);
}

SubtitleStreamPushResult SubtitleStreamEngine::push(
	std::span<const std::byte> transportStream,
	std::int64_t fallbackTimestampMicroseconds)
{
	const std::scoped_lock lock {_mutex};
	_bootstrapBuffer.push(transportStream);
	SubtitleStreamPushResult result;
	for (auto& stream : _streams)
	{
		const auto wasAvailable = stream->hasProducedVisibleCue;
		auto cues = decode(
			*stream,
			transportStream,
			fallbackTimestampMicroseconds);
		if (!wasAvailable && stream->hasProducedVisibleCue)
		{
			result.newlyAvailableStreams.push_back(stream->selection);
		}
		if (_selectedStream
			&& sameStream(stream->selection, *_selectedStream))
		{
			result.selectedCues.insert(
				result.selectedCues.end(),
				std::make_move_iterator(cues.begin()),
				std::make_move_iterator(cues.end()));
		}
	}
	return result;
}

SubtitleStreamSelectionResult SubtitleStreamEngine::select(
	std::optional<PlaybackSubtitleSelection> selection,
	std::optional<std::int64_t> currentTimestampMicroseconds)
{
	const std::scoped_lock lock {_mutex};
	_selectedStream = selection;
	SubtitleStreamSelectionResult result;
	if (!selection)
	{
		return result;
	}
	const auto stream = std::ranges::find_if(
		_streams,
		[&selection](const auto& candidate)
		{
			return sameStream(candidate->selection, *selection);
		});
	if (stream == _streams.end())
	{
		result.ready = false;
		return result;
	}
	for (const auto& cue : (*stream)->cues)
	{
		const auto cueStart = subtitleCueStartTimestampMicroseconds(cue);
		if (cue.presentationTimestampMicroseconds <= 0
			|| (currentTimestampMicroseconds
				&& cueStart <= *currentTimestampMicroseconds))
		{
			result.currentCue = cue;
		}
		else
		{
			result.futureCues.push_back(cue);
		}
	}
	if (result.currentCue)
	{
		const auto expiryTimestamp = result.currentCue->type
			== SubtitleCueType::Text
			? std::optional<std::int64_t> {}
			: currentTimestampMicroseconds;
		if (!prepareSubtitleCueForImmediateDisplay(
				*result.currentCue,
				expiryTimestamp))
		{
			result.currentCue.reset();
		}
	}
	return result;
}

void SubtitleStreamEngine::clear()
{
	const std::scoped_lock lock {_mutex};
	_selectedStream.reset();
	_streams.clear();
	_bootstrapBuffer.clear();
}
