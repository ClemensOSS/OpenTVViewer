#pragma once

#include "ChannelStream.hpp"

#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVector>

[[nodiscard]] QString audioCodecKey(const ChannelStream& stream);
[[nodiscard]] QString audioCodecLabel(const ChannelStream& stream);
[[nodiscard]] QString audioTrackKey(const ChannelStream& stream);
[[nodiscard]] QString audioTrackLabel(const ChannelStream& stream);
[[nodiscard]] QStringList audioPreferenceKeys(const ChannelStream& stream);
[[nodiscard]] QString audioPreferenceLabel(const QString& key);
[[nodiscard]] QString audioPreferenceCategory(const QString& key);
[[nodiscard]] bool audioStreamMatchesPreference(
	const ChannelStream& stream,
	const QString& preference);
[[nodiscard]] const ChannelStream *selectAudioStream(
	const QVector<ChannelStream>& streams,
	const QStringList& preferences,
	const QString& channelOverride = {});
[[nodiscard]] QVariantList audioTrackOptions(
	const QVector<ChannelStream>& streams,
	const QStringList& preferences,
	const QString& channelOverride);
