#include "HttpTransportStream.hpp"
#include "StreamChannels.hpp"

#include <QTemporaryDir>

#include <cassert>
#include <vector>

namespace
{
	const QByteArray Playlist {
		"\xef\xbb\xbf#EXTM3U \n"
		"#EXTVLCOPT--http-reconnect=true\n"
		"#EXTINF:-1,Das Erste HD\n"
		"#EXTVLCOPT:program=10301\n"
		"http://192.168.1.102:8001/1:0:19:283D:3FB:1:C00000:0:0:0:\n"
		"#EXTINF:-1 tvg-name=\"A, B\",Radio Bremen\r\n"
		"http://192.168.1.102:8001/1:0:2:2F1C:41B:1:C00000:0:0:0:\r\n"
		"#EXTINF:-1,Web stream\n"
		"https://example.org/live/stream.ts\n"
	};

	const QByteArray Bouquets {R"json({"services": [
		{"servicereference": "1:7:1:0:0:0:0:0:0:0:FROM BOUQUET \"userbouquet.favourites.tv\" ORDER BY bouquet",
		 "program": 0, "servicename": "Favourites (TV)", "pos": 1}], "pos": 1})json"};

	const QByteArray Services {R"json({"services": [
		{"servicereference": "1:0:19:283D:3FB:1:C00000:0:0:0:", "program": 10301, "servicename": "Das Erste HD"},
		{"servicereference": "1:64:1:0:0:0:0:0:0:0::News", "program": 0, "servicename": "News"},
		{"servicereference": "1:134:1:0:0:0:0:0:0:0:FROM BOUQUET \"alternatives.zdfhd.tv\" ORDER BY bouquet",
		 "program": 0, "servicename": "ZDF HD"},
		{"servicereference": "4097:0:1:0:0:0:0:0:0:0:http%3a//example.org/a.m3u8:Web", "program": 0, "servicename": "Web"}
	]})json"};
}

int main()
{
	// Service references.
	const auto reference = parseEnigma2ServiceReference(QStringLiteral("1:0:19:283D:3FB:1:C00000:0:0:0:"));
	assert(reference.has_value());
	assert(reference->serviceType == 0x19);
	assert(reference->serviceId == 0x283d);
	assert(reference->transportStreamId == 0x3fb);
	assert(reference->originalNetworkId == 1);
	assert(reference->dvbNamespace == 0xc00000U);
	assert(!parseEnigma2ServiceReference(QStringLiteral("1:64:1:0:0:0:0:0:0:0::News")).has_value());
	assert(!parseEnigma2ServiceReference(QStringLiteral("1:0:19")).has_value());
	assert(playableEnigma2Reference(
		QStringLiteral("1:134:1:0:0:0:0:0:0:0:FROM BOUQUET \"alternatives.zdfhd.tv\" ORDER BY bouquet")));
	assert(!playableEnigma2Reference(
		QStringLiteral("1:7:1:0:0:0:0:0:0:0:FROM BOUQUET \"userbouquet.favourites.tv\" ORDER BY bouquet")));

	// Playlists.
	const auto items = parseM3uPlaylist(Playlist);
	assert(items.size() == 3);
	assert(items[0].name == QStringLiteral("Das Erste HD"));
	assert(items[0].program == 10301);
	assert(items[1].name == QStringLiteral("Radio Bremen"));
	assert(items[1].program == 0);
	assert(items[2].url == QUrl {QStringLiteral("https://example.org/live/stream.ts")});

	const StreamSource receiver {
		.id = QStringLiteral("r1"),
		.name = QStringLiteral("Receiver"),
		.kind = StreamSource::Kind::Enigma2,
		.host = QStringLiteral("192.168.1.102"),
		.bouquetIds = {{QStringLiteral("1:7:1:0:0:0:0:0:0:0:FROM BOUQUET \"x.tv\""), QStringLiteral("b3")}}
	};
	const auto erste = streamChannelEntry(items[0], receiver);
	assert(isStreamChannel(erste));
	assert(erste.type == QStringLiteral("TV"));
	assert(erste.satelliteName == QStringLiteral("Receiver"));
	assert(channelIdentity(erste) == QStringLiteral("12582912:1019:1:10301@r1"));
	const auto radio = streamChannelEntry(items[1], receiver);
	assert(radio.type == QStringLiteral("Radio"));
	const auto web = streamChannelEntry(items[2], receiver);
	assert(channelIdentity(web).startsWith(QStringLiteral("url-")));
	assert(channelIdentity(web).endsWith(QStringLiteral("@r1")));
	assert(channelIdentity(web) == channelIdentity(streamChannelEntry(items[2], receiver)));
	// A tuner channel with the same service keeps its own identity.
	auto tunerChannel = erste;
	tunerChannel.streamUrl.clear();
	assert(channelIdentity(tunerChannel) == QStringLiteral("12582912:1019:1:10301"));

	// OpenWebif.
	const auto bouquets = parseOpenWebifBouquets(Bouquets);
	assert(bouquets.size() == 1);
	assert(bouquets[0].name == QStringLiteral("Favourites (TV)"));
	const auto services = parseOpenWebifServices(Services, QStringLiteral("192.168.1.102"), 8001);
	assert(services.size() == 2);
	assert(services[0].url.toString() == QStringLiteral("http://192.168.1.102:8001/1:0:19:283D:3FB:1:C00000:0:0:0:"));
	assert(services[1].name == QStringLiteral("ZDF HD"));
	assert(services[1].url.path(QUrl::FullyDecoded).contains(QStringLiteral("\"alternatives.zdfhd.tv\"")));
	const auto bouquetUrl = openWebifServicesUrl(QStringLiteral("box"), 80, bouquets[0].reference);
	assert(bouquetUrl.toString(QUrl::FullyEncoded).startsWith(QStringLiteral("http://box/api/getservices?sRef=1%3A7%3A1")));
	assert(openWebifServicesUrl(QStringLiteral("box"), 8080).port() == 8080);

	// The file keeps sources, channels and scanned streams.
	QTemporaryDir directory;
	assert(directory.isValid());
	const auto path = directory.filePath(QStringLiteral("stream-channels.json"));
	assert(StreamChannelDatabase::load(path).error.isEmpty());
	auto scanned = erste;
	scanned.pmtPid = 0x64;
	scanned.pcrPid = 0x1ff;
	scanned.videoPid = 0x1ff;
	scanned.videoType = 1;
	scanned.streams = {
		ChannelStream {.pid = 0x1ff, .streamType = 0x1b, .kind = QStringLiteral("Video")},
		ChannelStream {.pid = 0x200, .streamType = 0x04, .kind = QStringLiteral("Audio"), .language = QStringLiteral("deu")}
	};
	QString error;
	assert(StreamChannelDatabase::save(path, {receiver}, {scanned, tunerChannel, web}, error));
	const auto loaded = StreamChannelDatabase::load(path);
	assert(loaded.error.isEmpty());
	assert(loaded.sources == QVector<StreamSource> {receiver});
	assert(loaded.channels.size() == 2);
	assert(loaded.channels[0] == scanned);
	assert(channelIdentity(loaded.channels[1]) == channelIdentity(web));

	// Channels of a source that is gone are dropped.
	assert(StreamChannelDatabase::save(path, {}, {scanned}, error));
	assert(StreamChannelDatabase::load(path).channels.isEmpty());

	// A satellite search neither replaces nor clears stream channels.
	auto merged = mergeChannelScanEntries({scanned}, {tunerChannel});
	assert(merged.size() == 2);
	assert(merged[0] == scanned);
	merged = clearUnavailableScannedSatelliteEntries({scanned}, {0}, {});
	assert(merged.size() == 1);

	// HTTP data arrives in pieces of any size; whole packets come out, from
	// the first packet start on and again after garbage.
	std::vector<std::byte> stream {std::byte {1}, std::byte {2}};
	for (int packet = 0; packet < 6; ++packet)
	{
		stream.push_back(std::byte {0x47});
		stream.insert(stream.end(), 187, std::byte {static_cast<unsigned char>(packet)});
		if (packet == 3)
		{
			stream.push_back(std::byte {9});
		}
	}
	HttpTransportStream::Packetizer packetizer;
	std::vector<std::byte> delivered;
	const HttpTransportStream::Data collect = [&delivered](std::span<const std::byte> data)
	{
		assert(data.size() % HttpTransportStream::PacketSize == 0);
		delivered.insert(delivered.end(), data.begin(), data.end());
	};
	for (std::size_t offset = 0; offset < stream.size(); offset += 100)
	{
		packetizer.append(std::span {stream}.subspan(offset, std::min<std::size_t>(100, stream.size() - offset)), collect);
	}
	// Packets 0 to 3 before the stray byte; after it, packets 4 and 5 are not
	// yet three in a row, so they wait for more data.
	assert(delivered.size() == 4 * HttpTransportStream::PacketSize);
	for (std::size_t packet = 0; packet < 4; ++packet)
	{
		assert(delivered[packet * HttpTransportStream::PacketSize] == std::byte {0x47});
		assert(delivered[packet * HttpTransportStream::PacketSize + 1] == std::byte {static_cast<unsigned char>(packet)});
	}
	std::vector<std::byte> more {std::byte {0x47}};
	more.insert(more.end(), 187, std::byte {6});
	packetizer.append(more, collect);
	assert(delivered.size() == 7 * HttpTransportStream::PacketSize);
	assert(delivered[6 * HttpTransportStream::PacketSize + 1] == std::byte {6});
	return 0;
}
