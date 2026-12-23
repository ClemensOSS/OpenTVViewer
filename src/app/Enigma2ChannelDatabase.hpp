#pragma once

#include "Channel.hpp"

#include <QString>
#include <QVector>

#include <functional>

struct ChannelDatabaseLoadResult
{
	QVector<ChannelEntry> entries;
	QString error;
};

class Enigma2ChannelDatabase
{
public:
	using SatelliteNameLookup = std::function<QString(int)>;

	[[nodiscard]] static ChannelDatabaseLoadResult load(
		const QString& path,
		const SatelliteNameLookup& satelliteName);
	[[nodiscard]] static bool save(
		const QString& path,
		const QVector<ChannelEntry>& entries,
		QString& error);
};
