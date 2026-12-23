#include "Enigma2ChannelDatabase.hpp"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSaveFile>
#include <QVariantList>
#include <QVariantMap>

namespace
{
	[[nodiscard]] ChannelEntry channelEntry(const QVariantMap& value)
	{
		ChannelEntry entry {
			.name = value.value(QStringLiteral("name")).toString(),
			.provider = value.value(QStringLiteral("provider")).toString(),
			.satelliteName = value.value(QStringLiteral("satelliteName")).toString(),
			.type = value.value(QStringLiteral("channelType")).toString(),
			.satellitePosition = value.value(QStringLiteral("satellitePosition")).toInt(),
			.serviceId = value.value(QStringLiteral("serviceId")).toInt(),
			.pmtPid = value.value(QStringLiteral("pmtPid")).toInt(),
			.pcrPid = value.value(QStringLiteral("pcrPid"), 0x1fff).toInt(),
			.videoPid = value.value(QStringLiteral("videoPid"), -1).toInt(),
			.videoType = value.value(QStringLiteral("videoType"), -1).toInt(),
			.transportStreamId = value.value(QStringLiteral("transportStreamId")).toInt(),
			.originalNetworkId = value.value(QStringLiteral("originalNetworkId")).toInt(),
			.serviceType = value.value(QStringLiteral("serviceType")).toInt(),
			.dvbNamespace = value.value(QStringLiteral("dvbNamespace")).toUInt(),
			.frequencyKhz = value.value(QStringLiteral("frequencyKhz")).toUInt(),
			.symbolRate = value.value(QStringLiteral("symbolRate")).toUInt(),
			.polarization = value.value(QStringLiteral("polarization")).toInt(),
			.fec = value.value(QStringLiteral("fec")).toInt(),
			.system = value.value(QStringLiteral("system")).toInt(),
			.modulation = value.value(QStringLiteral("modulation")).toInt(),
			.encrypted = value.value(QStringLiteral("encrypted")).toBool()
		};
		for (const auto& caSystemId : value.value(QStringLiteral("caSystemIds")).toList())
		{
			entry.caSystemIds.push_back(caSystemId.toInt());
		}
		return entry;
	}

	[[nodiscard]] QString hexValue(qulonglong value, int width)
	{
		return QStringLiteral("%1").arg(value, width, 16, QLatin1Char {'0'});
	}

	[[nodiscard]] QString cleanLine(QString value)
	{
		value.replace(QLatin1Char {'\r'}, QLatin1Char {' '});
		value.replace(QLatin1Char {'\n'}, QLatin1Char {' '});
		return value;
	}

	[[nodiscard]] QString metadataPath(const QString& path)
	{
		return path + QStringLiteral(".opentv.json");
	}

	void loadStreamMetadata(const QString& path, QVector<ChannelEntry>& entries)
	{
		QFile file(metadataPath(path));
		if (!file.open(QIODevice::ReadOnly))
		{
			return;
		}
		const auto document = QJsonDocument::fromJson(file.readAll());
		if (!document.isObject()
			|| document.object().value(QStringLiteral("formatVersion")).toInt() != 1)
		{
			return;
		}

		QHash<QString, QVector<ChannelStream>> streamsByChannel;
		for (const auto& channelValue :
			document.object().value(QStringLiteral("channels")).toArray())
		{
			const auto channel = channelValue.toObject();
			const auto identity = channel.value(QStringLiteral("channelId")).toString();
			if (identity.isEmpty())
			{
				continue;
			}
			QVector<ChannelStream> streams;
			for (const auto& streamValue : channel.value(QStringLiteral("streams")).toArray())
			{
				if (auto stream = channelStreamFromJson(streamValue.toObject()))
				{
					streams.push_back(std::move(*stream));
				}
			}
			streamsByChannel.insert(identity, std::move(streams));
		}
		for (auto& entry : entries)
		{
			entry.streams = streamsByChannel.value(channelIdentity(entry));
		}
	}

	[[nodiscard]] bool saveStreamMetadata(
		const QString& path,
		const QVector<ChannelEntry>& entries,
		QString& error)
	{
		QJsonArray channels;
		for (const auto& entry : entries)
		{
			if (entry.streams.isEmpty())
			{
				continue;
			}
			QJsonArray streams;
			for (const auto& stream : entry.streams)
			{
				streams.push_back(serializedChannelStream(stream));
			}
			channels.push_back(QJsonObject {
				{QStringLiteral("channelId"), channelIdentity(entry)},
				{QStringLiteral("streams"), streams}
			});
		}
		const QJsonObject database {
			{QStringLiteral("formatVersion"), 1},
			{QStringLiteral("identityFormat"),
				QStringLiteral("dvbNamespace:transportStreamId:originalNetworkId:serviceId")},
			{QStringLiteral("channels"), channels}
		};

		QSaveFile file(metadataPath(path));
		if (!file.open(QIODevice::WriteOnly))
		{
			error = file.errorString();
			return false;
		}
		const auto contents = QJsonDocument {database}.toJson(QJsonDocument::Indented);
		if (file.write(contents) != contents.size() || !file.commit())
		{
			error = file.errorString();
			return false;
		}
		return true;
	}
}

ChannelDatabaseLoadResult Enigma2ChannelDatabase::load(
	const QString& path,
	const SatelliteNameLookup& satelliteName)
{
	QFile file(path);
	if (!file.exists())
	{
		return {};
	}
	if (!file.open(QIODevice::ReadOnly))
	{
		return {.error = file.errorString()};
	}

	const auto lines = QString::fromUtf8(file.readAll()).split(QLatin1Char {'\n'});
	if (lines.isEmpty() || !lines.front().startsWith(QStringLiteral("eDVB services /")))
	{
		return {.error = QStringLiteral("Invalid Enigma2 lamedb channel database")};
	}

	QHash<QString, QVariantMap> transponders;
	auto lineIndex = 1;
	while (lineIndex < lines.size() && lines[lineIndex].trimmed() != QStringLiteral("transponders"))
	{
		++lineIndex;
	}
	++lineIndex;
	while (lineIndex + 1 < lines.size())
	{
		const auto channelKey = lines[lineIndex].trimmed().toLower();
		if (channelKey == QStringLiteral("end"))
		{
			++lineIndex;
			break;
		}
		const auto channelParts = channelKey.split(QLatin1Char {':'});
		const auto frontendParts = lines[lineIndex + 1].trimmed().split(QLatin1Char {':'});
		if (channelParts.size() >= 3
			&& frontendParts.size() >= 7
			&& frontendParts.front().startsWith(QLatin1Char {'s'}))
		{
			bool namespaceValid = false;
			bool transportStreamValid = false;
			bool originalNetworkValid = false;
			const auto dvbNamespace = channelParts[0].toUInt(&namespaceValid, 16);
			const auto transportStreamId = channelParts[1].toInt(&transportStreamValid, 16);
			const auto originalNetworkId = channelParts[2].toInt(&originalNetworkValid, 16);
			const auto orbitalPosition = frontendParts[4].toInt();
			if (namespaceValid && transportStreamValid && originalNetworkValid)
			{
				transponders.insert(channelKey, {
					{"dvbNamespace", dvbNamespace},
					{"transportStreamId", transportStreamId},
					{"originalNetworkId", originalNetworkId},
					{"frequencyKhz", frontendParts[0].mid(1).trimmed().toUInt()},
					{"symbolRate", frontendParts[1].toUInt()},
					{"polarization", frontendParts[2].toInt()},
					{"fec", frontendParts[3].toInt()},
					{"satellitePosition", orbitalPosition},
					{"system", frontendParts.size() > 7 ? frontendParts[7].toInt() : 0},
					{"modulation", frontendParts.size() > 8 ? frontendParts[8].toInt() : 1}
				});
			}
		}
		lineIndex += 3;
	}

	while (lineIndex < lines.size() && lines[lineIndex].trimmed() != QStringLiteral("services"))
	{
		++lineIndex;
	}
	++lineIndex;
	QVector<ChannelEntry> entries;
	while (lineIndex + 2 < lines.size())
	{
		const auto referenceLine = lines[lineIndex].trimmed().toLower();
		if (referenceLine == QStringLiteral("end"))
		{
			break;
		}
		const auto referenceParts = referenceLine.split(QLatin1Char {':'});
		if (referenceParts.size() >= 7)
		{
			const auto channelKey = QStringLiteral("%1:%2:%3")
				.arg(referenceParts[1], referenceParts[2], referenceParts[3]);
			if (transponders.contains(channelKey))
			{
				auto transponder = transponders.value(channelKey);
				const auto serviceType = referenceParts[4].toInt();
				auto provider = QString {};
				auto pmtPid = -1;
				auto pcrPid = 0x1fff;
				auto videoPid = -1;
				auto videoType = -1;
				QVariantList caSystemIds;
				const auto serviceData = lines[lineIndex + 2].trimmed().split(QLatin1Char {','});
				for (const auto& field : serviceData)
				{
					if (field.startsWith(QStringLiteral("p:")))
					{
						provider = field.mid(2);
					}
					else if (field.startsWith(QStringLiteral("C:")))
					{
						bool valid = false;
						const auto caSystemId = field.mid(2).toInt(&valid, 16);
						if (valid)
						{
							caSystemIds.push_back(caSystemId);
						}
					}
					else if (field.startsWith(QStringLiteral("c:")) && field.size() > 4)
					{
						bool cacheIdValid = false;
						bool cacheValueValid = false;
						const auto cacheId = field.mid(2, 2).toInt(&cacheIdValid, 10);
						const auto cacheValue = field.mid(4).toInt(&cacheValueValid, 16);
						if (!cacheIdValid || !cacheValueValid)
						{
							continue;
						}
						switch (cacheId)
						{
							case 0: videoPid = cacheValue; break;
							case 3: pcrPid = cacheValue; break;
							case 5: videoType = cacheValue; break;
							case 18: pmtPid = cacheValue; break;
							default: break;
						}
					}
				}

				transponder[QStringLiteral("name")] = lines[lineIndex + 1].trimmed();
				transponder[QStringLiteral("provider")] = provider;
				transponder[QStringLiteral("satelliteName")] = satelliteName(
					transponder.value(QStringLiteral("satellitePosition")).toInt());
				transponder[QStringLiteral("channelType")] =
					serviceType == 2 || serviceType == 10
						? QStringLiteral("Radio")
						: QStringLiteral("TV");
				transponder[QStringLiteral("serviceId")] = referenceParts[0].toInt(nullptr, 16);
				transponder[QStringLiteral("serviceType")] = serviceType;
				transponder[QStringLiteral("pmtPid")] = pmtPid;
				transponder[QStringLiteral("pcrPid")] = pcrPid;
				transponder[QStringLiteral("videoPid")] = videoPid;
				transponder[QStringLiteral("videoType")] = videoType;
				transponder[QStringLiteral("encrypted")] = !caSystemIds.isEmpty();
				transponder[QStringLiteral("caSystemIds")] = caSystemIds;
				entries.push_back(channelEntry(transponder));
			}
		}
		lineIndex += 3;
	}
	loadStreamMetadata(path, entries);
	return {.entries = std::move(entries)};
}

bool Enigma2ChannelDatabase::save(
	const QString& path,
	const QVector<ChannelEntry>& entries,
	QString& error)
{
	QMap<QString, ChannelEntry> transponders;
	for (const auto& entry : entries)
	{
		const auto channelKey = QStringLiteral("%1:%2:%3")
			.arg(hexValue(entry.dvbNamespace, 8))
			.arg(hexValue(entry.transportStreamId, 4))
			.arg(hexValue(entry.originalNetworkId, 4));
		transponders.insert(channelKey, entry);
	}

	QByteArray contents {"eDVB services /4/\ntransponders\n"};
	for (auto iterator = transponders.cbegin(); iterator != transponders.cend(); ++iterator)
	{
		const auto& entry = iterator.value();
		contents += iterator.key().toUtf8() + '\n';
		auto frontend = QStringLiteral("\ts %1:%2:%3:%4:%5:2:0")
			.arg(entry.frequencyKhz)
			.arg(entry.symbolRate)
			.arg(entry.polarization)
			.arg(entry.fec)
			.arg(entry.satellitePosition);
		if (entry.system == 1)
		{
			frontend += QStringLiteral(":%1:%2:3:2")
				.arg(entry.system)
				.arg(entry.modulation);
		}
		contents += frontend.toUtf8() + "\n/\n";
	}
	contents += "end\nservices\n";

	for (const auto& entry : entries)
	{
		contents += QStringLiteral("%1:%2:%3:%4:%5:0:0\n")
			.arg(hexValue(entry.serviceId, 4))
			.arg(hexValue(entry.dvbNamespace, 8))
			.arg(hexValue(entry.transportStreamId, 4))
			.arg(hexValue(entry.originalNetworkId, 4))
			.arg(entry.serviceType)
			.toUtf8();
		contents += cleanLine(entry.name).toUtf8() + '\n';
		auto serviceData = QStringLiteral("p:%1").arg(cleanLine(entry.provider).replace(
			QLatin1Char {','},
			QLatin1Char {' '}));
		if (entry.videoPid >= 0)
		{
			serviceData += QStringLiteral(",c:00%1").arg(hexValue(entry.videoPid, 4));
		}
		if (entry.pcrPid >= 0 && entry.pcrPid != 0x1fff)
		{
			serviceData += QStringLiteral(",c:03%1").arg(hexValue(entry.pcrPid, 4));
		}
		if (entry.videoType >= 0)
		{
			serviceData += QStringLiteral(",c:05%1").arg(hexValue(entry.videoType, 4));
		}
		if (entry.pmtPid >= 0)
		{
			serviceData += QStringLiteral(",c:18%1").arg(hexValue(entry.pmtPid, 4));
		}
		for (const auto caSystemId : entry.caSystemIds)
		{
			serviceData += QStringLiteral(",C:%1").arg(hexValue(caSystemId, 4));
		}
		contents += serviceData.toUtf8() + '\n';
	}
	contents += "end\nHave a lot of bugs!\n";

	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly))
	{
		error = file.errorString();
		return false;
	}
	if (file.write(contents) != contents.size())
	{
		error = file.errorString();
		return false;
	}
	// Preserve the authoritative channel list if its auxiliary stream cache
	// cannot be saved. The cache can be rediscovered from a transport stream.
	if (!saveStreamMetadata(path, entries, error))
	{
		return false;
	}
	if (!file.commit())
	{
		error = file.errorString();
		return false;
	}
	return true;
}
