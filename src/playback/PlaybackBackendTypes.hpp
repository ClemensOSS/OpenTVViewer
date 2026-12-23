#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

enum class PlaybackEvent
{
	Starting,
	Playing,
	VideoReady,
	// The display aspect ratio changed after VideoReady, for example on a
	// 4:3/16:9 switch; carries the new ratio and does not change status.
	VideoAspectRatioChanged,
	AudioReady,
	// A file reached its end and everything decoded was presented.
	EndOfStream,
	Stopped,
	Error
};

enum class PlaybackStartAlignment
{
	Immediate,
	VideoPayloadUnit,
	VideoRandomAccess
};

struct PlaybackSubtitleSelection
{
	int pid {-1};
	int compositionPageId {};
	int ancillaryPageId {};
	bool teletext {};
	int teletextPage {};

	bool operator==(const PlaybackSubtitleSelection&) const = default;
};

struct PlaybackServiceSelection
{
	int serviceId {};
	int pmtPid {-1};
	int pcrPid {-1};
	int videoPid {-1};
	// The PMT stream_type of the video stream; 0 when unknown.
	int videoStreamType {};
	int audioPid {-1};
	std::optional<PlaybackSubtitleSelection> subtitleStream;
	std::vector<int> audioPids;
	std::vector<int> streamPids;
	std::vector<PlaybackSubtitleSelection> subtitleStreams;
	bool expectsVideo {true};
	PlaybackStartAlignment startAlignment {PlaybackStartAlignment::Immediate};
	bool previewFirstFrame {};
	bool previewOnly {};
	// Input arrives in real time from the tuner, rather than from the
	// timeshift buffer, which delivers it ahead of presentation.
	bool liveInput {};
	// Input after the start position is already stored and can be fed
	// faster than real time: a file, or timeshift well behind live. Playback
	// then starts with less decoded ahead.
	bool storedInputAhead {};
	// Input bytes before the picture playback should start from. Stored
	// input starts this much earlier so the audio the stream carries ahead
	// of that picture is there too; video before it is skipped.
	std::uint64_t videoStartSkipBytes {};
	// A media file the backend reads and demultiplexes itself, instead of
	// pushed transport-stream input. audioPid then selects the n-th audio
	// stream of the file (0-based); negative selects the default.
	std::string filePath;
	std::int64_t fileStartMilliseconds {};
	bool expectsAudio {true};
};

struct PlaybackDiagnostics
{
	std::string backend;
	std::string codec;
	std::string profile;
	std::string decoder;
	std::string decodingDevice;
	std::string pixelFormat;
	std::string colorSpace;
	std::string colorRange;
	std::string scanType;
	std::string renderingPath;
	std::string audioCodec;
	std::string audioDecoder;
	std::string audioFormat;
	std::string audioOutput;
	std::string audioSinkStatistics;
	std::string inputQueueStatistics;
	std::string videoQueueStatistics;
	std::string audioQueueStatistics;
	int decodedWidth {};
	int decodedHeight {};
	double frameRate {};
	std::uint64_t decodedFrames {};
	std::uint64_t renderedFrames {};
	std::uint64_t decodedAudioFrames {};
	std::uint64_t audioTimestampJumps {};
	std::uint64_t audioDiscontinuities {};
	std::uint64_t audioGapBuffers {};
	std::uint64_t audioCorruptedBuffers {};
	double lastAudioTimestampJumpMilliseconds {};
	bool hardwareDecoding {};
	bool hardwareDecodingKnown {};
};

using PlaybackEventCallback =
	std::function<void(PlaybackEvent, std::string, double)>;
using PlaybackSubtitleAvailabilityCallback =
	std::function<void(PlaybackSubtitleSelection)>;
