#pragma once

#include "Bouquet.hpp"
#include "Channel.hpp"
#include "ChannelUserDataStore.hpp"
#include "Enigma2ChannelDatabase.hpp"
#include "StreamChannels.hpp"
#include "SubtitleTrackSelection.hpp"

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

// The applied channel data and its files: the channel list (tuner channels
// in an Enigma2 database, stream channels and their sources in a JSON file
// of their own), the bouquets and the per-channel audio and subtitle choices.
// Lookups by identity use an index. Editors stage their changes elsewhere
// and commit them here; save functions return an error message, empty on
// success.
class ChannelCatalog final
{
public:
	ChannelCatalog(QString channelDatabasePath, QString dataDirectory);

	// Channels.
	[[nodiscard]] const QVector<ChannelEntry>& channels() const;
	void setChannels(QVector<ChannelEntry> channels);
	[[nodiscard]] std::optional<ChannelEntry> channel(const QString& identity) const;
	[[nodiscard]] bool contains(const QString& identity) const;
	// The identity of channels()[index].
	[[nodiscard]] const QString& identityAt(qsizetype index) const;

	// Where the stream channels come from.
	[[nodiscard]] const QVector<StreamSource>& streamSources() const;
	void setStreamSources(QVector<StreamSource> sources);
	[[nodiscard]] const StreamSource *streamSource(const QString& id) const;

	// Favourites, in their order; they number the channels. May name
	// channels that are not in the list.
	[[nodiscard]] const QStringList& favourites() const;
	void setFavourites(QStringList favourites);
	// Bouquets, in their order, independent of the favourites; may be none.
	[[nodiscard]] const QVector<Bouquet>& bouquets() const;
	void setBouquets(QVector<Bouquet> bouquets);
	// The favourites that are in the channel list.
	[[nodiscard]] QStringList availableFavourites() const;
	// The last saved copy of a favourite, for one that left the list.
	[[nodiscard]] std::optional<ChannelEntry> favouriteSnapshot(const QString& identity) const;

	// Per-channel choices.
	[[nodiscard]] const QHash<QString, QString>& audioOverrides() const;
	[[nodiscard]] QHash<QString, QString>& audioOverrides();
	[[nodiscard]] const QHash<QString, SubtitlePreference>& subtitlePreferences() const;
	[[nodiscard]] QHash<QString, SubtitlePreference>& subtitlePreferences();

	// Files.
	[[nodiscard]] QString dataDirectory() const;
	[[nodiscard]] QString favouritesPath() const;
	[[nodiscard]] QString loadChannels(const Enigma2ChannelDatabase::SatelliteNameLookup& satelliteName);
	// Sets needsMigration when the favourites file must be written again in
	// the current format.
	[[nodiscard]] QString loadFavourites(bool& needsMigration);
	[[nodiscard]] QString loadPreferences();
	// Saves tuner channels to the Enigma2 database and stream channels with
	// the stream sources to their file.
	[[nodiscard]] QString saveChannels(const QVector<ChannelEntry>& channels) const;
	[[nodiscard]] QString streamChannelsPath() const;
	// Saves the favourites and bouquets, with a snapshot of each of their
	// channels among the given channels.
	[[nodiscard]] QString saveFavourites(const QVector<ChannelEntry>& channels);
	[[nodiscard]] QString savePreferences() const;

private:
	QString _channelDatabasePath;
	QString _dataDirectory;
	ChannelUserDataStore _store;
	QVector<ChannelEntry> _channels;
	QVector<StreamSource> _streamSources;
	bool _streamChannelsUnreadable {};
	QStringList _identities;
	QHash<QString, qsizetype> _indexes;
	QVector<Bouquet> _bouquets;
	QStringList _favourites;
	QHash<QString, ChannelEntry> _favouriteSnapshots;
	QHash<QString, QString> _audioOverrides;
	QHash<QString, SubtitlePreference> _subtitlePreferences;
};
