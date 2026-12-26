#include "PiconStore.hpp"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <cassert>

int main()
{
	const ChannelEntry channel {
		.name = QStringLiteral("Demo HD"),
		.serviceId = 0x132f,
		.transportStreamId = 0x03ef,
		.originalNetworkId = 1,
		.serviceType = 0x19,
		.dvbNamespace = 0x00c01234
	};
	assert(PiconStore::serviceReferenceFileName(channel)
		== QStringLiteral(
			"1_0_19_132F_3EF_1_C01234_0_0_0.png"));
	assert((PiconStore::candidateFileNames(channel) == QStringList {
		QStringLiteral("1_0_19_132F_3EF_1_C01234_0_0_0.png"),
		QStringLiteral("1_0_19_132F_3EF_1_C00000_0_0_0.png"),
		QStringLiteral("1_0_1_132F_3EF_1_C00000_0_0_0.png")
	}));

	QTemporaryDir temporaryDirectory;
	assert(temporaryDirectory.isValid());
	const auto importPath = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("pack"));
	assert(QDir {}.mkpath(importPath));
	QImage picon(100, 60, QImage::Format_ARGB32_Premultiplied);
	picon.fill(Qt::red);
	const auto importedFileName = QStringLiteral(
		"1_0_19_132f_3ef_1_c01234_0_0_0.png");
	assert(picon.save(QDir(importPath).filePath(importedFileName)));
	const auto unrelatedFileName = QStringLiteral(
		"1_0_1_9999_1_1_C00000_0_0_0.png");
	assert(picon.save(QDir(importPath).filePath(unrelatedFileName)));
	QFile ignoredFile(QDir(importPath).filePath(QStringLiteral("readme.txt")));
	assert(ignoredFile.open(QIODevice::WriteOnly));
	ignoredFile.write("not a picon");
	ignoredFile.close();

	PiconStore store(QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("data/picons")));
	assert(store.installedFileCount() == 0);
	const auto inspection = store.inspectFolder(importPath);
	assert(inspection.error.isEmpty());
	assert(inspection.files.size() == 2);
	assert(inspection.ignoredFileCount == 1);
	const auto matchingFiles = store.matchingFiles({channel}, inspection.files);
	assert(matchingFiles.size() == 1);
	assert(matchingFiles.cbegin().value()
		== QDir(importPath).filePath(importedFileName));
	const auto stagedPicons = store.resolve({channel}, inspection.files);
	assert(stagedPicons.value(channelIdentity(channel)).toLocalFile()
		== QDir(importPath).filePath(importedFileName));

	QString error;
	assert(store.apply(matchingFiles, error));
	assert(error.isEmpty());
	assert(store.installedFileCount() == 1);
	const auto installedPicons = store.resolve({channel});
	const auto installedPath = installedPicons.value(
		channelIdentity(channel)).toLocalFile();
	assert(QFile::exists(installedPath));
	assert(QImage(installedPath).size() == QSize(100, 60));
	auto movedChannel = channel;
	movedChannel.transportStreamId = 0x02bd;
	movedChannel.originalNetworkId = 0x0600;
	movedChannel.dvbNamespace = 0x00c00000;
	assert(store.resolve({movedChannel}).value(
		channelIdentity(movedChannel)).toLocalFile() == installedPath);
	assert(store.apply({{unrelatedFileName, installedPath}}, error));
	assert(store.installedFileCount() == 2);
	assert(QFile::exists(QDir(store.directoryPath()).filePath(
		unrelatedFileName)));
	const auto retainedFiles = store.matchingInstalledFiles({channel});
	QSet<QString> retainedFileNames;
	for (auto iterator = retainedFiles.cbegin(); iterator != retainedFiles.cend();
		++iterator)
	{
		retainedFileNames.insert(iterator.key());
	}
	assert(store.apply({}, error, true, retainedFileNames));
	assert(!QFile::exists(QDir(store.directoryPath()).filePath(
		unrelatedFileName)));
	assert(QFile::exists(installedPath));
	assert(store.installedFileCount() == 1);

	const auto assignmentPath = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("assigned.bmp"));
	picon.fill(Qt::blue);
	assert(picon.save(assignmentPath));
	const auto assignedFileName = PiconStore::serviceReferenceFileName(channel);
	assert(store.apply({{assignedFileName, assignmentPath}}, error));
	assert(QImage(QDir(store.directoryPath()).filePath(assignedFileName))
		.pixelColor(0, 0) == QColor(Qt::blue));
	assert(store.apply(inspection.files, error));
	assert(store.applyChannelChanges(
		{channel}, {}, {{channelIdentity(channel), assignmentPath}}, error));
	assert(QFile::exists(QDir(store.directoryPath()).filePath(unrelatedFileName)));
	assert(QImage(QDir(store.directoryPath()).filePath(assignedFileName))
		.pixelColor(0, 0) == QColor(Qt::blue));
	assert(store.applyChannelChanges(
		{channel}, matchingFiles, {{channelIdentity(channel), assignmentPath}}, error));
	assert(!QFile::exists(QDir(store.directoryPath()).filePath(unrelatedFileName)));
	assert(store.installedFileCount() == 1);
	assert(QImage(QDir(store.directoryPath()).filePath(assignedFileName))
		.pixelColor(0, 0) == QColor(Qt::blue));
	const auto namePack = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("names"));
	assert(QDir {}.mkpath(namePack));
	const auto demoPath = QDir(namePack).filePath(QStringLiteral("DemoHD.PNG"));
	assert(picon.save(demoPath));
	assert(picon.save(QDir(namePack).filePath(QStringLiteral("artsandcraftsplusstar.png"))));
	assert(picon.save(QDir(namePack).filePath(QStringLiteral("Été TV.png"))));
	const auto names = store.inspectFolder(namePack);
	assert(names.files.size() == 3);
	auto namedChannel = channel;
	namedChannel.name = QStringLiteral("Arts & Crafts+* UHD");
	assert(store.matchingFiles({namedChannel}, names.files).contains(
		QStringLiteral("artsandcraftsplusstar.png")));
	namedChannel.name = QStringLiteral("ÉTÉ TV");
	assert(store.matchingFiles({namedChannel}, names.files).contains(
		QStringLiteral("été tv.png")));
	const auto identity = channelIdentity(channel);
	assert(store.resolve({channel}, names.files).value(identity).toLocalFile() == demoPath);
	auto mixed = names.files;
	mixed.insert(assignedFileName, assignmentPath);
	assert(store.resolve({channel}, mixed).value(identity).toLocalFile() == assignmentPath);
	assert(store.matchingFiles({movedChannel}, mixed).contains(assignedFileName));
	assert(store.resolve({channel}, mixed, {{identity, demoPath}})
		.value(identity).toLocalFile() == demoPath);
	assert(store.applyChannelChanges({channel}, names.files, {}, error));
	assert(store.matchingInstalledFiles({channel}).contains(QStringLiteral("demohd.png")));
	assert(store.resolve({channel}).value(identity).toLocalFile()
		== QDir(store.directoryPath()).filePath(QStringLiteral("demohd.png")));
	assert(store.applyChannelChanges({channel}, {}, {{identity, assignmentPath}}, error));
	assert(store.resolve({channel}).value(identity).toLocalFile()
		== QDir(store.directoryPath()).filePath(assignedFileName));
	return 0;
}
