#pragma once

#include "ChannelStream.hpp"

#include <QHash>
#include <QJsonObject>
#include <QStringList>
#include <QSet>
#include <QString>
#include <QVector>

#include <cstdint>
#include <optional>

namespace opentv
{
	enum class ElementaryStreamKind;
	struct ProgramInformation;
}

struct ChannelEntry
{
	QString name;
	QString provider;
	QString satelliteName;
	QString type;
	int satellitePosition {};
	int serviceId {};
	int pmtPid {};
	int pcrPid {0x1fff};
	int videoPid {-1};
	int videoType {-1};
	int transportStreamId {};
	int originalNetworkId {};
	int serviceType {};
	std::uint32_t dvbNamespace {};
	unsigned int frequencyKhz {};
	unsigned int symbolRate {};
	int polarization {};
	int fec {};
	int system {};
	int modulation {};
	bool encrypted {};
	QVector<int> caSystemIds;
	QVector<ChannelStream> streams;
	// Set for a channel received as a network stream, from an Enigma2
	// receiver or a playlist, instead of through a tuner. The receiver
	// descrambles it; sourceId names the source it was imported from.
	QString streamUrl;
	QString sourceId;

	bool operator==(const ChannelEntry&) const = default;
};

[[nodiscard]] inline bool isStreamChannel(const ChannelEntry& entry)
{
	return !entry.streamUrl.isEmpty();
}

// dvbNamespace:transportStreamId:originalNetworkId:serviceId for a tuner
// channel. A stream channel adds @sourceId, and uses url-<hash> instead of
// the DVB numbers when its stream names no service.
[[nodiscard]] QString channelIdentity(const ChannelEntry& entry);
// The kind names stored with a channel's streams: video, audio, teletext,
// subtitle, data or unknown.
[[nodiscard]] QString channelStreamKindName(opentv::ElementaryStreamKind kind);
// Takes the PIDs, streams and access systems of a service's live PMT into
// its channel entry, and its name and provider from the SDT if names is set.
void applyProgramInformation(ChannelEntry& entry, const opentv::ProgramInformation& program, bool names);
// A stream's elementary streams as stored in the channel files.
[[nodiscard]] QJsonObject serializedChannelStream(const ChannelStream& stream);
[[nodiscard]] std::optional<ChannelStream> channelStreamFromJson(const QJsonObject& stream);
// Follows a chain of identity replacements, as a channel search reports
// them when services moved.
[[nodiscard]] QString replacedChannelIdentity(
	QString identity,
	const QHash<QString, QString>& replacements);
// Replaces the identities in a list, dropping duplicates that result.
[[nodiscard]] QStringList relinkChannelIdentityList(
	const QStringList& identities,
	const QHash<QString, QString>& replacements);
[[nodiscard]] QHash<QString, QString> matchChannelIdentityReplacements(
	const QVector<ChannelEntry>& existingEntries,
	const QVector<ChannelEntry>& scannedEntries);
[[nodiscard]] QVector<ChannelEntry> mergeChannelScanEntries(
	const QVector<ChannelEntry>& existingEntries,
	QVector<ChannelEntry> scannedEntries,
	QHash<QString, QString> *identityReplacements = nullptr);
[[nodiscard]] QVector<ChannelEntry> clearUnavailableScannedSatelliteEntries(
	QVector<ChannelEntry> entries,
	const QSet<int>& scannedSatellitePositions,
	const QSet<QString>& scannedChannelIds);
