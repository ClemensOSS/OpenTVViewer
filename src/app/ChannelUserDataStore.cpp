#include "ChannelUserDataStore.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <optional>
#include <utility>

namespace
{
	constexpr auto LegacyFormatVersion = 1;
	// Favourites as one channel list with snapshots; channel preferences.
	constexpr auto FormatVersion = 2;
	// Favourites as bouquets, the first holding the plain favourites.
	constexpr auto CombinedBouquetFormatVersion = 3;
	// A favourites list and independent bouquets.
	constexpr auto BouquetFormatVersion = 4;

	// The DVB numbers of a tuner channel's identity, or of a stream
	// channel's identity before its @source.
	[[nodiscard]] std::optional<QStringList> dvbIdentityParts(const QString& identity)
	{
		const auto parts = identity.section(QLatin1Char {'@'}, 0, 0).split(QLatin1Char {':'});
		if (parts.size() != 4)
		{
			return std::nullopt;
		}
		const auto numeric = std::ranges::all_of(
			parts,
			[](const QString& part)
			{
				bool valid = false;
				part.toUInt(&valid);
				return valid;
			});
		return numeric ? std::optional {parts} : std::nullopt;
	}

	[[nodiscard]] bool validChannelIdentity(const QString& identity)
	{
		const auto source = identity.indexOf(QLatin1Char {'@'});
		if (source < 0)
		{
			return dvbIdentityParts(identity).has_value();
		}
		// A stream channel: DVB numbers or url-<hash>, then its source.
		const auto sourceId = identity.mid(source + 1);
		return !sourceId.isEmpty()
			&& !sourceId.contains(QLatin1Char {'@'})
			&& !sourceId.contains(QLatin1Char {':'})
			&& (dvbIdentityParts(identity).has_value()
				|| identity.startsWith(QStringLiteral("url-")));
	}

	[[nodiscard]] QJsonObject databaseHeader(int formatVersion = FormatVersion)
	{
		return {
			{QStringLiteral("formatVersion"), formatVersion},
			{QStringLiteral("identityFormat"),
				QStringLiteral(
					"dvbNamespace:transportStreamId:originalNetworkId:serviceId")}
		};
	}

	[[nodiscard]] ChannelEntry channelSnapshot(
		const QString& identity,
		const QJsonObject& serializedSnapshot = {})
	{
		const auto identityParts = dvbIdentityParts(identity).value_or(
			QStringList {QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("0")});
		ChannelEntry snapshot {
			.name = serializedSnapshot.value(QStringLiteral("name")).toString(),
			.provider = serializedSnapshot.value(
				QStringLiteral("provider")).toString(),
			.type = serializedSnapshot.value(QStringLiteral("type")).toString(),
			.satellitePosition = serializedSnapshot.value(
				QStringLiteral("satellitePosition")).toInt(),
			.serviceId = identityParts[3].toInt(),
			.transportStreamId = identityParts[1].toInt(),
			.originalNetworkId = identityParts[2].toInt(),
			.dvbNamespace = identityParts[0].toUInt(),
			.frequencyKhz = static_cast<unsigned int>(serializedSnapshot.value(
				QStringLiteral("frequencyKhz")).toInteger()),
			.polarization = serializedSnapshot.value(
				QStringLiteral("polarization")).toInt(),
			.streamUrl = serializedSnapshot.value(QStringLiteral("streamUrl")).toString(),
			.sourceId = serializedSnapshot.value(QStringLiteral("sourceId")).toString()
		};
		return snapshot;
	}

	[[nodiscard]] QJsonObject serializedChannelSnapshot(
		const QString& identity,
		const ChannelEntry *snapshot)
	{
		QJsonObject serialized {
			{QStringLiteral("channelId"), identity}
		};
		if (snapshot == nullptr)
		{
			return serialized;
		}
		serialized.insert(QStringLiteral("name"), snapshot->name);
		serialized.insert(QStringLiteral("provider"), snapshot->provider);
		serialized.insert(QStringLiteral("type"), snapshot->type);
		serialized.insert(
			QStringLiteral("satellitePosition"),
			snapshot->satellitePosition);
		serialized.insert(
			QStringLiteral("frequencyKhz"),
			static_cast<qint64>(snapshot->frequencyKhz));
		serialized.insert(QStringLiteral("polarization"), snapshot->polarization);
		if (isStreamChannel(*snapshot))
		{
			serialized.insert(QStringLiteral("streamUrl"), snapshot->streamUrl);
			serialized.insert(QStringLiteral("sourceId"), snapshot->sourceId);
		}
		return serialized;
	}

	[[nodiscard]] bool writeDatabase(
		const QString& path,
		const QJsonObject& database,
		QString& error)
	{
		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly))
		{
			error = file.errorString();
			return false;
		}
		const auto contents = QJsonDocument {database}.toJson(
			QJsonDocument::Indented);
		if (file.write(contents) != contents.size() || !file.commit())
		{
			error = file.errorString();
			return false;
		}
		return true;
	}
}

ChannelUserDataStore::ChannelUserDataStore(QString dataDirectory)
	: _dataDirectory(std::move(dataDirectory))
{
}

QString ChannelUserDataStore::favouritesPath() const
{
	return _dataDirectory + QStringLiteral("/favourites.json");
}

FavouritesLoadResult ChannelUserDataStore::loadFavourites() const
{
	QFile file(favouritesPath());
	if (!file.exists())
	{
		return {};
	}
	if (!file.open(QIODevice::ReadOnly))
	{
		return {.error = file.errorString()};
	}

	QJsonParseError parseError;
	const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
	const auto database = document.object();
	const auto formatVersion = document.isObject()
		? database.value(QStringLiteral("formatVersion")).toInt()
		: 0;
	if (parseError.error != QJsonParseError::NoError
		|| !document.isObject()
		|| formatVersion < LegacyFormatVersion
		|| formatVersion > BouquetFormatVersion)
	{
		return {.error = QStringLiteral("Invalid favourites database")};
	}

	FavouritesLoadResult result;
	result.needsMigration = formatVersion != BouquetFormatVersion;
	const auto addIdentity = [&result](QStringList& list, const QString& identity)
	{
		if (validChannelIdentity(identity) && !list.contains(identity))
		{
			list.push_back(identity);
			if (!result.channelSnapshots.contains(identity))
			{
				result.channelSnapshots.insert(identity, channelSnapshot(identity));
			}
		}
	};
	if (formatVersion == LegacyFormatVersion)
	{
		for (const auto& value : database.value(QStringLiteral("channelIds")).toArray())
		{
			addIdentity(result.favourites, value.toString());
		}
		return result;
	}

	for (const auto& value : database.value(QStringLiteral("channels")).toArray())
	{
		const auto serializedSnapshot = value.toObject();
		const auto identity = serializedSnapshot.value(QStringLiteral("channelId")).toString();
		if (validChannelIdentity(identity) && !result.channelSnapshots.contains(identity))
		{
			result.channelSnapshots.insert(identity, channelSnapshot(identity, serializedSnapshot));
		}
	}
	if (formatVersion == FormatVersion)
	{
		// Plain favourites, in the order of their snapshots.
		for (const auto& value : database.value(QStringLiteral("channels")).toArray())
		{
			addIdentity(result.favourites, value.toObject().value(QStringLiteral("channelId")).toString());
		}
		return result;
	}

	QSet<QString> bouquetIds;
	for (const auto& value : database.value(QStringLiteral("bouquets")).toArray())
	{
		const auto serialized = value.toObject();
		Bouquet bouquet {
			.id = serialized.value(QStringLiteral("id")).toString(),
			.name = serialized.value(QStringLiteral("name")).toString(),
			.icon = serialized.value(QStringLiteral("icon")).toString(),
			.channels = {}
		};
		for (const auto& channel : serialized.value(QStringLiteral("channels")).toArray())
		{
			addIdentity(bouquet.channels, channel.toString());
		}
		// Format 3 kept the plain favourites as its first bouquet.
		if (formatVersion == CombinedBouquetFormatVersion && bouquet.id == DefaultBouquetId)
		{
			result.favourites = bouquet.channels;
			continue;
		}
		if (bouquet.id.isEmpty() || bouquet.id == DefaultBouquetId || bouquetIds.contains(bouquet.id))
		{
			bouquet.id = newBouquetId();
		}
		bouquetIds.insert(bouquet.id);
		result.bouquets.push_back(std::move(bouquet));
	}
	for (const auto& value : database.value(QStringLiteral("favourites")).toArray())
	{
		addIdentity(result.favourites, value.toString());
	}
	return result;
}

bool ChannelUserDataStore::saveFavourites(
	const QStringList& favourites,
	const QVector<Bouquet>& bouquets,
	const QHash<QString, ChannelEntry>& channelSnapshots,
	QString& error) const
{
	QJsonArray serializedBouquets;
	for (const auto& bouquet : bouquets)
	{
		serializedBouquets.push_back(QJsonObject {
			{QStringLiteral("id"), bouquet.id},
			{QStringLiteral("name"), bouquet.name},
			{QStringLiteral("icon"), bouquet.icon},
			{QStringLiteral("channels"), QJsonArray::fromStringList(bouquet.channels)}
		});
	}
	auto allChannels = favourites;
	for (const auto& identity : combinedBouquetChannels(bouquets))
	{
		if (!allChannels.contains(identity))
		{
			allChannels.push_back(identity);
		}
	}
	QJsonArray serializedChannels;
	for (const auto& identity : allChannels)
	{
		const auto snapshot = channelSnapshots.constFind(identity);
		serializedChannels.push_back(serializedChannelSnapshot(
			identity,
			snapshot == channelSnapshots.cend() ? nullptr : &snapshot.value()));
	}
	auto database = databaseHeader(BouquetFormatVersion);
	database.insert(QStringLiteral("favourites"), QJsonArray::fromStringList(favourites));
	database.insert(QStringLiteral("bouquets"), serializedBouquets);
	database.insert(QStringLiteral("channels"), serializedChannels);
	return writeDatabase(favouritesPath(), database, error);
}

ChannelPreferencesLoadResult
ChannelUserDataStore::loadChannelPreferences() const
{
	QFile file(channelPreferencesPath());
	if (!file.exists())
	{
		return {};
	}
	if (!file.open(QIODevice::ReadOnly))
	{
		return {.error = file.errorString()};
	}
	const auto document = QJsonDocument::fromJson(file.readAll());
	if (!document.isObject()
		|| document.object().value(QStringLiteral("formatVersion")).toInt()
			!= FormatVersion)
	{
		return {.error = QStringLiteral("Invalid channel preferences database")};
	}

	ChannelPreferencesLoadResult result;
	const auto overrides =
		document.object().value(QStringLiteral("audioOverrides")).toObject();
	for (auto iterator = overrides.begin(); iterator != overrides.end(); ++iterator)
	{
		const auto audioTrack = iterator.value().toString();
		if (!iterator.key().isEmpty() && !audioTrack.isEmpty())
		{
			result.audioOverrides.insert(iterator.key(), audioTrack);
		}
	}
	const auto subtitlePreferences = document.object().value(
		QStringLiteral("subtitlePreferences")).toObject();
	for (auto iterator = subtitlePreferences.begin();
		iterator != subtitlePreferences.end();
		++iterator)
	{
		const auto serialized = iterator.value().toObject();
		const auto format = serialized.value(
			QStringLiteral("format")).toString();
		if (iterator.key().isEmpty()
			|| (format != QStringLiteral("off")
				&& format != QStringLiteral("dvb")
				&& format != QStringLiteral("teletext")))
		{
			continue;
		}
		result.subtitlePreferences.insert(
			iterator.key(),
			{
				.format = format,
				.language = serialized.value(
					QStringLiteral("language")).toString().trimmed().toLower(),
				.hardOfHearing = serialized.value(
					QStringLiteral("hardOfHearing")).toBool(),
				.pid = serialized.value(QStringLiteral("pid")).toInt(-1),
				.subtitleType = serialized.value(
					QStringLiteral("subtitleType")).toInt(),
				.compositionPageId = serialized.value(
					QStringLiteral("compositionPageId")).toInt(),
				.ancillaryPageId = serialized.value(
					QStringLiteral("ancillaryPageId")).toInt(),
				.teletextType = serialized.value(
					QStringLiteral("teletextType")).toInt(),
				.teletextMagazine = serialized.value(
					QStringLiteral("teletextMagazine")).toInt(),
				.teletextPage = serialized.value(
					QStringLiteral("teletextPage")).toInt()
			});
	}
	return result;
}

bool ChannelUserDataStore::saveChannelPreferences(
	const QHash<QString, QString>& audioOverrides,
	const QHash<QString, SubtitlePreference>& subtitlePreferences,
	QString& error) const
{
	QJsonObject serializedOverrides;
	for (auto iterator = audioOverrides.cbegin();
		iterator != audioOverrides.cend();
		++iterator)
	{
		serializedOverrides.insert(iterator.key(), iterator.value());
	}
	QJsonObject serializedSubtitlePreferences;
	for (auto iterator = subtitlePreferences.cbegin();
		iterator != subtitlePreferences.cend();
		++iterator)
	{
		const auto& preference = iterator.value();
		serializedSubtitlePreferences.insert(
			iterator.key(),
			QJsonObject {
				{QStringLiteral("format"), preference.format},
				{QStringLiteral("language"), preference.language},
				{QStringLiteral("hardOfHearing"),
					preference.hardOfHearing},
				{QStringLiteral("pid"), preference.pid},
				{QStringLiteral("subtitleType"), preference.subtitleType},
				{QStringLiteral("compositionPageId"),
					preference.compositionPageId},
				{QStringLiteral("ancillaryPageId"),
					preference.ancillaryPageId},
				{QStringLiteral("teletextType"), preference.teletextType},
				{QStringLiteral("teletextMagazine"),
					preference.teletextMagazine},
				{QStringLiteral("teletextPage"), preference.teletextPage}
			});
	}
	auto database = databaseHeader();
	database.insert(QStringLiteral("audioOverrides"), serializedOverrides);
	database.insert(
		QStringLiteral("subtitlePreferences"),
		serializedSubtitlePreferences);
	return writeDatabase(channelPreferencesPath(), database, error);
}

QString ChannelUserDataStore::channelPreferencesPath() const
{
	return _dataDirectory + QStringLiteral("/channel-preferences.json");
}
