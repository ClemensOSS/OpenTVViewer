#include "Channel.hpp"

#include "opentv/core/TsInspector.hpp"

#include <QCryptographicHash>

#include <algorithm>
#include <utility>

namespace
{
	[[nodiscard]] bool samePhysicalService(
		const ChannelEntry& left,
		const ChannelEntry& right)
	{
		constexpr auto FrequencyToleranceKhz = 3000U;
		const auto frequencyDifference = left.frequencyKhz > right.frequencyKhz
			? left.frequencyKhz - right.frequencyKhz
			: right.frequencyKhz - left.frequencyKhz;
		return left.serviceId > 0
			&& left.serviceId == right.serviceId
			&& left.satellitePosition == right.satellitePosition
			&& left.polarization == right.polarization
			&& frequencyDifference <= FrequencyToleranceKhz;
	}

	[[nodiscard]] QString normalizedMetadataText(const QString& value)
	{
		return value.simplified().toCaseFolded();
	}

	[[nodiscard]] QString channelMetadataIdentity(const ChannelEntry& entry)
	{
		const auto name = normalizedMetadataText(entry.name);
		const auto provider = normalizedMetadataText(entry.provider);
		const auto type = normalizedMetadataText(entry.type);
		if (name.isEmpty() || provider.isEmpty() || type.isEmpty())
		{
			return {};
		}
		return QStringLiteral("%1\n%2\n%3\n%4")
			.arg(entry.satellitePosition)
			.arg(type, name, provider);
	}

	struct ChannelMatchPlan
	{
		QVector<QVector<int>> existingRowsByScannedRow;
		QHash<QString, QString> identityReplacements;
	};

	[[nodiscard]] ChannelMatchPlan buildChannelMatchPlan(
		const QVector<ChannelEntry>& existingEntries,
		const QVector<ChannelEntry>& scannedEntries)
	{
		QHash<QString, int> scannedMetadataCounts;
		for (const auto& entry : scannedEntries)
		{
			const auto metadataIdentity = channelMetadataIdentity(entry);
			if (!metadataIdentity.isEmpty())
			{
				++scannedMetadataCounts[metadataIdentity];
			}
		}

		ChannelMatchPlan plan;
		plan.existingRowsByScannedRow.reserve(scannedEntries.size());
		QVector<bool> matchedExistingRows(existingEntries.size(), false);
		for (const auto& scannedEntry : scannedEntries)
		{
			const auto scannedIdentity = channelIdentity(scannedEntry);
			QVector<int> matchingRows;
			for (auto row = 0; row < existingEntries.size(); ++row)
			{
				// A satellite search never takes over stream channels.
				if (!matchedExistingRows[row]
					&& !isStreamChannel(existingEntries[row])
					&& (channelIdentity(existingEntries[row]) == scannedIdentity
						|| samePhysicalService(existingEntries[row], scannedEntry)))
				{
					matchingRows.push_back(row);
				}
			}

			if (matchingRows.isEmpty())
			{
				const auto metadataIdentity = channelMetadataIdentity(scannedEntry);
				if (!metadataIdentity.isEmpty()
					&& scannedMetadataCounts.value(metadataIdentity) == 1)
				{
					for (auto row = 0; row < existingEntries.size(); ++row)
					{
						if (!matchedExistingRows[row]
							&& !isStreamChannel(existingEntries[row])
							&& channelMetadataIdentity(existingEntries[row])
								== metadataIdentity)
						{
							matchingRows.push_back(row);
						}
					}
					if (matchingRows.size() != 1)
					{
						matchingRows.clear();
					}
				}
			}

			for (const auto row : matchingRows)
			{
				matchedExistingRows[row] = true;
				const auto previousIdentity = channelIdentity(existingEntries[row]);
				if (previousIdentity != scannedIdentity)
				{
					plan.identityReplacements.insert(
						previousIdentity,
						scannedIdentity);
				}
			}
			plan.existingRowsByScannedRow.push_back(std::move(matchingRows));
		}
		return plan;
	}
}

QString channelIdentity(const ChannelEntry& entry)
{
	const auto dvbIdentity = QStringLiteral("%1:%2:%3:%4")
		.arg(entry.dvbNamespace)
		.arg(entry.transportStreamId)
		.arg(entry.originalNetworkId)
		.arg(entry.serviceId);
	if (!isStreamChannel(entry))
	{
		return dvbIdentity;
	}
	if (entry.serviceId > 0
		&& (entry.dvbNamespace != 0 || entry.transportStreamId != 0 || entry.originalNetworkId != 0))
	{
		return dvbIdentity + QLatin1Char {'@'} + entry.sourceId;
	}
	const auto hash = QCryptographicHash::hash(entry.streamUrl.toUtf8(), QCryptographicHash::Sha1);
	return QStringLiteral("url-%1@%2")
		.arg(QString::fromLatin1(hash.first(8).toHex()), entry.sourceId);
}

QJsonObject serializedChannelStream(const ChannelStream& stream)
{
	return {
		{QStringLiteral("pid"), stream.pid},
		{QStringLiteral("streamType"), stream.streamType},
		{QStringLiteral("kind"), stream.kind},
		{QStringLiteral("description"), stream.description},
		{QStringLiteral("language"), stream.language},
		{QStringLiteral("subtitleType"), stream.subtitleType},
		{QStringLiteral("compositionPageId"), stream.compositionPageId},
		{QStringLiteral("ancillaryPageId"), stream.ancillaryPageId},
		{QStringLiteral("teletextType"), stream.teletextType},
		{QStringLiteral("teletextMagazine"), stream.teletextMagazine},
		{QStringLiteral("teletextPage"), stream.teletextPage}
	};
}

std::optional<ChannelStream> channelStreamFromJson(const QJsonObject& stream)
{
	const auto pid = stream.value(QStringLiteral("pid")).toInt(-1);
	if (pid < 0 || pid > 0x1fff)
	{
		return std::nullopt;
	}
	return ChannelStream {
		.pid = pid,
		.streamType = stream.value(QStringLiteral("streamType")).toInt(),
		.kind = stream.value(QStringLiteral("kind")).toString(),
		.description = stream.value(QStringLiteral("description")).toString(),
		.language = stream.value(QStringLiteral("language")).toString(),
		.subtitleType = stream.value(QStringLiteral("subtitleType")).toInt(),
		.compositionPageId = stream.value(QStringLiteral("compositionPageId")).toInt(),
		.ancillaryPageId = stream.value(QStringLiteral("ancillaryPageId")).toInt(),
		.teletextType = stream.value(QStringLiteral("teletextType")).toInt(),
		.teletextMagazine = stream.value(QStringLiteral("teletextMagazine")).toInt(),
		.teletextPage = stream.value(QStringLiteral("teletextPage")).toInt()
	};
}

QHash<QString, QString> matchChannelIdentityReplacements(
	const QVector<ChannelEntry>& existingEntries,
	const QVector<ChannelEntry>& scannedEntries)
{
	return buildChannelMatchPlan(existingEntries, scannedEntries)
		.identityReplacements;
}

QVector<ChannelEntry> mergeChannelScanEntries(
	const QVector<ChannelEntry>& existingEntries,
	QVector<ChannelEntry> scannedEntries,
	QHash<QString, QString> *identityReplacements)
{
	if (identityReplacements != nullptr)
	{
		identityReplacements->clear();
	}

	const auto matchPlan = buildChannelMatchPlan(existingEntries, scannedEntries);
	if (identityReplacements != nullptr)
	{
		*identityReplacements = matchPlan.identityReplacements;
	}
	QVector<ChannelEntry> mergedEntries = existingEntries;
	mergedEntries.reserve(existingEntries.size() + scannedEntries.size());
	QSet<int> rowsToRemove;
	for (auto scannedRow = 0; scannedRow < scannedEntries.size(); ++scannedRow)
	{
		auto& scannedEntry = scannedEntries[scannedRow];
		const auto& matchingRows =
			matchPlan.existingRowsByScannedRow[scannedRow];
		if (matchingRows.isEmpty())
		{
			mergedEntries.push_back(std::move(scannedEntry));
			continue;
		}

		const auto targetRow = matchingRows.front();
		mergedEntries[targetRow] = std::move(scannedEntry);
		for (auto index = 1; index < matchingRows.size(); ++index)
		{
			rowsToRemove.insert(matchingRows[index]);
		}
	}
	QList<int> sortedRowsToRemove {rowsToRemove.cbegin(), rowsToRemove.cend()};
	std::ranges::sort(sortedRowsToRemove, std::greater {});
	for (const auto row : sortedRowsToRemove)
	{
		mergedEntries.removeAt(row);
	}
	return mergedEntries;
}

QVector<ChannelEntry> clearUnavailableScannedSatelliteEntries(
	QVector<ChannelEntry> entries,
	const QSet<int>& scannedSatellitePositions,
	const QSet<QString>& scannedChannelIds)
{
	entries.erase(
		std::remove_if(
			entries.begin(),
			entries.end(),
			[&scannedSatellitePositions, &scannedChannelIds](
				const ChannelEntry& entry)
			{
				return !isStreamChannel(entry)
					&& scannedSatellitePositions.contains(entry.satellitePosition)
					&& !scannedChannelIds.contains(channelIdentity(entry));
			}),
		entries.end());
	return entries;
}

QString replacedChannelIdentity(
	QString identity,
	const QHash<QString, QString>& replacements)
{
	QSet<QString> visited;
	while (replacements.contains(identity) && !visited.contains(identity))
	{
		visited.insert(identity);
		identity = replacements.value(identity);
	}
	return identity;
}

QStringList relinkChannelIdentityList(
	const QStringList& identities,
	const QHash<QString, QString>& replacements)
{
	QStringList relinked;
	QSet<QString> seen;
	for (const auto& identity : identities)
	{
		const auto replacement = replacedChannelIdentity(identity, replacements);
		if (!seen.contains(replacement))
		{
			seen.insert(replacement);
			relinked.push_back(replacement);
		}
	}
	return relinked;
}

QString channelStreamKindName(opentv::ElementaryStreamKind kind)
{
	switch (kind)
	{
		case opentv::ElementaryStreamKind::Video: return QStringLiteral("video");
		case opentv::ElementaryStreamKind::Audio: return QStringLiteral("audio");
		case opentv::ElementaryStreamKind::Teletext: return QStringLiteral("teletext");
		case opentv::ElementaryStreamKind::Subtitle: return QStringLiteral("subtitle");
		case opentv::ElementaryStreamKind::Data: return QStringLiteral("data");
		default: return QStringLiteral("unknown");
	}
}

void applyProgramInformation(ChannelEntry& entry, const opentv::ProgramInformation& program, bool names)
{
	if (names)
	{
		entry.name = QString::fromStdString(program.serviceName).trimmed();
		entry.provider = QString::fromStdString(program.providerName).trimmed();
	}
	entry.pmtPid = program.pmtPid;
	entry.pcrPid = program.pcrPid;
	if (program.serviceType != 0)
	{
		entry.serviceType = program.serviceType;
	}
	entry.encrypted = !program.ecmPids.empty();
	entry.caSystemIds.clear();
	for (const auto& access : program.ecmPids)
	{
		if (!entry.caSystemIds.contains(access.systemId))
		{
			entry.caSystemIds.push_back(access.systemId);
		}
	}
	entry.streams.clear();
	entry.videoPid = -1;
	entry.videoType = -1;
	auto hasAudio = false;
	for (const auto& stream : program.streams)
	{
		const auto kind = channelStreamKindName(stream.kind);
		entry.streams.push_back(ChannelStream {
			.pid = stream.pid,
			.streamType = stream.streamType,
			.kind = kind,
			.description = QString::fromStdString(stream.description),
			.language = QString::fromStdString(stream.language),
			.subtitleType = stream.subtitleType,
			.compositionPageId = stream.compositionPageId,
			.ancillaryPageId = stream.ancillaryPageId,
			.teletextType = stream.teletextType,
			.teletextMagazine = stream.teletextMagazine,
			.teletextPage = stream.teletextPage
		});
		hasAudio = hasAudio || stream.kind == opentv::ElementaryStreamKind::Audio;
		if (stream.kind == opentv::ElementaryStreamKind::Video && entry.videoPid < 0)
		{
			entry.videoPid = stream.pid;
			switch (stream.streamType)
			{
				case 0x01: entry.videoType = 5; break;
				case 0x10: entry.videoType = 4; break;
				case 0x1b: entry.videoType = 1; break;
				case 0x24: entry.videoType = 7; break;
				default: entry.videoType = -1; break;
			}
		}
	}
	entry.type = entry.videoPid >= 0
		? QStringLiteral("TV")
		: hasAudio
			? QStringLiteral("Radio")
			: entry.type;
}
