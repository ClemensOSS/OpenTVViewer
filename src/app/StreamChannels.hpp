#pragma once

#include "Channel.hpp"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <cstdint>
#include <optional>

// Where stream channels come from: an Enigma2 receiver, whose bouquets are
// read through OpenWebif, or a playlist file.
struct StreamSource
{
	enum class Kind
	{
		Enigma2,
		Playlist
	};

	// Stable: part of each of its channels' identities.
	QString id;
	QString name;
	Kind kind {Kind::Enigma2};
	// Enigma2: the receiver, its web interface port and its stream port.
	QString host;
	int webPort {80};
	int streamPort {8001};
	// Enigma2: the imported bouquets' references.
	QStringList bouquets;
	// Playlist: the file.
	QString playlistPath;
	// The bouquets an import created, by imported list: a receiver bouquet's
	// reference, or "playlist". A new import updates them.
	QHash<QString, QString> bouquetIds;

	bool operator==(const StreamSource&) const = default;
};

// One imported list, a receiver bouquet or the playlist, with the
// identities of its channels in order.
struct StreamImportList
{
	QString key;
	QString name;
	QStringList identities;
};

// The playlist's key in StreamSource::bouquetIds.
[[nodiscard]] inline QString playlistImportKey()
{
	return QStringLiteral("playlist");
}

// The DVB part of an Enigma2 service reference such as
// 1:0:19:283D:3FB:1:C00000:0:0:0: (type 0x19, service 0x283D, TSID 0x3FB,
// ONID 1, namespace 0xC00000).
struct Enigma2ServiceReference
{
	int flags {};
	int serviceType {};
	int serviceId {};
	int transportStreamId {};
	int originalNetworkId {};
	std::uint32_t dvbNamespace {};
};

// Parses a service reference; empty for anything but a plain DVB service.
[[nodiscard]] std::optional<Enigma2ServiceReference> parseEnigma2ServiceReference(const QString& reference);
// Whether a bouquet entry is a playable service or a group of alternatives,
// rather than a marker, a sub-bouquet or a directory.
[[nodiscard]] bool playableEnigma2Reference(const QString& reference);

// One stream of a playlist or a receiver bouquet.
struct StreamListItem
{
	QString name;
	QUrl url;
	// The service id from #EXTVLCOPT:program, or 0.
	int program {};
};

[[nodiscard]] QVector<StreamListItem> parseM3uPlaylist(const QByteArray& contents);

// A bouquet as OpenWebif's /api/getservices lists it.
struct Enigma2BouquetInfo
{
	QString reference;
	QString name;
};

// The bouquets in an /api/getservices answer for a bouquet list.
[[nodiscard]] QVector<Enigma2BouquetInfo> parseOpenWebifBouquets(const QByteArray& json);
// The playable services in an /api/getservices answer for one bouquet,
// with their stream URLs on the receiver.
[[nodiscard]] QVector<StreamListItem> parseOpenWebifServices(
	const QByteArray& json,
	const QString& host,
	int streamPort);
// The stream URL of a service on an Enigma2 receiver.
[[nodiscard]] QUrl enigma2StreamUrl(const QString& host, int streamPort, const QString& reference);
// The OpenWebif URL of /api/getservices, for a bouquet or for the list of
// TV or radio bouquets.
[[nodiscard]] QUrl openWebifServicesUrl(const QString& host, int webPort, const QString& reference = {});
// References of the TV and the radio bouquet lists.
[[nodiscard]] QString enigma2TvBouquetsReference();
[[nodiscard]] QString enigma2RadioBouquetsReference();

// A channel for a stream, without scanned PIDs; the DVB numbers come from an
// Enigma2 service reference in the URL, where there is one.
[[nodiscard]] ChannelEntry streamChannelEntry(const StreamListItem& item, const StreamSource& source);

struct StreamChannelLoadResult
{
	QVector<StreamSource> sources;
	QVector<ChannelEntry> channels;
	QString error;
};

// The sources and stream channels, with their scanned stream data, in one
// JSON file. A missing file is no error.
class StreamChannelDatabase
{
public:
	[[nodiscard]] static StreamChannelLoadResult load(const QString& path);
	[[nodiscard]] static bool save(
		const QString& path,
		const QVector<StreamSource>& sources,
		const QVector<ChannelEntry>& channels,
		QString& error);
};
