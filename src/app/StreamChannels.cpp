#include "StreamChannels.hpp"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrlQuery>

namespace
{
	constexpr auto FormatVersion = 1;
	// Enigma2's flag for a marker (a heading inside a bouquet).
	constexpr auto MarkerFlag = 0x40;
	// The DVB reference type; others are, for example, IPTV services.
	constexpr auto DvbReferenceType = 1;

	[[nodiscard]] QString kindName(StreamSource::Kind kind)
	{
		return kind == StreamSource::Kind::Playlist
			? QStringLiteral("playlist")
			: QStringLiteral("enigma2");
	}

	[[nodiscard]] bool radioServiceType(int serviceType)
	{
		return serviceType == 2 || serviceType == 10;
	}

	[[nodiscard]] QJsonObject serializedSource(const StreamSource& source)
	{
		QJsonObject serialized {
			{QStringLiteral("id"), source.id},
			{QStringLiteral("name"), source.name},
			{QStringLiteral("kind"), kindName(source.kind)}
		};
		if (source.kind == StreamSource::Kind::Enigma2)
		{
			serialized.insert(QStringLiteral("host"), source.host);
			serialized.insert(QStringLiteral("webPort"), source.webPort);
			serialized.insert(QStringLiteral("streamPort"), source.streamPort);
			serialized.insert(QStringLiteral("bouquets"), QJsonArray::fromStringList(source.bouquets));
		}
		else
		{
			serialized.insert(QStringLiteral("playlistPath"), source.playlistPath);
		}
		QJsonObject bouquetIds;
		for (auto iterator = source.bouquetIds.cbegin(); iterator != source.bouquetIds.cend(); ++iterator)
		{
			bouquetIds.insert(iterator.key(), iterator.value());
		}
		serialized.insert(QStringLiteral("bouquetIds"), bouquetIds);
		return serialized;
	}

	[[nodiscard]] std::optional<StreamSource> sourceFromJson(const QJsonObject& serialized)
	{
		StreamSource source {
			.id = serialized.value(QStringLiteral("id")).toString(),
			.name = serialized.value(QStringLiteral("name")).toString(),
			.kind = serialized.value(QStringLiteral("kind")).toString() == QStringLiteral("playlist")
				? StreamSource::Kind::Playlist
				: StreamSource::Kind::Enigma2,
			.host = serialized.value(QStringLiteral("host")).toString(),
			.webPort = serialized.value(QStringLiteral("webPort")).toInt(80),
			.streamPort = serialized.value(QStringLiteral("streamPort")).toInt(8001),
			.bouquets = {},
			.playlistPath = serialized.value(QStringLiteral("playlistPath")).toString()
		};
		for (const auto& bouquet : serialized.value(QStringLiteral("bouquets")).toArray())
		{
			source.bouquets.push_back(bouquet.toString());
		}
		const auto bouquetIds = serialized.value(QStringLiteral("bouquetIds")).toObject();
		for (auto iterator = bouquetIds.begin(); iterator != bouquetIds.end(); ++iterator)
		{
			source.bouquetIds.insert(iterator.key(), iterator.value().toString());
		}
		if (source.id.isEmpty() || source.id.contains(QLatin1Char {'@'}))
		{
			return std::nullopt;
		}
		return source;
	}

	[[nodiscard]] QJsonObject serializedChannel(const ChannelEntry& entry)
	{
		QJsonArray streams;
		for (const auto& stream : entry.streams)
		{
			streams.push_back(serializedChannelStream(stream));
		}
		QJsonArray caSystemIds;
		for (const auto id : entry.caSystemIds)
		{
			caSystemIds.push_back(id);
		}
		return {
			{QStringLiteral("sourceId"), entry.sourceId},
			{QStringLiteral("url"), entry.streamUrl},
			{QStringLiteral("name"), entry.name},
			{QStringLiteral("provider"), entry.provider},
			{QStringLiteral("type"), entry.type},
			{QStringLiteral("serviceType"), entry.serviceType},
			{QStringLiteral("serviceId"), entry.serviceId},
			{QStringLiteral("transportStreamId"), entry.transportStreamId},
			{QStringLiteral("originalNetworkId"), entry.originalNetworkId},
			{QStringLiteral("dvbNamespace"), static_cast<qint64>(entry.dvbNamespace)},
			{QStringLiteral("pmtPid"), entry.pmtPid},
			{QStringLiteral("pcrPid"), entry.pcrPid},
			{QStringLiteral("videoPid"), entry.videoPid},
			{QStringLiteral("videoType"), entry.videoType},
			{QStringLiteral("encrypted"), entry.encrypted},
			{QStringLiteral("caSystemIds"), caSystemIds},
			{QStringLiteral("streams"), streams}
		};
	}

	[[nodiscard]] ChannelEntry channelFromJson(const QJsonObject& serialized, const QString& sourceName)
	{
		ChannelEntry entry {
			.name = serialized.value(QStringLiteral("name")).toString(),
			.provider = serialized.value(QStringLiteral("provider")).toString(),
			.satelliteName = sourceName,
			.type = serialized.value(QStringLiteral("type")).toString(),
			.satellitePosition = 0,
			.serviceId = serialized.value(QStringLiteral("serviceId")).toInt(),
			.pmtPid = serialized.value(QStringLiteral("pmtPid")).toInt(),
			.pcrPid = serialized.value(QStringLiteral("pcrPid")).toInt(0x1fff),
			.videoPid = serialized.value(QStringLiteral("videoPid")).toInt(-1),
			.videoType = serialized.value(QStringLiteral("videoType")).toInt(-1),
			.transportStreamId = serialized.value(QStringLiteral("transportStreamId")).toInt(),
			.originalNetworkId = serialized.value(QStringLiteral("originalNetworkId")).toInt(),
			.serviceType = serialized.value(QStringLiteral("serviceType")).toInt(),
			.dvbNamespace = static_cast<std::uint32_t>(
				serialized.value(QStringLiteral("dvbNamespace")).toInteger()),
			.encrypted = serialized.value(QStringLiteral("encrypted")).toBool(),
			.streamUrl = serialized.value(QStringLiteral("url")).toString(),
			.sourceId = serialized.value(QStringLiteral("sourceId")).toString()
		};
		for (const auto& id : serialized.value(QStringLiteral("caSystemIds")).toArray())
		{
			entry.caSystemIds.push_back(id.toInt());
		}
		for (const auto& stream : serialized.value(QStringLiteral("streams")).toArray())
		{
			if (auto parsed = channelStreamFromJson(stream.toObject()))
			{
				entry.streams.push_back(std::move(*parsed));
			}
		}
		return entry;
	}

	// The name after the attributes of an #EXTINF line: the text after the
	// first comma outside quotes.
	[[nodiscard]] QString extinfName(const QString& line)
	{
		auto quoted = false;
		for (qsizetype index = 0; index < line.size(); ++index)
		{
			const auto character = line[index];
			if (character == QLatin1Char {'"'})
			{
				quoted = !quoted;
			}
			else if (character == QLatin1Char {','} && !quoted)
			{
				return line.mid(index + 1).trimmed();
			}
		}
		return {};
	}
}

std::optional<Enigma2ServiceReference> parseEnigma2ServiceReference(const QString& reference)
{
	const auto fields = reference.trimmed().split(QLatin1Char {':'});
	if (fields.size() < 10)
	{
		return std::nullopt;
	}
	bool valid = true;
	const auto field = [&fields, &valid](int index)
	{
		bool parsed = false;
		const auto value = fields[index].toUInt(&parsed, 16);
		valid = valid && parsed;
		return value;
	};
	const auto type = field(0);
	Enigma2ServiceReference parsed {
		.flags = static_cast<int>(field(1)),
		.serviceType = static_cast<int>(field(2)),
		.serviceId = static_cast<int>(field(3)),
		.transportStreamId = static_cast<int>(field(4)),
		.originalNetworkId = static_cast<int>(field(5)),
		.dvbNamespace = field(6)
	};
	if (!valid || type != DvbReferenceType || parsed.flags != 0 || parsed.serviceId <= 0
		|| parsed.serviceId > 0xffff || parsed.transportStreamId > 0xffff || parsed.originalNetworkId > 0xffff)
	{
		return std::nullopt;
	}
	return parsed;
}

bool playableEnigma2Reference(const QString& reference)
{
	if (parseEnigma2ServiceReference(reference).has_value())
	{
		return true;
	}
	// A group of alternatives: the receiver plays the first it can receive.
	const auto fields = reference.split(QLatin1Char {':'});
	bool flagsValid = false;
	const auto flags = fields.size() > 1 ? fields[1].toUInt(&flagsValid, 16) : 0U;
	return fields.size() >= 10 && fields[0] == QStringLiteral("1") && flagsValid
		&& (flags & MarkerFlag) == 0
		&& reference.contains(QStringLiteral("FROM BOUQUET \"alternatives."));
}

QVector<StreamListItem> parseM3uPlaylist(const QByteArray& contents)
{
	QVector<StreamListItem> items;
	QString name;
	int program {};
	auto text = QString::fromUtf8(contents);
	if (text.startsWith(QChar {0xfeff}))
	{
		text.remove(0, 1);
	}
	for (auto line : text.split(QLatin1Char {'\n'}))
	{
		line = line.trimmed();
		if (line.isEmpty())
		{
			continue;
		}
		if (line.startsWith(QStringLiteral("#EXTINF:"), Qt::CaseInsensitive))
		{
			name = extinfName(line);
			program = 0;
			continue;
		}
		if (line.startsWith(QStringLiteral("#EXTVLCOPT:program="), Qt::CaseInsensitive))
		{
			program = line.mid(line.indexOf(QLatin1Char {'='}) + 1).trimmed().toInt();
			continue;
		}
		if (line.startsWith(QLatin1Char {'#'}))
		{
			continue;
		}
		QUrl url {line};
		if (url.isValid() && !url.scheme().isEmpty())
		{
			items.push_back({.name = name.isEmpty() ? url.fileName() : name, .url = url, .program = program});
		}
		name.clear();
		program = 0;
	}
	return items;
}

QVector<Enigma2BouquetInfo> parseOpenWebifBouquets(const QByteArray& json)
{
	QVector<Enigma2BouquetInfo> bouquets;
	const auto services = QJsonDocument::fromJson(json).object().value(QStringLiteral("services")).toArray();
	for (const auto& value : services)
	{
		const auto service = value.toObject();
		const auto reference = service.value(QStringLiteral("servicereference")).toString();
		if (reference.contains(QStringLiteral("FROM BOUQUET")))
		{
			bouquets.push_back({.reference = reference,
				.name = service.value(QStringLiteral("servicename")).toString()});
		}
	}
	return bouquets;
}

QVector<StreamListItem> parseOpenWebifServices(const QByteArray& json, const QString& host, int streamPort)
{
	QVector<StreamListItem> items;
	const auto services = QJsonDocument::fromJson(json).object().value(QStringLiteral("services")).toArray();
	for (const auto& value : services)
	{
		const auto service = value.toObject();
		const auto reference = service.value(QStringLiteral("servicereference")).toString();
		if (!playableEnigma2Reference(reference))
		{
			continue;
		}
		items.push_back({
			.name = service.value(QStringLiteral("servicename")).toString(),
			.url = enigma2StreamUrl(host, streamPort, reference),
			.program = service.value(QStringLiteral("program")).toInt()
		});
	}
	return items;
}

QUrl enigma2StreamUrl(const QString& host, int streamPort, const QString& reference)
{
	QUrl url;
	url.setScheme(QStringLiteral("http"));
	url.setHost(host);
	url.setPort(streamPort);
	url.setPath(QLatin1Char {'/'} + reference, QUrl::DecodedMode);
	return url;
}

QUrl openWebifServicesUrl(const QString& host, int webPort, const QString& reference)
{
	QUrl url;
	url.setScheme(QStringLiteral("http"));
	url.setHost(host);
	if (webPort != 80)
	{
		url.setPort(webPort);
	}
	url.setPath(QStringLiteral("/api/getservices"));
	if (!reference.isEmpty())
	{
		QUrlQuery query;
		query.addQueryItem(QStringLiteral("sRef"), QString::fromLatin1(QUrl::toPercentEncoding(reference)));
		url.setQuery(query);
	}
	return url;
}

QString enigma2TvBouquetsReference()
{
	return QStringLiteral("1:7:1:0:0:0:0:0:0:0:FROM BOUQUET \"bouquets.tv\" ORDER BY bouquet");
}

QString enigma2RadioBouquetsReference()
{
	return QStringLiteral("1:7:2:0:0:0:0:0:0:0:FROM BOUQUET \"bouquets.radio\" ORDER BY bouquet");
}

ChannelEntry streamChannelEntry(const StreamListItem& item, const StreamSource& source)
{
	ChannelEntry entry {
		.name = item.name.trimmed(),
		.satelliteName = source.name,
		.type = QStringLiteral("TV"),
		.serviceId = item.program,
		.streamUrl = item.url.toString(QUrl::FullyEncoded),
		.sourceId = source.id
	};
	auto reference = item.url.path(QUrl::FullyDecoded);
	if (reference.startsWith(QLatin1Char {'/'}))
	{
		reference.remove(0, 1);
	}
	if (const auto parsed = parseEnigma2ServiceReference(reference))
	{
		entry.serviceType = parsed->serviceType;
		entry.serviceId = parsed->serviceId;
		entry.transportStreamId = parsed->transportStreamId;
		entry.originalNetworkId = parsed->originalNetworkId;
		entry.dvbNamespace = parsed->dvbNamespace;
		if (radioServiceType(parsed->serviceType))
		{
			entry.type = QStringLiteral("Radio");
		}
	}
	return entry;
}

StreamChannelLoadResult StreamChannelDatabase::load(const QString& path)
{
	QFile file {path};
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
	if (!document.isObject())
	{
		return {.error = parseError.errorString()};
	}
	const auto root = document.object();
	if (root.value(QStringLiteral("formatVersion")).toInt() != FormatVersion)
	{
		return {.error = QStringLiteral("Unsupported stream channel file format")};
	}
	StreamChannelLoadResult result;
	QHash<QString, QString> sourceNames;
	for (const auto& value : root.value(QStringLiteral("sources")).toArray())
	{
		if (auto source = sourceFromJson(value.toObject()))
		{
			sourceNames.insert(source->id, source->name);
			result.sources.push_back(std::move(*source));
		}
	}
	for (const auto& value : root.value(QStringLiteral("channels")).toArray())
	{
		const auto serialized = value.toObject();
		const auto sourceId = serialized.value(QStringLiteral("sourceId")).toString();
		auto entry = channelFromJson(serialized, sourceNames.value(sourceId));
		if (sourceNames.contains(sourceId) && isStreamChannel(entry))
		{
			result.channels.push_back(std::move(entry));
		}
	}
	return result;
}

bool StreamChannelDatabase::save(
	const QString& path,
	const QVector<StreamSource>& sources,
	const QVector<ChannelEntry>& channels,
	QString& error)
{
	QJsonArray serializedSources;
	for (const auto& source : sources)
	{
		serializedSources.push_back(serializedSource(source));
	}
	QJsonArray serializedChannels;
	for (const auto& entry : channels)
	{
		if (isStreamChannel(entry))
		{
			serializedChannels.push_back(serializedChannel(entry));
		}
	}
	const QJsonObject root {
		{QStringLiteral("formatVersion"), FormatVersion},
		{QStringLiteral("sources"), serializedSources},
		{QStringLiteral("channels"), serializedChannels}
	};
	QSaveFile file {path};
	if (!file.open(QIODevice::WriteOnly))
	{
		error = file.errorString();
		return false;
	}
	const auto contents = QJsonDocument {root}.toJson(QJsonDocument::Indented);
	if (file.write(contents) != contents.size() || !file.commit())
	{
		error = file.errorString();
		return false;
	}
	return true;
}
