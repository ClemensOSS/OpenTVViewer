#include "ChannelListModel.hpp"

#include <cassert>

int main()
{
	ChannelListModel routes;
	const ChannelEntry satellite {
		.name = QStringLiteral("News"),
		.satellitePosition = 192,
		.serviceId = 42
	};
	auto stream = satellite;
	stream.satelliteName = QStringLiteral("Receiver");
	stream.sourceId = QStringLiteral("box");
	stream.streamUrl = QStringLiteral("http://example.test/news");
	routes.setEntries({satellite, satellite, stream});
	assert(routes.count() == 2);
	assert(routes.index(0).data(ChannelListModel::NameRole).toString() == satellite.name);
	assert(routes.index(1).data(ChannelListModel::NameRole).toString() == satellite.name);
	assert(routes.index(0).data(ChannelListModel::IdentityRole)
		!= routes.index(1).data(ChannelListModel::IdentityRole));
	assert(routes.removeVisibleRow(1));
	assert(routes.count() == 1);

	ChannelListModel model;
	model.setEntries({
		{
			.name = QStringLiteral("Zulu Radio"),
			.provider = QStringLiteral("Radio Provider"),
			.satelliteName = QStringLiteral("Astra 19.2E"),
			.type = QStringLiteral("Radio"),
			.satellitePosition = 192,
			.serviceId = 20,
			.frequencyKhz = 12000000
		},
		{
			.name = QStringLiteral("Alpha TV"),
			.provider = QStringLiteral("TV Provider"),
			.satelliteName = QStringLiteral("Hot Bird 13E"),
			.type = QStringLiteral("TV"),
			.satellitePosition = 130,
			.serviceId = 10,
			.frequencyKhz = 11000000,
			.encrypted = true
		},
		{
			.name = QStringLiteral("Alpha TV Updated"),
			.provider = QStringLiteral("Updated Provider"),
			.satelliteName = QStringLiteral("Hot Bird 13E"),
			.type = QStringLiteral("TV"),
			.satellitePosition = 130,
			.serviceId = 10,
			.frequencyKhz = 11000000,
			.encrypted = true
		}
	});

	assert(model.count() == 2);
	assert(model.index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Alpha TV Updated"));
	assert(model.index(0, 0).data(ChannelListModel::EncryptedRole).toBool());
	const auto alphaIdentity = model.identityForVisibleRow(0);
	assert(!alphaIdentity.isEmpty());
	assert(model.index(0, 0).data(ChannelListModel::IdentityRole).toString()
		== alphaIdentity);
	model.setFavouriteIdentities({alphaIdentity});
	assert(model.index(0, 0).data(ChannelListModel::FavouriteRole).toBool());
	assert(!model.index(1, 0).data(ChannelListModel::FavouriteRole).toBool());

	model.setFilterText(QStringLiteral("radio provider"));
	assert(model.count() == 0);
	assert(model.filterColumns() == QStringList {QStringLiteral("name")});
	model.setFilterColumnEnabled(QStringLiteral("provider"), true);
	assert(model.count() == 1);
	assert(model.index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Zulu Radio"));

	model.setFilterText(QStringLiteral("hot bird"));
	assert(model.count() == 0);
	model.setFilterColumnEnabled(QStringLiteral("satellite"), true);
	assert(model.count() == 1);
	assert(model.index(0, 0).data(ChannelListModel::ServiceIdRole).toInt() == 10);
	assert(model.index(0, 0).data(ChannelListModel::ProviderRole).toString()
		== QStringLiteral("Updated Provider"));

	model.setFilterColumnEnabled(QStringLiteral("name"), false);
	model.setFilterColumnEnabled(QStringLiteral("provider"), false);
	model.setFilterColumnEnabled(QStringLiteral("satellite"), false);
	assert(model.count() == 2);
	model.setFilterColumnEnabled(QStringLiteral("provider"), true);

	model.setFilterText(QStringLiteral("missing"));
	assert(model.count() == 0);

	model.setFilterText({});
	assert(model.count() == 2);
	model.sortByColumn(QStringLiteral("frequency"));
	assert(model.sortColumn() == QStringLiteral("frequency"));
	assert(model.sortAscending());
	assert(model.index(0, 0).data(ChannelListModel::FrequencyKhzRole).toUInt()
		== 11000000U);

	model.sortByColumn(QStringLiteral("frequency"));
	assert(!model.sortAscending());
	assert(model.index(0, 0).data(ChannelListModel::FrequencyKhzRole).toUInt()
		== 12000000U);

	model.setFilterText(QStringLiteral("updated provider"));
	assert(model.removeVisibleRow(0));
	assert(model.count() == 0);
	assert(model.entries().size() == 1);
	assert(model.entries().front().name == QStringLiteral("Zulu Radio"));
	assert(!model.removeVisibleRow(0));

	ChannelListModel orderedModel;
	orderedModel.setSortingEnabled(false);
	orderedModel.setEntries({
		{
			.name = QStringLiteral("Zulu"),
			.serviceId = 1
		},
		{
			.name = QStringLiteral("Alpha"),
			.serviceId = 2
		}
	});
	assert(orderedModel.index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Zulu"));
	assert(orderedModel.index(1, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Alpha"));
	assert(orderedModel.index(0, 0).data(ChannelListModel::SourceIndexRole).toInt()
		== 0);
	assert(orderedModel.index(1, 0).data(ChannelListModel::SourceIndexRole).toInt()
		== 1);
	assert(orderedModel.moveVisibleRow(0, 1));
	assert(orderedModel.index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Alpha"));
	assert(orderedModel.index(1, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Zulu"));
	assert(!orderedModel.moveVisibleRow(-1, 0));
	orderedModel.setFilterText(QStringLiteral("alpha"));
	assert(orderedModel.count() == 1);
	assert(orderedModel.index(0, 0).data(ChannelListModel::SourceIndexRole).toInt()
		== 0);
	assert(!orderedModel.moveVisibleRow(0, 0));

	const QVector<ChannelEntry> existingChannels {
		{
			.name = QStringLiteral("Old Astra"),
			.satellitePosition = 192,
			.serviceId = 1,
			.transportStreamId = 1,
			.originalNetworkId = 1,
			.dvbNamespace = 0x00c00000
		},
		{
			.name = QStringLiteral("Keep Hot Bird"),
			.satellitePosition = 130,
			.serviceId = 2,
			.transportStreamId = 2,
			.originalNetworkId = 2,
			.dvbNamespace = 0x00820000
		},
		{
			.name = QStringLiteral("Keep Offline Astra"),
			.satellitePosition = 192,
			.serviceId = 4,
			.transportStreamId = 4,
			.originalNetworkId = 1,
			.dvbNamespace = 0x00c00000
		}
	};
	const QVector<ChannelEntry> scannedAstraChannels {
		{
			.name = QStringLiteral("Updated Astra"),
			.satellitePosition = 192,
			.serviceId = 1,
			.transportStreamId = 1,
			.originalNetworkId = 1,
			.dvbNamespace = 0x00c00000
		},
		{
			.name = QStringLiteral("New Astra"),
			.satellitePosition = 192,
			.serviceId = 3,
			.transportStreamId = 3,
			.originalNetworkId = 1,
			.dvbNamespace = 0x00c00000
		}
	};
	const auto mergedAstra = mergeChannelScanEntries(
		existingChannels,
		scannedAstraChannels);
	assert(mergedAstra.size() == 4);
	assert(mergedAstra[0].name == QStringLiteral("Updated Astra"));
	assert(mergedAstra[1].name == QStringLiteral("Keep Hot Bird"));
	assert(mergedAstra[2].name == QStringLiteral("Keep Offline Astra"));
	assert(mergedAstra[3].name == QStringLiteral("New Astra"));

	const ChannelEntry oldVrt {
		.name = QStringLiteral("VRT 1"),
		.provider = QStringLiteral("VRT"),
		.satelliteName = QStringLiteral("Astra 19.2E"),
		.type = QStringLiteral("TV"),
		.satellitePosition = 192,
		.serviceId = 21025,
		.transportStreamId = 1043,
		.originalNetworkId = 1,
		.dvbNamespace = 0x00c00000,
		.frequencyKhz = 12188000,
		.symbolRate = 29900000,
		.polarization = 0
	};
	const ChannelEntry currentVrt {
		.name = QStringLiteral("VRT 1 HD"),
		.provider = QStringLiteral("VRT"),
		.satelliteName = QStringLiteral("Astra 19.2E"),
		.type = QStringLiteral("TV"),
		.satellitePosition = 192,
		.serviceId = 21025,
		.transportStreamId = 3225,
		.originalNetworkId = 3,
		.dvbNamespace = 0x00c00000,
		.frequencyKhz = 12188000,
		.symbolRate = 29900000,
		.polarization = 0
	};
	QHash<QString, QString> identityReplacements;
	const auto mergedVrt = mergeChannelScanEntries(
		{oldVrt, currentVrt},
		{currentVrt},
		&identityReplacements);
	assert(mergedVrt.size() == 1);
	assert(mergedVrt.front().name == QStringLiteral("VRT 1 HD"));
	assert(identityReplacements.value(channelIdentity(oldVrt))
		== channelIdentity(currentVrt));

	const ChannelEntry oldMovedService {
		.name = QStringLiteral("Demo News"),
		.provider = QStringLiteral("Demo Provider"),
		.type = QStringLiteral("TV"),
		.satellitePosition = 192,
		.serviceId = 40,
		.transportStreamId = 10,
		.originalNetworkId = 1,
		.dvbNamespace = 0x00c00000,
		.frequencyKhz = 11000000,
		.polarization = 1
	};
	auto movedService = oldMovedService;
	movedService.serviceId = 72;
	movedService.transportStreamId = 20;
	movedService.originalNetworkId = 3;
	movedService.frequencyKhz = 12000000;
	movedService.polarization = 0;
	const auto mergedMovedService = mergeChannelScanEntries(
		{oldMovedService},
		{movedService},
		&identityReplacements);
	assert(mergedMovedService.size() == 1);
	assert(channelIdentity(mergedMovedService.front())
		== channelIdentity(movedService));
	assert(identityReplacements.value(channelIdentity(oldMovedService))
		== channelIdentity(movedService));
	const auto referenceReplacements = matchChannelIdentityReplacements(
		{oldMovedService},
		{movedService});
	assert(referenceReplacements.value(channelIdentity(oldMovedService))
		== channelIdentity(movedService));

	const auto clearedAstra = clearUnavailableScannedSatelliteEntries(
		mergedAstra,
		{192},
		{channelIdentity(mergedAstra[0]), channelIdentity(mergedAstra[3])});
	assert(clearedAstra.size() == 3);
	assert(clearedAstra[0].name == QStringLiteral("Updated Astra"));
	assert(clearedAstra[1].name == QStringLiteral("Keep Hot Bird"));
	assert(clearedAstra[2].name == QStringLiteral("New Astra"));
	return 0;
}
