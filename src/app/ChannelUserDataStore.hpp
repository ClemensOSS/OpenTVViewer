#pragma once

#include "Bouquet.hpp"
#include "Channel.hpp"
#include "SubtitleTrackSelection.hpp"

#include <QHash>
#include <QString>
#include <QStringList>

struct FavouritesLoadResult
{
	QStringList favourites;
	QVector<Bouquet> bouquets;
	QHash<QString, ChannelEntry> channelSnapshots;
	bool needsMigration {};
	QString error;
};

struct ChannelPreferencesLoadResult
{
	QHash<QString, QString> audioOverrides;
	QHash<QString, SubtitlePreference> subtitlePreferences;
	QString error;
};

class ChannelUserDataStore final
{
public:
	explicit ChannelUserDataStore(QString dataDirectory);

	[[nodiscard]] QString favouritesPath() const;
	[[nodiscard]] FavouritesLoadResult loadFavourites() const;
	// Writes the favourites and bouquets, and a snapshot of each channel
	// in them.
	[[nodiscard]] bool saveFavourites(
		const QStringList& favourites,
		const QVector<Bouquet>& bouquets,
		const QHash<QString, ChannelEntry>& channelSnapshots,
		QString& error) const;
	[[nodiscard]] ChannelPreferencesLoadResult loadChannelPreferences() const;
	[[nodiscard]] bool saveChannelPreferences(
		const QHash<QString, QString>& audioOverrides,
		const QHash<QString, SubtitlePreference>& subtitlePreferences,
		QString& error) const;

private:
	[[nodiscard]] QString channelPreferencesPath() const;

	QString _dataDirectory;
};
