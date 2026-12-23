#include "SubtitleTrackSelection.hpp"

#include <cassert>

int main()
{
	const QVector<ChannelStream> streams {
		{
			.pid = 201,
			.streamType = 0x06,
			.kind = QStringLiteral("subtitle"),
			.description = QStringLiteral("DVB subtitles"),
			.language = QStringLiteral("eng"),
			.subtitleType = 0x10,
			.compositionPageId = 1,
			.ancillaryPageId = 1
		},
		{
			.pid = 202,
			.streamType = 0x06,
			.kind = QStringLiteral("teletext"),
			.description = QStringLiteral("Teletext"),
			.language = QStringLiteral("nld"),
			.teletextType = 0x02,
			.teletextMagazine = 8,
			.teletextPage = 0x88
		},
		{
			.pid = 203,
			.streamType = 0x06,
			.kind = QStringLiteral("subtitle"),
			.description = QStringLiteral("DVB subtitles"),
			.language = QStringLiteral("nld"),
			.subtitleType = 0x20,
			.compositionPageId = 2,
			.ancillaryPageId = 2
		}
	};

	assert(isDvbSubtitleStream(streams[0]));
	assert(isTeletextSubtitleStream(streams[1]));
	assert(subtitleTrackLabel(streams[1])
		== QStringLiteral("nld · Teletext subtitles · page 888"));
	assert(subtitleTrackLabel(streams[2]).contains(
		QStringLiteral("hard of hearing")));

	assert(selectPreferredSubtitleStream(streams, QStringLiteral("off"))
		== nullptr);
	assert(selectPreferredSubtitleStream(
		streams,
		QStringLiteral("preferDvb"))->pid == 201);
	assert(selectPreferredSubtitleStream(
		streams,
		QStringLiteral("preferTeletext"))->pid == 202);

	const QVector<ChannelStream> onlyTeletext {streams[1]};
	assert(selectPreferredSubtitleStream(
		onlyTeletext,
		QStringLiteral("preferDvb"))->pid == 202);

	auto remembered = subtitlePreferenceForStream(streams[2]);
	const QVector<ChannelStream> updatedStreams {
		{
			.pid = 303,
			.streamType = 0x06,
			.kind = QStringLiteral("subtitle"),
			.description = QStringLiteral("DVB subtitles"),
			.language = QStringLiteral("nld"),
			.subtitleType = 0x20,
			.compositionPageId = 12,
			.ancillaryPageId = 12
		},
		{
			.pid = 304,
			.streamType = 0x06,
			.kind = QStringLiteral("subtitle"),
			.description = QStringLiteral("DVB subtitles"),
			.language = QStringLiteral("eng"),
			.subtitleType = 0x10,
			.compositionPageId = 2,
			.ancillaryPageId = 2
		}
	};
	const auto *semanticMatch = selectRememberedSubtitleStream(
		updatedStreams,
		remembered);
	assert(semanticMatch != nullptr);
	assert(semanticMatch->pid == 303);
	assert(subtitlePreferenceLabel(remembered)
		== QStringLiteral("nld · DVB subtitles · hard of hearing"));
	assert(subtitlePreferenceLabel(subtitlePreferenceForStream(streams[1]))
		== QStringLiteral("nld · Teletext subtitles · page 888"));
	assert(subtitlePreferenceLabel(
		SubtitlePreference {.format = QStringLiteral("off")})
		== QStringLiteral("Off"));

	return 0;
}
