#include "ChannelCatalog.hpp"

#include <QFile>
#include <QSet>

#include <algorithm>

#include <utility>

ChannelCatalog::ChannelCatalog(QString channelDatabasePath, QString dataDirectory)
	: _channelDatabasePath(std::move(channelDatabasePath)),
	  _dataDirectory(dataDirectory),
	  _store(std::move(dataDirectory))
{
}

const QVector<ChannelEntry>& ChannelCatalog::channels() const
{
	return _channels;
}

void ChannelCatalog::setChannels(QVector<ChannelEntry> channels)
{
	// Lookups run on the GUI thread several times a second for each window;
	// index the channels by identity once per change.
	_channels = std::move(channels);
	_identities.clear();
	_identities.reserve(_channels.size());
	_indexes.clear();
	_indexes.reserve(_channels.size());
	for (qsizetype index = 0; index < _channels.size(); ++index)
	{
		auto identity = channelIdentity(_channels[index]);
		// The first entry wins, as with a linear search.
		if (!_indexes.contains(identity))
		{
			_indexes.insert(identity, index);
		}
		_identities.push_back(std::move(identity));
	}
}

std::optional<ChannelEntry> ChannelCatalog::channel(const QString& identity) const
{
	const auto index = _indexes.constFind(identity);
	if (index == _indexes.cend())
	{
		return std::nullopt;
	}
	return _channels[*index];
}

bool ChannelCatalog::contains(const QString& identity) const
{
	return _indexes.contains(identity);
}

const QString& ChannelCatalog::identityAt(qsizetype index) const
{
	return _identities[index];
}

const QVector<Bouquet>& ChannelCatalog::bouquets() const
{
	return _bouquets;
}

void ChannelCatalog::setBouquets(QVector<Bouquet> bouquets)
{
	_bouquets = std::move(bouquets);
}

const QStringList& ChannelCatalog::favourites() const
{
	return _favourites;
}

void ChannelCatalog::setFavourites(QStringList favourites)
{
	_favourites = std::move(favourites);
}

QStringList ChannelCatalog::availableFavourites() const
{
	QStringList result;
	result.reserve(_favourites.size());
	for (const auto& identity : _favourites)
	{
		if (contains(identity))
		{
			result.push_back(identity);
		}
	}
	return result;
}

std::optional<ChannelEntry> ChannelCatalog::favouriteSnapshot(const QString& identity) const
{
	const auto snapshot = _favouriteSnapshots.constFind(identity);
	return snapshot != _favouriteSnapshots.cend() ? std::optional {*snapshot} : std::nullopt;
}

const QHash<QString, QString>& ChannelCatalog::audioOverrides() const
{
	return _audioOverrides;
}

QHash<QString, QString>& ChannelCatalog::audioOverrides()
{
	return _audioOverrides;
}

const QHash<QString, SubtitlePreference>& ChannelCatalog::subtitlePreferences() const
{
	return _subtitlePreferences;
}

QHash<QString, SubtitlePreference>& ChannelCatalog::subtitlePreferences()
{
	return _subtitlePreferences;
}

QString ChannelCatalog::dataDirectory() const
{
	return _dataDirectory;
}

QString ChannelCatalog::favouritesPath() const
{
	return _store.favouritesPath();
}

QString ChannelCatalog::loadChannels(const Enigma2ChannelDatabase::SatelliteNameLookup& satelliteName)
{
	auto result = Enigma2ChannelDatabase::load(_channelDatabasePath, satelliteName);
	auto streams = StreamChannelDatabase::load(streamChannelsPath());
	if (!result.error.isEmpty())
	{
		return result.error;
	}
	// An unreadable stream file is kept as it is: saving the channels then
	// fails instead of replacing it.
	_streamChannelsUnreadable = !streams.error.isEmpty();
	if (!_streamChannelsUnreadable)
	{
		_streamSources = std::move(streams.sources);
		result.entries.append(std::move(streams.channels));
	}
	setChannels(std::move(result.entries));
	return streams.error;
}

const QVector<StreamSource>& ChannelCatalog::streamSources() const
{
	return _streamSources;
}

void ChannelCatalog::setStreamSources(QVector<StreamSource> sources)
{
	_streamSources = std::move(sources);
}

const StreamSource *ChannelCatalog::streamSource(const QString& id) const
{
	const auto source = std::ranges::find(_streamSources, id, &StreamSource::id);
	return source != _streamSources.end() ? &*source : nullptr;
}

QString ChannelCatalog::streamChannelsPath() const
{
	return _dataDirectory + QStringLiteral("/stream-channels.json");
}

QString ChannelCatalog::loadFavourites(bool& needsMigration)
{
	auto result = _store.loadFavourites();
	needsMigration = false;
	if (!result.error.isEmpty())
	{
		return result.error;
	}
	setFavourites(std::move(result.favourites));
	setBouquets(std::move(result.bouquets));
	_favouriteSnapshots = std::move(result.channelSnapshots);
	needsMigration = result.needsMigration;
	return {};
}

QString ChannelCatalog::loadPreferences()
{
	auto result = _store.loadChannelPreferences();
	if (!result.error.isEmpty())
	{
		return result.error;
	}
	_audioOverrides = std::move(result.audioOverrides);
	_subtitlePreferences = std::move(result.subtitlePreferences);
	return {};
}

QString ChannelCatalog::saveChannels(const QVector<ChannelEntry>& channels) const
{
	QVector<ChannelEntry> tunerChannels;
	QVector<ChannelEntry> streamChannels;
	for (const auto& entry : channels)
	{
		(isStreamChannel(entry) ? streamChannels : tunerChannels).push_back(entry);
	}
	if (_streamChannelsUnreadable)
	{
		return QStringLiteral("%1 could not be read and is kept unchanged").arg(streamChannelsPath());
	}
	QString error;
	if (!Enigma2ChannelDatabase::save(_channelDatabasePath, tunerChannels, error))
	{
		return error;
	}
	if ((!streamChannels.isEmpty() || !_streamSources.isEmpty() || QFile::exists(streamChannelsPath()))
		&& !StreamChannelDatabase::save(streamChannelsPath(), _streamSources, streamChannels, error))
	{
		return error;
	}
	return {};
}

QString ChannelCatalog::saveFavourites(const QVector<ChannelEntry>& channels)
{
	auto updatedSnapshots = _favouriteSnapshots;
	QSet<QString> favouriteIdentities {_favourites.cbegin(), _favourites.cend()};
	for (const auto& identity : combinedBouquetChannels(_bouquets))
	{
		favouriteIdentities.insert(identity);
	}
	for (const auto& entry : channels)
	{
		const auto identity = channelIdentity(entry);
		if (favouriteIdentities.contains(identity))
		{
			updatedSnapshots.insert(identity, entry);
		}
	}
	for (auto iterator = updatedSnapshots.begin(); iterator != updatedSnapshots.end();)
	{
		iterator = favouriteIdentities.contains(iterator.key())
			? std::next(iterator) : updatedSnapshots.erase(iterator);
	}
	QString error;
	if (!_store.saveFavourites(_favourites, _bouquets, updatedSnapshots, error))
	{
		return error;
	}
	_favouriteSnapshots = std::move(updatedSnapshots);
	return {};
}

QString ChannelCatalog::savePreferences() const
{
	QString error;
	return _store.saveChannelPreferences(_audioOverrides, _subtitlePreferences, error)
		? QString {} : error;
}
