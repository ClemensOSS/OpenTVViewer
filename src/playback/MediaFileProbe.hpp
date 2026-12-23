#pragma once

#include <QString>
#include <QVector>

#include <cstdint>

struct MediaFileAudioStream
{
	// Position among the file's audio streams; backends select by it.
	int ordinal {};
	QString language;
	QString codec;
	QString title;
	int channels {};
};

struct MediaFileInformation
{
	bool valid {};
	QString error;
	// 188-byte MPEG transport stream, played through the timeshift path.
	bool transportStream {};
	// Zero when the length is unknown.
	std::int64_t durationMilliseconds {};
	bool hasVideo {};
	QVector<MediaFileAudioStream> audioStreams;
	QString title;
};

// Identifies a media file and its streams with libavformat.
[[nodiscard]] MediaFileInformation probeMediaFile(const QString& path);
// True for a file whose first packets are aligned 188-byte transport packets.
[[nodiscard]] bool isTransportStreamFile(const QString& path);
