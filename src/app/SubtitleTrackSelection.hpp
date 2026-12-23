#pragma once

#include "AudioTrackSelection.hpp"

#include <QString>
#include <QVector>

struct SubtitlePreference
{
	QString format;
	QString language;
	bool hardOfHearing {};
	int pid {-1};
	int subtitleType {};
	int compositionPageId {};
	int ancillaryPageId {};
	int teletextType {};
	int teletextMagazine {};
	int teletextPage {};

	bool operator==(const SubtitlePreference&) const = default;
};

[[nodiscard]] bool isDvbSubtitleStream(const ChannelStream& stream);
[[nodiscard]] bool isTeletextSubtitleStream(const ChannelStream& stream);
[[nodiscard]] QString subtitleTrackLabel(const ChannelStream& stream);
[[nodiscard]] SubtitlePreference subtitlePreferenceForStream(
	const ChannelStream& stream);
[[nodiscard]] QString subtitlePreferenceLabel(
	const SubtitlePreference& preference);
[[nodiscard]] const ChannelStream *selectPreferredSubtitleStream(
	const QVector<ChannelStream>& streams,
	const QString& preferenceMode);
[[nodiscard]] const ChannelStream *selectRememberedSubtitleStream(
	const QVector<ChannelStream>& streams,
	const SubtitlePreference& preference);
