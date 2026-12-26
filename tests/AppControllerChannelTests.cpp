#include "AppController.hpp"
#include "ChannelListModel.hpp"
#include "Enigma2ChannelDatabase.hpp"
#include "LocalizationManager.hpp"
#include "PiconStore.hpp"

#include "opentv/core/TsInspector.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cassert>

namespace
{
	void testImportedBouquetReplacement()
	{
		AppController controller;
		auto *editor = controller.bouquetEditor();
		StreamSource source;
		source.id = QStringLiteral("playlist1");
		source.name = QStringLiteral("Imported");
		source.kind = StreamSource::Kind::Playlist;
		ChannelEntry channel;
		channel.name = QStringLiteral("Test stream");
		channel.streamUrl = QStringLiteral("http://example.invalid/channel");
		channel.sourceId = source.id;
		const StreamImportList list {playlistImportKey(), source.name, {channelIdentity(channel)}};

		// Make only the second write fail, then check both the live and saved lists.
		const auto path = controller.favouritesDatabasePath();
		const auto backup = path + QStringLiteral(".bak");
		const auto checkFailedSave = [&](bool importing)
		{
			assert(QFile::rename(path, backup));
			assert(QDir {}.mkdir(path));
			const auto error = importing
				? controller.applyStreamImport(source, {channel}, {list}, true)
				: controller.removeStreamSource(source.id);
			assert(!error.isEmpty());
			assert(QDir {}.rmdir(path));
			assert(QFile::rename(backup, path));
			const auto expectedCount = importing ? 0 : 1;
			assert(controller.streamSources().size() == expectedCount);
			assert(controller.streamChannels().size() == expectedCount);
			assert(controller.bouquets().size() == expectedCount);
			AppController reloaded;
			assert(reloaded.streamSources().size() == expectedCount);
			assert(reloaded.streamChannels().size() == expectedCount);
			assert(reloaded.bouquets().size() == expectedCount);
		};
		checkFailedSave(true);
		assert(controller.applyStreamImport(source, {channel}, {list}, true).isEmpty());
		assert(controller.bouquets().size() == 1);
		checkFailedSave(false);

		// The source still references its original bouquet after the user deletes it.
		editor->begin();
		assert(editor->removeBouquet(1));
		assert(editor->addBouquet(QStringLiteral("Personal")) == 1);
		assert(editor->apply());
		const auto personalId = controller.bouquets().first().toMap().value(QStringLiteral("id")).toString();
		source = controller.streamSources().first();
		assert(controller.applyStreamImport(source, {channel}, {list}, true).isEmpty());
		assert(controller.bouquets().size() == 2);
		assert(controller.availableBouquetChannelIds(personalId).isEmpty());
		assert(!editor->hasPendingChanges());
		assert(editor->bouquets().size() == 3);

		assert(editor->renameBouquet(1, QStringLiteral("Draft")));
		source = controller.streamSources().first();
		assert(controller.applyStreamImport(source, {channel}, {list}, true).isEmpty());
		assert(editor->hasPendingChanges());
		assert(editor->bouquets()[1].toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Draft"));
		editor->restore();

		editor->setCurrentBouquet(2);
		assert(editor->model()->rowCount() == 1);
		assert(controller.removeStreamSource(source.id).isEmpty());
		assert(controller.bouquets().size() == 1);
		assert(controller.bouquets().first().toMap().value(QStringLiteral("id")).toString() == personalId);
		assert(!editor->hasPendingChanges());
		assert(editor->currentBouquet() == 0);

		// If another bouquet was selected, keep it selected at its new position.
		assert(controller.applyStreamImport(source, {channel}, {list}, true).isEmpty());
		editor->setCurrentBouquet(1);
		assert(editor->moveBouquet(1, 2));
		assert(editor->apply());
		assert(editor->currentBouquet() == 2);
		assert(controller.removeStreamSource(source.id).isEmpty());
		assert(editor->currentBouquet() == 1);
		assert(!editor->hasPendingChanges());
	}

	void waitForPiconOperation(AppController& controller)
	{
		if (!controller.piconImportActive())
		{
			return;
		}
		QEventLoop loop;
		QObject::connect(
			&controller,
			&AppController::piconImportActiveChanged,
			&loop,
			[&controller, &loop]()
			{
				if (!controller.piconImportActive())
				{
					loop.quit();
				}
			});
		loop.exec();
	}
}

int main(int argumentCount, char *arguments[])
{
	QTemporaryDir temporaryDirectory;
	assert(temporaryDirectory.isValid());
#ifdef Q_OS_WIN
	qputenv("APPDATA", (temporaryDirectory.path() + QStringLiteral("/config")).toUtf8());
	qputenv("LOCALAPPDATA", (temporaryDirectory.path() + QStringLiteral("/data")).toUtf8());
#else
	qputenv("XDG_CONFIG_HOME", (temporaryDirectory.path() + QStringLiteral("/config")).toUtf8());
	qputenv("XDG_DATA_HOME", (temporaryDirectory.path() + QStringLiteral("/data")).toUtf8());
	qputenv("XDG_STATE_HOME", (temporaryDirectory.path() + QStringLiteral("/state")).toUtf8());
#endif

	QCoreApplication application(argumentCount, arguments);
	QCoreApplication::setApplicationName(QStringLiteral("OpenTVViewer"));
	{
		LocalizationManager localization;
		int languageChanges = 0;
		QObject::connect(&localization, &LocalizationManager::languageChanged,
			&application, [&languageChanges]()
			{
				++languageChanges;
			});
		for (const auto& value : LocalizationManager::languages())
		{
			const auto language = value.toMap().value(QStringLiteral("value")).toString();
			assert(LocalizationManager::supportsLanguage(language));
			assert(LocalizationManager::languageAvailable(language));
		}
		assert(localization.setLanguage(QStringLiteral("nl")));
		const auto translated = QCoreApplication::translate("ChannelListWindow", "Channel Editor");
		assert(translated != QStringLiteral("Channel Editor"));
		assert(!localization.setLanguage(QStringLiteral("missing")));
		assert(QCoreApplication::translate("ChannelListWindow", "Channel Editor") == translated);
		assert(languageChanges == 1);
		assert(localization.setLanguage(QStringLiteral("en")));
		assert(QCoreApplication::translate("ChannelListWindow", "Channel Editor")
			== QStringLiteral("Channel Editor"));
		assert(languageChanges == 2);
	}
	const auto dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	assert(QDir {}.mkpath(dataDirectory));

	QFile database(dataDirectory + QStringLiteral("/lamedb"));
	assert(database.open(QIODevice::WriteOnly));
	const QByteArray contents {
		"eDVB services /4/\n"
		"transponders\n"
		"00c00000:0001:0001\n"
		"\ts 11494000:22000000:0:3:192:2:0:1:2:3:2\n"
		"/\n"
		"end\n"
		"services\n"
		"006c:00c00000:0001:0001:25:0:0\n"
		"Demo HD\n"
		"p:Demo Provider,c:00006d,c:03006d,c:050007,c:18006c,C:0b00\n"
		"006e:00c00000:0001:0001:2:0:0\n"
		"Demo Radio\n"
		"p:Radio Provider,c:12006e\n"
		"end\n"
		"Have a lot of bugs!\n"
	};
	assert(database.write(contents) == contents.size());
	database.close();

	QFile satellites(dataDirectory + QStringLiteral("/satellites.xml"));
	assert(satellites.open(QIODevice::WriteOnly));
	const QByteArray satelliteContents {
		"<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
		"<satellites>\n"
		"  <sat name=\"Astra 19.2E\" position=\"192\">\n"
		"    <transponder frequency=\"11494000\" symbol_rate=\"22000000\" "
			"polarization=\"0\" fec_inner=\"2\" system=\"1\" modulation=\"2\" />\n"
		"    <transponder frequency=\"10729000\" symbol_rate=\"23500000\" "
			"polarization=\"1\" fec_inner=\"3\" system=\"1\" modulation=\"2\" />\n"
		"  </sat>\n"
		"</satellites>\n"
	};
	assert(satellites.write(satelliteContents) == satelliteContents.size());
	satellites.close();
	const auto settingsDirectory = QStandardPaths::writableLocation(
		QStandardPaths::AppConfigLocation);
	assert(QDir {}.mkpath(settingsDirectory));
	{
		QSettings legacyPlaybackSettings(
			settingsDirectory + QStringLiteral("/settings.ini"),
			QSettings::IniFormat);
		legacyPlaybackSettings.setValue(
			QStringLiteral("viewer/playbackBackend"),
			QStringLiteral("qt"));
		legacyPlaybackSettings.sync();
		AppController migratedController;
		assert(migratedController.playbackBackend()
			== QStringLiteral("gstreamer"));
		legacyPlaybackSettings.remove(QStringLiteral("viewer/playbackBackend"));
		legacyPlaybackSettings.sync();
	}

	AppController controller;
	const auto documents = controller.licenseDocuments();
	assert(documents.size() >= 4);
	assert(documents.front().toMap().value(QStringLiteral("text")).toString()
		.contains(QStringLiteral("# Third-party notices")));
	for (const auto& document : documents)
	{
		assert(!document.toMap().value(QStringLiteral("text")).toString().isEmpty());
	}
	int playbackConfigurationChangeCount = 0;
	int subtitleStyleChangeCount = 0;
	QObject::connect(&controller, &AppController::playbackConfigurationChanged,
		&application, [&playbackConfigurationChangeCount]()
		{
			++playbackConfigurationChangeCount;
		});
	QObject::connect(&controller, &AppController::subtitleStyleChanged,
		&application, [&subtitleStyleChangeCount]()
		{
			++subtitleStyleChangeCount;
		});
	auto *model = qobject_cast<ChannelListModel *>(controller.channelListModel());
	assert(model != nullptr);
	assert(controller.uiColorScheme() == QStringLiteral("system"));
	assert(controller.uiAccentColor() == QStringLiteral("system"));
	assert(controller.uiDensity() == QStringLiteral("compact"));
	assert(controller.uiAlternatingRows());
	assert(controller.uiSeparatorStyle() == QStringLiteral("subtle"));
	assert(controller.uiLanguage() == QStringLiteral("en"));
	assert(controller.uiLanguages().size() == 5);
	const QStringList defaultMenuSections {
		QStringLiteral("file"),
		QStringLiteral("favourites"),
		QStringLiteral("view"),
		QStringLiteral("settings"),
		QStringLiteral("playback"),
		QStringLiteral("help")
	};
	assert(controller.viewerTopMenuSections() == defaultMenuSections);
	assert(controller.viewerContextMenuEnabled());
	assert(controller.viewerContextMenuSections() == defaultMenuSections);
	assert(controller.channelPaneEnabled());
	assert(controller.channelPaneStartTab() == QStringLiteral("last"));
	assert(controller.channelPaneFavouritesTab());
	assert(controller.channelPaneAllChannelsTab());
	assert(!controller.applyLocalizationSettings(QStringLiteral("invalid")));
	assert(controller.applyLocalizationSettings(QStringLiteral("nl")));
	assert(controller.uiLanguage() == QStringLiteral("nl"));
	assert(!controller.applyViewerMenuSettings(
		{QStringLiteral("file"), QStringLiteral("invalid")},
		true,
		defaultMenuSections));
	assert(!controller.applyChannelPaneSettings(true, QStringLiteral("invalid"), true, true));
	assert(controller.applyViewerMenuSettings(
		{QStringLiteral("favourites"), QStringLiteral("view")},
		false,
		{QStringLiteral("file"), QStringLiteral("playback")}));
	assert(controller.applyChannelPaneSettings(false, QStringLiteral("channels"), false, true));
	assert(controller.viewerTopMenuSections()
		== QStringList({QStringLiteral("favourites"), QStringLiteral("view")}));
	assert(!controller.viewerContextMenuEnabled());
	assert(controller.viewerContextMenuSections()
		== QStringList({QStringLiteral("file"), QStringLiteral("playback")}));
	assert(!controller.channelPaneEnabled());
	assert(controller.channelPaneStartTab() == QStringLiteral("channels"));
	assert(!controller.channelPaneFavouritesTab());
	assert(controller.applyChannelPaneSettings(true, QStringLiteral("last"), true, true));
	controller.setChannelPaneLastTab(QStringLiteral("b2"));
	assert(controller.channelPaneLastTab() == QStringLiteral("b2"));
	controller.setChannelPaneLastTab(QStringLiteral("favourites"));
	assert(!controller.applyUiAppearanceSettings(
		QStringLiteral("invalid"),
		QStringLiteral("system"),
		QStringLiteral("compact"),
		true,
		QStringLiteral("subtle")));
	assert(!controller.applyUiAppearanceSettings(
		QStringLiteral("dark"),
		QStringLiteral("invalid"),
		QStringLiteral("compact"),
		true,
		QStringLiteral("subtle")));
	assert(controller.applyUiAppearanceSettings(
		QStringLiteral("oled"),
		QStringLiteral("#3584E4"),
		QStringLiteral("standard"),
		false,
		QStringLiteral("strong")));
	assert(controller.uiColorScheme() == QStringLiteral("oled"));
	assert(controller.uiAccentColor() == QStringLiteral("#3584e4"));
	assert(controller.uiDensity() == QStringLiteral("standard"));
	assert(!controller.uiAlternatingRows());
	assert(controller.uiSeparatorStyle() == QStringLiteral("strong"));
	const auto oledPalette = controller.uiPaletteFor(
		QStringLiteral("oled"),
		QStringLiteral("#3584e4"),
		QStringLiteral("strong"));
	assert(oledPalette.value(QStringLiteral("window")).value<QColor>()
		== QColor(QStringLiteral("#000000")));
	assert(oledPalette.value(QStringLiteral("highlight")).value<QColor>()
		== QColor(QStringLiteral("#3584e4")));
	const auto primaryPiconPackPath = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("primary-picon-pack"));
	const auto secondaryPiconPackPath = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("secondary-picon-pack"));
	assert(QDir {}.mkpath(primaryPiconPackPath));
	assert(QDir {}.mkpath(secondaryPiconPackPath));
	const auto piconChannel = model->entries().front();
	const auto piconFileName = PiconStore::serviceReferenceFileName(
		piconChannel);
	QImage piconImage(100, 60, QImage::Format_ARGB32_Premultiplied);
	piconImage.fill(Qt::cyan);
	assert(piconImage.save(
		QDir(primaryPiconPackPath).filePath(piconFileName)));
	assert(piconImage.save(QDir(primaryPiconPackPath).filePath(
		QStringLiteral("1_0_1_9999_1_1_C00000_0_0_0.png"))));
	piconImage.fill(Qt::blue);
	assert(piconImage.save(
		QDir(secondaryPiconPackPath).filePath(piconFileName)));
	controller.beginChannelListEdit();
	assert(controller.importPiconFolder(
		QStringLiteral("primary"),
		QUrl::fromLocalFile(primaryPiconPackPath)));
	assert(controller.piconImportActive());
	assert(!controller.channelListHasPendingChanges());
	waitForPiconOperation(controller);
	assert(controller.channelListHasPendingChanges());
	assert(controller.importPiconFolder(
		QStringLiteral("secondary"),
		QUrl::fromLocalFile(secondaryPiconPackPath)));
	assert(controller.piconImportActive());
	waitForPiconOperation(controller);
	assert(controller.channelListHasPendingChanges());
	assert(controller.primaryPiconCount() == 2);
	assert(controller.primaryAssignedPiconCount() == 1);
	assert(controller.secondaryPiconCount() == 1);
	assert(controller.secondaryAssignedPiconCount() == 1);
	QEventLoop piconApplyLoop;
	QObject::connect(
		&controller,
		&AppController::piconImportActiveChanged,
		&piconApplyLoop,
		[&controller, &piconApplyLoop]()
		{
			if (!controller.piconImportActive())
			{
				piconApplyLoop.quit();
			}
		});
	assert(controller.applyChannelListChanges());
	assert(controller.piconImportActive());
	piconApplyLoop.exec();
	assert(!controller.channelListHasPendingChanges());
	assert(QFile::exists(QDir(controller.primaryPiconDirectory()).filePath(
		piconFileName)));
	assert(QFile::exists(QDir(controller.secondaryPiconDirectory()).filePath(
		piconFileName)));
	const auto piconIdentity = channelIdentity(piconChannel);
	QUrl visiblePicon;
	auto piconRow = -1;
	for (auto row = 0; row < model->rowCount(); ++row)
	{
		if (model->index(row, 0).data(ChannelListModel::IdentityRole).toString()
			== piconIdentity)
		{
			piconRow = row;
			visiblePicon = model->index(row, 0).data(
				ChannelListModel::PiconRole).toUrl();
			break;
		}
	}
	assert(piconRow >= 0);
	assert(visiblePicon.isLocalFile());
	assert(visiblePicon.toLocalFile().startsWith(
		controller.primaryPiconDirectory()));
	assert(controller.channelListPiconSet() == QStringLiteral("primary"));
	assert(controller.programmeOverlayPiconSet() == QStringLiteral("primary"));
	assert(!controller.applyPiconDisplaySettings(
		QStringLiteral("invalid"),
		QStringLiteral("primary")));
	assert(controller.applyPiconDisplaySettings(
		QStringLiteral("secondary"),
		QStringLiteral("secondary")));
	assert(controller.channelListPiconSet() == QStringLiteral("secondary"));
	assert(controller.programmeOverlayPiconSet()
		== QStringLiteral("secondary"));
	for (auto row = 0; row < model->rowCount(); ++row)
	{
		if (model->index(row, 0).data(ChannelListModel::IdentityRole).toString()
			== piconIdentity)
		{
			visiblePicon = model->index(row, 0).data(
				ChannelListModel::PiconRole).toUrl();
			break;
		}
	}
	assert(visiblePicon.toLocalFile().startsWith(
		controller.secondaryPiconDirectory()));
	assert(controller.adjacentFavourite(piconIdentity, 0).value(
		QStringLiteral("picon")).toUrl().toLocalFile().startsWith(
			controller.secondaryPiconDirectory()));
	auto favouriteMenuChangeCount = 0;
	QObject::connect(
		&controller,
		&AppController::favouriteMenuEntriesChanged,
		&controller,
		[&favouriteMenuChangeCount]()
		{
			++favouriteMenuChangeCount;
		});
	assert(controller.setChannelFavourite(piconRow, true));
	assert(controller.channelListHasPendingChanges());
	assert(model->index(piconRow, 0).data(ChannelListModel::FavouriteRole).toBool());
	assert(favouriteMenuChangeCount == 0);
	assert(controller.favouriteMenuEntries().isEmpty());
	{
		AppController reloadedController;
		assert(reloadedController.favouriteMenuEntries().isEmpty());
	}
	controller.restoreChannelListChanges();
	assert(!controller.channelListHasPendingChanges());
	assert(!model->index(piconRow, 0).data(ChannelListModel::FavouriteRole).toBool());
	assert(controller.setChannelFavourite(piconRow, true));
	controller.discardChannelListChanges();
	assert(!controller.channelListHasPendingChanges());
	assert(!model->index(piconRow, 0).data(ChannelListModel::FavouriteRole).toBool());
	assert(controller.setChannelFavourite(piconRow, true));
	assert(controller.setChannelFavourite(piconRow, false));
	assert(!controller.channelListHasPendingChanges());
	assert(controller.setChannelFavourite(piconRow, true));
	assert(controller.applyChannelListChanges());
	assert(!controller.channelListHasPendingChanges());
	{
		AppController reloadedController;
		assert(reloadedController.favouriteMenuEntries().size() == 1);
	}
	assert(favouriteMenuChangeCount == 1);
	const auto favouriteMenuEntries = controller.favouriteMenuEntries();
	assert(favouriteMenuEntries.size() == 1);
	const auto favouriteMenuEntry = favouriteMenuEntries.front().toMap();
	assert(favouriteMenuEntry.value(QStringLiteral("name")).toString()
		== piconChannel.name);
	assert(favouriteMenuEntry.value(QStringLiteral("picon"))
		.toUrl().toLocalFile().startsWith(
			controller.secondaryPiconDirectory()));
	assert(!favouriteMenuEntry.contains(QStringLiteral("channelNumber")));
	assert(controller.setChannelAudioOverride(piconRow, {}));
	assert(favouriteMenuChangeCount == 1);
	assert(controller.setChannelFavourite(piconRow, false));
	assert(favouriteMenuChangeCount == 1);
	assert(controller.favouriteMenuEntries().size() == 1);
	controller.restoreChannelListChanges();
	assert(model->index(piconRow, 0).data(ChannelListModel::FavouriteRole).toBool());
	assert(controller.setChannelFavourite(piconRow, false));
	const auto favouritesBackupPath = controller.favouritesDatabasePath()
		+ QStringLiteral(".test-backup");
	assert(QFile::rename(controller.favouritesDatabasePath(), favouritesBackupPath));
	assert(QDir {}.mkdir(controller.favouritesDatabasePath()));
	assert(!controller.applyChannelListChanges());
	assert(controller.channelListHasPendingChanges());
	assert(controller.favouriteMenuEntries().size() == 1);
	assert(QDir {}.rmdir(controller.favouritesDatabasePath()));
	assert(QFile::rename(favouritesBackupPath, controller.favouritesDatabasePath()));
	assert(controller.applyChannelListChanges());
	assert(favouriteMenuChangeCount == 2);
	const auto primaryManualPiconPath = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("primary-manual.png"));
	const auto secondaryManualPiconPath = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("secondary-manual.png"));
	piconImage.fill(Qt::magenta);
	assert(piconImage.save(primaryManualPiconPath));
	piconImage.fill(Qt::yellow);
	assert(piconImage.save(secondaryManualPiconPath));
	assert(controller.setChannelPicon(
		QStringLiteral("primary"),
		piconRow,
		QUrl::fromLocalFile(primaryManualPiconPath)));
	assert(controller.setChannelPicon(
		QStringLiteral("secondary"),
		piconRow,
		QUrl::fromLocalFile(secondaryManualPiconPath)));
	assert(model->index(piconRow, 0).data(
		ChannelListModel::PrimaryPiconRole).toUrl().toLocalFile()
		== primaryManualPiconPath);
	assert(model->index(piconRow, 0).data(
		ChannelListModel::SecondaryPiconRole).toUrl().toLocalFile()
		== secondaryManualPiconPath);
	assert(model->index(piconRow, 0).data(
		ChannelListModel::PiconRole).toUrl().toLocalFile()
		== secondaryManualPiconPath);
	assert(controller.applyChannelListChanges());
	assert(controller.piconImportActive());
	piconApplyLoop.exec();
	assert(QImage(QDir(controller.primaryPiconDirectory()).filePath(
		piconFileName)).pixelColor(0, 0) == QColor(Qt::magenta));
	assert(QImage(QDir(controller.secondaryPiconDirectory()).filePath(
		piconFileName)).pixelColor(0, 0) == QColor(Qt::yellow));
	assert(QFile::exists(QDir(controller.primaryPiconDirectory()).filePath(
		QStringLiteral("1_0_1_9999_1_1_C00000_0_0_0.png"))));
	assert(!controller.clearPiconSet(QStringLiteral("invalid")));
	assert(controller.clearPiconSet(QStringLiteral("secondary")));
	assert(controller.channelListHasPendingChanges());
	assert(controller.secondaryPiconCount() == 0);
	assert(controller.secondaryAssignedPiconCount() == 0);
	assert(model->index(piconRow, 0).data(
		ChannelListModel::PiconRole).toUrl().isEmpty());
	assert(QFile::exists(QDir(controller.secondaryPiconDirectory()).filePath(
		piconFileName)));
	controller.restoreChannelListChanges();
	assert(!controller.channelListHasPendingChanges());
	assert(controller.secondaryPiconCount() == 1);
	assert(controller.secondaryAssignedPiconCount() == 1);
	assert(controller.clearPiconSet(QStringLiteral("primary")));
	assert(controller.applyChannelListChanges());
	waitForPiconOperation(controller);
	assert(!controller.channelListHasPendingChanges());
	assert(controller.primaryPiconCount() == 0);
	assert(controller.secondaryPiconCount() == 1);
	assert(QFile::exists(QDir(primaryPiconPackPath).filePath(piconFileName)));
	assert(QFile::exists(primaryManualPiconPath));
	{
		AppController reloaded;
		assert(reloaded.primaryPiconCount() == 0);
		assert(reloaded.secondaryAssignedPiconCount() == 1);
	}
	assert(controller.importPiconFolder(
		QStringLiteral("primary"), QUrl::fromLocalFile(primaryPiconPackPath)));
	assert(!controller.clearPiconSet(QStringLiteral("primary")));
	waitForPiconOperation(controller);
	assert(controller.clearPiconSet(QStringLiteral("primary")));
	assert(!controller.channelListHasPendingChanges());
	assert(controller.applyPiconDisplaySettings(
		QStringLiteral("none"),
		QStringLiteral("none")));
	assert(model->index(piconRow, 0).data(
		ChannelListModel::PiconRole).toUrl().isEmpty());
	assert(controller.adjacentFavourite(piconIdentity, 0).value(
		QStringLiteral("picon")).toUrl().isEmpty());
	controller.discardChannelListChanges();
	assert(!controller.favouritesPanePinned());
	controller.setFavouritesPanePinned(true);
	assert(controller.favouritesPanePinned());
	controller.setFavouritesPanePinned(false);
	assert(!controller.favouritesPanePinned());
	assert(!controller.viewerAlwaysOnTop());
	controller.setViewerAlwaysOnTop(true);
	assert(controller.viewerAlwaysOnTop());
	controller.setViewerAlwaysOnTop(false);
	assert(!controller.viewerAlwaysOnTop());
	assert(controller.favouritesSearchMode() == QStringLiteral("always"));
	assert(playbackConfigurationChangeCount == 0);
	assert(subtitleStyleChangeCount == 0);
	assert(controller.playbackBackend() == QStringLiteral("ffmpeg"));
	assert(controller.timeshiftEnabled());
	assert(controller.timeshiftStorageMode() == QStringLiteral("memory"));
	assert(controller.timeshiftStoragePath()
		== QDir {dataDirectory}.filePath(QStringLiteral("timeshift")));
	const auto systemMemorySizeMiB = controller.systemMemorySizeMiB();
	assert(systemMemorySizeMiB >= 512);
	const auto expectedMemoryReserveMiB = std::min(
		2048,
		systemMemorySizeMiB - 256);
	const auto expectedMaximumMemorySizeMiB = std::min(
		8192,
		systemMemorySizeMiB - expectedMemoryReserveMiB);
	assert(controller.timeshiftMemoryReserveMiB()
		== expectedMemoryReserveMiB);
	assert(controller.timeshiftMaximumMemorySizeMiB()
		== expectedMaximumMemorySizeMiB);
	assert(controller.timeshiftMaximumFileSizeMiB() == 8192);
	assert(controller.timeshiftDiskReserveMiB() == 2048);
	assert(!controller.applyTimeshiftSettings(
		true,
		QStringLiteral("invalid"),
		temporaryDirectory.path(),
		2048,
		8192,
		8192,
		2048));
	assert(!controller.applyTimeshiftSettings(
		true,
		QStringLiteral("memory"),
		temporaryDirectory.path(),
		256,
		systemMemorySizeMiB,
		8192,
		2048));
	const auto appliedMaximumMemorySizeMiB = std::min(
		3072,
		systemMemorySizeMiB - 256);
	assert(playbackConfigurationChangeCount == 0);
	assert(controller.applyTimeshiftSettings(
		true,
		QStringLiteral("file"),
		temporaryDirectory.path(),
		256,
		appliedMaximumMemorySizeMiB,
		4096,
		1536));
	assert(controller.timeshiftStorageMode() == QStringLiteral("file"));
	assert(playbackConfigurationChangeCount == 1);
	assert(subtitleStyleChangeCount == 0);
	assert(controller.timeshiftStoragePath() == temporaryDirectory.path());
	assert(controller.timeshiftMemoryReserveMiB() == 256);
	assert(controller.timeshiftMaximumMemorySizeMiB()
		== appliedMaximumMemorySizeMiB);
	assert(controller.timeshiftMaximumFileSizeMiB() == 4096);
	assert(controller.timeshiftDiskReserveMiB() == 1536);
	assert(controller.subtitleFontFamily().isEmpty());
	assert(controller.subtitleTextSize() == 24);
	assert(controller.subtitleScaleWithVideo());
	assert(controller.subtitleTextColor() == QStringLiteral("#ffffff"));
	assert(controller.subtitleTextOpacity() == 100);
	assert(controller.subtitleBackgroundColor() == QStringLiteral("#000000"));
	assert(controller.subtitleBackgroundOpacity() == 70);
	assert(controller.subtitleBackgroundPadding() == 6);
	assert(controller.subtitleLineSpacing() == 0);
	assert(!controller.subtitleSeparateLineBackgrounds());
	assert(controller.subtitleHeight() == 10);
	assert(controller.subtitleDvbSize() == 100);
	assert(!controller.subtitleOverrideDvbPosition());
	assert(!controller.subtitleOverrideDvbColors());
	assert(controller.subtitleDefaultMode() == QStringLiteral("off"));
	assert(!controller.rememberSubtitleChoices());
	assert(controller.savedSubtitleChoices().isEmpty());
	assert(!controller.applySubtitleSelectionSettings(
		QStringLiteral("invalid"),
		true,
		{}));
	assert(controller.applySubtitleSelectionSettings(
		QStringLiteral("preferTeletext"),
		true,
		{}));
	assert(controller.subtitleDefaultMode()
		== QStringLiteral("preferTeletext"));
	assert(controller.rememberSubtitleChoices());
	assert(!controller.applySubtitleSettings(
		{},
		11,
		true,
		QStringLiteral("#ffffff"),
		100,
		QStringLiteral("#000000"),
		70,
		6,
		0,
		false,
		10,
		100,
		false,
		false));
	assert(!controller.applySubtitleSettings(
		{},
		129,
		true,
		QStringLiteral("#ffffff"),
		100,
		QStringLiteral("#000000"),
		70,
		6,
		0,
		false,
		10,
		100,
		false,
		false));
	assert(!controller.applySubtitleSettings(
		{},
		24,
		true,
		QStringLiteral("invalid"),
		100,
		QStringLiteral("#000000"),
		70,
		6,
		0,
		false,
		10,
		100,
		false,
		false));
	assert(!controller.applySubtitleSettings(
		{},
		24,
		true,
		QStringLiteral("#ffffff"),
		100,
		QStringLiteral("#000000"),
		70,
		6,
		0,
		false,
		-1,
		100,
		false,
		false));
	assert(!controller.applySubtitleSettings(
		{},
		24,
		true,
		QStringLiteral("#ffffff"),
		100,
		QStringLiteral("#000000"),
		70,
		6,
		0,
		false,
		101,
		100,
		false,
		false));
	assert(!controller.applySubtitleSettings(
		{},
		24,
		true,
		QStringLiteral("#ffffff"),
		100,
		QStringLiteral("#000000"),
		70,
		6,
		0,
		false,
		10,
		49,
		false,
		false));
	assert(!controller.applySubtitleSettings(
		{},
		24,
		true,
		QStringLiteral("#ffffff"),
		100,
		QStringLiteral("#000000"),
		70,
		6,
		0,
		false,
		10,
		401,
		false,
		false));
	assert(controller.applySubtitleSettings(
		{},
		128,
		false,
		QStringLiteral("#f4c542"),
		75,
		QStringLiteral("#172d44"),
		80,
		12,
		-8,
		true,
		85,
		400,
		true,
		true));
	assert(controller.subtitleTextSize() == 128);
	assert(playbackConfigurationChangeCount == 1);
	assert(subtitleStyleChangeCount == 1);
	assert(!controller.subtitleScaleWithVideo());
	assert(controller.subtitleTextColor() == QStringLiteral("#f4c542"));
	assert(controller.subtitleTextOpacity() == 75);
	assert(controller.subtitleBackgroundColor() == QStringLiteral("#172d44"));
	assert(controller.subtitleBackgroundOpacity() == 80);
	assert(controller.subtitleBackgroundPadding() == 12);
	assert(controller.subtitleLineSpacing() == -8);
	assert(controller.subtitleSeparateLineBackgrounds());
	assert(controller.subtitleHeight() == 85);
	assert(controller.subtitleDvbSize() == 400);
	assert(controller.subtitleOverrideDvbPosition());
	assert(controller.subtitleOverrideDvbColors());
	{
		AppController subtitleSettingsController;
		assert(subtitleSettingsController.subtitleTextSize() == 128);
		assert(!subtitleSettingsController.subtitleScaleWithVideo());
		assert(subtitleSettingsController.subtitleTextColor()
			== QStringLiteral("#f4c542"));
		assert(subtitleSettingsController.subtitleTextOpacity() == 75);
		assert(subtitleSettingsController.subtitleBackgroundColor()
			== QStringLiteral("#172d44"));
		assert(subtitleSettingsController.subtitleBackgroundOpacity() == 80);
		assert(subtitleSettingsController.subtitleBackgroundPadding() == 12);
		assert(subtitleSettingsController.subtitleLineSpacing() == -8);
		assert(subtitleSettingsController.subtitleSeparateLineBackgrounds());
		assert(subtitleSettingsController.subtitleHeight() == 85);
		assert(subtitleSettingsController.subtitleDvbSize() == 400);
		assert(subtitleSettingsController.subtitleOverrideDvbPosition());
		assert(subtitleSettingsController.subtitleOverrideDvbColors());
	}
	assert(controller.programmeOverlayColor() == QStringLiteral("#36bde8"));
	assert(controller.programmeOverlayBackgroundColor()
		== QStringLiteral("#091421"));
	assert(controller.programmeOverlayTextOpacity() == 100);
	assert(controller.programmeOverlayOpacity() == 82);
	assert(controller.programmeOverlayWidth() == 88);
	assert(controller.programmeOverlaySize() == 100);
	assert(controller.programmeOverlayScaleWithVideo());
	assert(controller.programmeOverlayLooping());
	assert(controller.programmeOverlayNumberBase() == 1);
	assert(!controller.applyProgrammeOverlaySettings(
		QStringLiteral("invalid"), QStringLiteral("#091421"), 100, 82, 88, 100,
		true, true, 1));
	assert(!controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("#091421"), 100, -1, 88, 100,
		true, true, 1));
	assert(!controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("invalid"), 100, 82, 88, 100,
		true, true, 1));
	assert(!controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("#091421"), 100, 82, 88, 100,
		true, true, 2));
	assert(!controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("#091421"), 100, 82, 88, 201,
		true, true, 1));
	assert(!controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("#091421"), -1, 82, 88, 100,
		true, true, 1));
	assert(controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("#091421"), 100, 0, 88, 100,
		true, true, 1));
	assert(controller.programmeOverlayOpacity() == 0);
	assert(controller.applyProgrammeOverlaySettings(
		QStringLiteral("#c451d9"), QStringLiteral("#142b37"), 75, 68, 76, 200,
		false, true, 1));
	assert(controller.programmeOverlayColor() == QStringLiteral("#c451d9"));
	assert(controller.programmeOverlayBackgroundColor()
		== QStringLiteral("#142b37"));
	assert(controller.programmeOverlayTextOpacity() == 75);
	assert(controller.programmeOverlayOpacity() == 68);
	assert(controller.programmeOverlayWidth() == 76);
	assert(controller.programmeOverlaySize() == 200);
	assert(!controller.programmeOverlayScaleWithVideo());
	assert(controller.programmeOverlayLooping());
	assert(controller.programmeOverlayNumberBase() == 1);
	{
		AppController overlaySettingsController;
		assert(overlaySettingsController.programmeOverlayColor()
			== QStringLiteral("#c451d9"));
		assert(overlaySettingsController.programmeOverlayBackgroundColor()
			== QStringLiteral("#142b37"));
		assert(overlaySettingsController.programmeOverlayTextOpacity() == 75);
		assert(overlaySettingsController.programmeOverlayOpacity() == 68);
		assert(overlaySettingsController.programmeOverlayWidth() == 76);
		assert(overlaySettingsController.programmeOverlaySize() == 200);
		assert(!overlaySettingsController.programmeOverlayScaleWithVideo());
		assert(overlaySettingsController.programmeOverlayLooping());
		assert(overlaySettingsController.programmeOverlayNumberBase() == 1);
	}
	assert(controller.qtPlatformMode() == QStringLiteral("xwayland"));
	assert(!controller.dvbApiEnabled());
	assert(controller.dvbApiHost() == QStringLiteral("127.0.0.1"));
	assert(controller.dvbApiPort() == 17992);
	assert(!controller.oscamAutoStartEnabled());
	assert(controller.oscamExecutable() == QStringLiteral("oscam"));
	assert(controller.oscamConfigDirectory()
		== controller.settingsDirectory() + QStringLiteral("/oscam"));
	assert(!QDir(controller.oscamConfigDirectory()).exists());
	assert(controller.oscamWebInterfaceUrl()
		== QStringLiteral("http://127.0.0.1:17891/"));
	assert(controller.loggingCategories().size() == 15);
	assert(controller.loggingLevels().isEmpty());
	assert(controller.logFilePath()
		== QDir(QStandardPaths::writableLocation(QStandardPaths::StateLocation))
			.filePath(QStringLiteral("OpenTVViewer.log")));
	assert(!controller.terminalLoggingEnabled());
	assert(!controller.applyLoggingSettings({
		{QStringLiteral("missing"), QStringLiteral("debug")}
	}, false));
	assert(controller.applyLoggingSettings({
		{QStringLiteral("application"), QStringLiteral("info")},
		{QStringLiteral("oscam.process"), QStringLiteral("off")}
	}, true));
	assert(controller.loggingLevels() == QVariantMap({
		{QStringLiteral("application"), QStringLiteral("info")},
		{QStringLiteral("oscam.process"), QStringLiteral("off")}
	}));
	assert(controller.terminalLoggingEnabled());
	{
		AppController loggingController;
		assert(loggingController.loggingLevels() == QVariantMap({
			{QStringLiteral("application"), QStringLiteral("info")},
			{QStringLiteral("oscam.process"), QStringLiteral("off")}
		}));
		assert(loggingController.terminalLoggingEnabled());
	}
	assert(controller.applyLoggingSettings({}, false));
	assert(controller.loggingLevels().isEmpty());
	assert(!controller.terminalLoggingEnabled());
	assert(!controller.applyConditionalAccessSettings(
		true,
		QStringLiteral("127.0.0.1"),
		18001,
		false,
		false,
		false,
		QStringLiteral("oscam")));
	const auto missingOscamPath =
		temporaryDirectory.path() + QStringLiteral("/missing-oscam");
	assert(controller.applyConditionalAccessSettings(
		true,
		QStringLiteral("localhost"),
		18001,
		false,
		true,
		false,
		missingOscamPath));
	assert(controller.dvbApiEnabled());
	assert(controller.dvbApiHost() == QStringLiteral("localhost"));
	assert(controller.dvbApiPort() == 18001);
	assert(!controller.oscamAutoStartEnabled());
	assert(controller.oscamExecutable() == missingOscamPath);
	assert(!QDir(controller.oscamConfigDirectory()).exists());
	assert(!controller.applyConditionalAccessSettings(
		false,
		QStringLiteral("localhost"),
		18001,
		true,
		false,
		false,
		missingOscamPath));
	assert(controller.applyConditionalAccessSettings(
		false,
		QStringLiteral("localhost"),
		18001,
		true,
		false,
		true,
		missingOscamPath));
	assert(!controller.dvbApiEnabled());
	assert(controller.oscamAutoStartEnabled());
	const auto fakeOscamPath =
		temporaryDirectory.path() + QStringLiteral("/fake-oscam");
	QFile fakeOscam(fakeOscamPath);
	assert(fakeOscam.open(QIODevice::WriteOnly));
	assert(fakeOscam.write("#!/bin/sh\nexit 0\n") > 0);
	fakeOscam.close();
	assert(fakeOscam.setPermissions(
		QFileDevice::ReadOwner
		| QFileDevice::WriteOwner
		| QFileDevice::ExeOwner));
	assert(controller.applyConditionalAccessSettings(
		true,
		QStringLiteral("127.0.0.1"),
		18001,
		true,
		true,
		false,
		fakeOscamPath));
	assert(controller.dvbApiEnabled());
	assert(controller.oscamAutoStartEnabled());
	assert(controller.oscamExecutable() == fakeOscamPath);
	assert(!QDir(controller.oscamConfigDirectory()).exists());
	assert(controller.initializeOscamConfiguration(false));
	assert(QDir(controller.oscamConfigDirectory() + QStringLiteral("/runtime"))
		.exists());
	QFile oscamConfiguration(
		controller.oscamConfigDirectory() + QStringLiteral("/oscam.conf"));
	assert(oscamConfiguration.open(QIODevice::ReadOnly));
	const auto oscamConfigurationContents = oscamConfiguration.readAll();
	assert(oscamConfigurationContents.contains("httpport                      = 17891"));
	assert(oscamConfigurationContents.contains("listen_port                   = 18001"));
	assert(oscamConfigurationContents.contains("extended_cw_api               = 1"));
	oscamConfiguration.close();
	QFile oscamServer(
		controller.oscamConfigDirectory() + QStringLiteral("/oscam.server"));
	assert(oscamServer.open(QIODevice::WriteOnly | QIODevice::Truncate));
	const QByteArray customServerConfiguration {
		"# retained user configuration\n"
	};
	assert(oscamServer.write(customServerConfiguration)
		== customServerConfiguration.size());
	oscamServer.close();
	assert(!controller.initializeOscamConfiguration(false));
	assert(oscamServer.open(QIODevice::ReadOnly));
	assert(oscamServer.readAll() == customServerConfiguration);
	oscamServer.close();
	assert(controller.initializeOscamConfiguration(true));
	assert(oscamServer.open(QIODevice::ReadOnly));
	const auto exampleReaderConfiguration = oscamServer.readAll();
	assert(exampleReaderConfiguration.contains("enable                        = 0"));
	assert(exampleReaderConfiguration.contains(
		"device                        = 192.0.2.1,23501"));
	assert(!exampleReaderConfiguration.contains("retained user configuration"));
	oscamServer.close();
	assert(controller.applyConditionalAccessSettings(
		false,
		QStringLiteral("127.0.0.1"),
		18001,
		false,
		false,
		false,
		fakeOscamPath));
	assert(controller.applyViewerSettings(
		QStringLiteral("scrollbar"),
		QStringLiteral("gstreamer"),
		QStringLiteral("automatic"),
		QStringLiteral("automatic"),
		true,
		QStringLiteral("xwayland"),
		false,
		{}));
	assert(controller.favouritesSearchMode() == QStringLiteral("scrollbar"));
	assert(playbackConfigurationChangeCount == 2);
	assert(controller.playbackBackend() == QStringLiteral("gstreamer"));
	assert(controller.hardwareDecodingMode() == QStringLiteral("automatic"));
	assert(controller.hardwareDecoderDevice() == QStringLiteral("automatic"));
	assert(controller.rememberLastChannel());
	assert(controller.qtPlatformMode() == QStringLiteral("xwayland"));
	assert(!controller.automaticallyUpdateChannelMetadata());
	assert(controller.videotextDisplayMode() == QStringLiteral("osd"));
	assert(!controller.applyVideotextSettings(QStringLiteral("invalid")));
	assert(controller.applyVideotextSettings(QStringLiteral("window")));
	assert(controller.videotextDisplayMode() == QStringLiteral("window"));
	assert(playbackConfigurationChangeCount == 2);
	assert(controller.videotextOpacity() == 100);
	controller.setVideotextOpacity(50);
	assert(controller.videotextOpacity() == 50);
	controller.setVideotextOpacity(40);
	assert(controller.videotextOpacity() == 50);
	assert(!controller.applyViewerSettings(
		QStringLiteral("invalid"),
		QStringLiteral("ffmpeg"),
		QStringLiteral("automatic"),
		QStringLiteral("automatic"),
		true,
		QStringLiteral("xwayland"),
		false,
		{}));
	assert(!controller.applyViewerSettings(
		QStringLiteral("scrollbar"),
		QStringLiteral("invalid"),
		QStringLiteral("automatic"),
		QStringLiteral("automatic"),
		true,
		QStringLiteral("xwayland"),
		false,
		{}));
	assert(!controller.applyViewerSettings(
		QStringLiteral("scrollbar"),
		QStringLiteral("ffmpeg"),
		QStringLiteral("invalid"),
		QStringLiteral("automatic"),
		true,
		QStringLiteral("xwayland"),
		false,
		{}));
	assert(!controller.applyViewerSettings(
		QStringLiteral("scrollbar"),
		QStringLiteral("ffmpeg"),
		QStringLiteral("automatic"),
		QStringLiteral("automatic"),
		true,
		QStringLiteral("invalid"),
		false,
		{}));
	assert(!controller.applyViewerSettings(
		QStringLiteral("scrollbar"),
		QStringLiteral("ffmpeg"),
		QStringLiteral("automatic"),
		QStringLiteral("pci:missing"),
		true,
		QStringLiteral("xwayland"),
		false,
		{}));
	assert(controller.applyViewerSettings(
		QStringLiteral("always"),
		QStringLiteral("gstreamer"),
		QStringLiteral("software"),
		QStringLiteral("automatic"),
		false,
		QStringLiteral("automatic"),
		true,
		{}));
	assert(controller.hardwareDecodingMode() == QStringLiteral("software"));
	assert(!controller.rememberLastChannel());
	assert(controller.qtPlatformMode() == QStringLiteral("automatic"));
	assert(controller.automaticallyUpdateChannelMetadata());
	assert(model->count() == 2);
	const auto index = model->index(0, 0);
	assert(index.data(ChannelListModel::NameRole).toString() == QStringLiteral("Demo HD"));
	assert(index.data(ChannelListModel::ProviderRole).toString() == QStringLiteral("Demo Provider"));
	assert(index.data(ChannelListModel::ServiceIdRole).toInt() == 0x006c);
	assert(index.data(ChannelListModel::FrequencyKhzRole).toUInt() == 11494000U);
	assert(index.data(ChannelListModel::EncryptedRole).toBool());
	const auto selectedChannelIdentity =
		index.data(ChannelListModel::IdentityRole).toString();
	assert(controller.activeChannelIdentity().isEmpty());
	assert(controller.selectChannel(selectedChannelIdentity));
	assert(controller.activeChannelIdentity() == selectedChannelIdentity);
	assert(controller.activeChannelName() == QStringLiteral("Demo HD"));
	assert(!controller.selectChannel(QStringLiteral("missing")));
	assert(controller.activeChannelIdentity() == selectedChannelIdentity);
	assert(controller.activeChannelName() == QStringLiteral("Demo HD"));
	assert(controller.applyViewerSettings(
		QStringLiteral("always"),
		QStringLiteral("gstreamer"),
		QStringLiteral("software"),
		QStringLiteral("automatic"),
		true,
		QStringLiteral("automatic"),
		true,
		{}));
	const auto radioChannelIdentity = model->index(1, 0)
		.data(ChannelListModel::IdentityRole).toString();
	const SubtitlePreference subtitlePreference {
		.format = QStringLiteral("dvb"),
		.language = QStringLiteral("nld"),
		.hardOfHearing = true,
		.pid = 0x006d,
		.subtitleType = 0x20,
		.compositionPageId = 1,
		.ancillaryPageId = 1
	};
	assert(controller.rememberChannelSubtitlePreference(
		selectedChannelIdentity,
		subtitlePreference));
	assert(controller.channelSubtitlePreference(selectedChannelIdentity)
		== subtitlePreference);
	assert(controller.savedSubtitleChoices().size() == 1);
	assert(controller.savedSubtitleChoices().front().toMap().value(
		QStringLiteral("channelName")).toString() == QStringLiteral("Demo HD"));
	assert(controller.savedSubtitleChoices().front().toMap().value(
		QStringLiteral("selection")).toString().contains(
			QStringLiteral("DVB subtitles")));
	{
		AppController reloadedController;
		assert(reloadedController.channelSubtitlePreference(
			selectedChannelIdentity) == subtitlePreference);
	}
	assert(controller.applySubtitleSelectionSettings(
		QStringLiteral("preferDvb"),
		false,
		{}));
	assert(!controller.channelSubtitlePreference(
		selectedChannelIdentity).has_value());
	assert(controller.savedSubtitleChoices().size() == 1);
	assert(controller.applySubtitleSelectionSettings(
		QStringLiteral("preferDvb"),
		true,
		{selectedChannelIdentity}));
	assert(controller.savedSubtitleChoices().isEmpty());
	assert(!controller.channelSubtitlePreference(
		selectedChannelIdentity).has_value());
	assert(controller.rememberChannelSubtitlePreference(
		selectedChannelIdentity,
		SubtitlePreference {.format = QStringLiteral("off")}));
	assert(controller.savedSubtitleChoices().front().toMap().value(
		QStringLiteral("selection")).toString() == QStringLiteral("Off"));
	assert(controller.rememberChannelSubtitlePreference(
		selectedChannelIdentity,
		std::nullopt));
	assert(controller.savedSubtitleChoices().isEmpty());
	// Shutdown drains the asynchronous channel save before the next startup.
	{
		AppController previousSession;
		assert(previousSession.selectChannel(radioChannelIdentity));
	}
	{
		AppController reloadedController;
		assert(reloadedController.activeChannelIdentity()
			== radioChannelIdentity);
		assert(reloadedController.activeChannelName()
			== QStringLiteral("Demo Radio"));
		assert(reloadedController.selectChannel(selectedChannelIdentity));
	}
	const QVector<ChannelStream> audioStreams {
		{
			.pid = 0x0071,
			.streamType = 0x04,
			.kind = QStringLiteral("audio"),
			.description = QStringLiteral("MPEG audio"),
			.language = QStringLiteral("deu")
		},
		{
			.pid = 0x0072,
			.streamType = 0x06,
			.kind = QStringLiteral("audio"),
			.description = QStringLiteral("AC-3 audio"),
			.language = QStringLiteral("eng")
		}
	};
	controller.updateChannelStreams(selectedChannelIdentity, audioStreams);
	assert(controller.audioPreferenceOrder().contains(QStringLiteral("codec:ac3")));
	auto ac3Preference =
		controller.audioPreferenceEntry(QStringLiteral("codec:ac3"));
	assert(ac3Preference.value(QStringLiteral("channelCount")).toInt() == 1);
	assert(ac3Preference.value(QStringLiteral("favouriteChannelCount")).toInt() == 0);
	assert(ac3Preference.value(QStringLiteral("catalogueChannelCount")).toInt() == 2);
	assert(ac3Preference.value(
		QStringLiteral("catalogueFavouriteChannelCount")).toInt() == 0);
	assert(controller.applyViewerSettings(
		QStringLiteral("always"),
		QStringLiteral("gstreamer"),
		QStringLiteral("software"),
		QStringLiteral("automatic"),
		false,
		QStringLiteral("automatic"),
		true,
		{
			QStringLiteral("codec:ac3"),
			QStringLiteral("fallback:any"),
			QStringLiteral("language:deu"),
			QStringLiteral("language:eng"),
			QStringLiteral("codec:mpeg")
		}));
	assert(model->index(0, 0).data(ChannelListModel::AudioSelectionRole).toString()
		== QStringLiteral("Auto (eng · AC-3)"));
	controller.beginChannelListEdit();
	const auto germanMpegOverride = audioTrackKey(audioStreams[0]);
	assert(controller.setChannelAudioOverride(0, germanMpegOverride));
	assert(controller.channelListHasPendingChanges());
	assert(model->index(0, 0).data(ChannelListModel::AudioSelectionRole).toString()
		== QStringLiteral("deu · MPEG audio"));
	controller.restoreChannelListChanges();
	assert(controller.channelAudioOverride(selectedChannelIdentity).isEmpty());
	assert(controller.setChannelAudioOverride(0, germanMpegOverride));
	assert(controller.applyChannelListChanges());
	assert(controller.channelAudioOverride(selectedChannelIdentity)
		== germanMpegOverride);
	{
		AppController reloadedController;
		assert(reloadedController.channelAudioOverride(selectedChannelIdentity)
			== germanMpegOverride);
	}
	assert(controller.setChannelFavourite(0, true));
	assert(controller.setChannelFavourite(1, true));
	assert(controller.applyChannelListChanges());
	controller.bouquetEditor()->begin();
	assert(controller.setChannelFavourite(1, false));
	assert(controller.favouritesListModel()->rowCount() == 2);
	assert(controller.bouquetEditor()->move(1, 0));
	assert(controller.bouquetEditor()->apply());
	assert(controller.channelListHasPendingChanges());
	assert(controller.applyChannelListChanges());
	assert(controller.favouritesListModel()->rowCount() == 1);
	assert(controller.favouritesListModel()->index(0, 0)
		.data(ChannelListModel::IdentityRole).toString() == selectedChannelIdentity);
	assert(!controller.favouritesEditorHasPendingChanges());
	assert(controller.setChannelFavourite(1, true));
	assert(controller.applyChannelListChanges());
	controller.bouquetEditor()->discard();
	{
		QFile favouritesFile(controller.favouritesDatabasePath());
		assert(favouritesFile.open(QIODevice::ReadOnly));
		const auto favouritesDatabase = QJsonDocument::fromJson(
			favouritesFile.readAll()).object();
		assert(favouritesDatabase.value(QStringLiteral("formatVersion")).toInt()
			== 4);
		assert(favouritesDatabase.value(QStringLiteral("bouquets")).toArray().isEmpty());
		assert(favouritesDatabase.value(QStringLiteral("favourites")).toArray().size() == 2);
		const auto savedFavourites = favouritesDatabase.value(
			QStringLiteral("channels")).toArray();
		assert(savedFavourites.size() == 2);
		assert(savedFavourites[0].toObject().value(
			QStringLiteral("channelId")).toString() == selectedChannelIdentity);
		assert(savedFavourites[0].toObject().value(
			QStringLiteral("name")).toString() == QStringLiteral("Demo HD"));
	}
	ac3Preference = controller.audioPreferenceEntry(QStringLiteral("codec:ac3"));
	assert(ac3Preference.value(QStringLiteral("channelCount")).toInt() == 1);
	assert(ac3Preference.value(QStringLiteral("favouriteChannelCount")).toInt() == 1);
	assert(ac3Preference.value(
		QStringLiteral("catalogueFavouriteChannelCount")).toInt() == 2);
	auto *favouritesModel = qobject_cast<ChannelListModel *>(
		controller.bouquetEditor()->model());
	assert(favouritesModel != nullptr);
	assert(favouritesModel->count() == 2);
	assert(favouritesModel->index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Demo HD"));
	assert(favouritesModel->index(1, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Demo Radio"));
	assert(controller.activeChannelNumber() == 1);
	assert(controller.selectAdjacentFavourite(1));
	assert(controller.activeChannelIdentity() == radioChannelIdentity);
	assert(controller.activeChannelNumber() == 2);
	assert(controller.selectAdjacentFavourite(1));
	assert(controller.activeChannelIdentity() == selectedChannelIdentity);
	assert(controller.activeChannelNumber() == 1);
	assert(controller.selectAdjacentFavourite(-1));
	assert(controller.activeChannelIdentity() == radioChannelIdentity);
	assert(controller.selectFavouriteChannelNumber(1));
	assert(controller.activeChannelIdentity() == selectedChannelIdentity);
	assert(controller.favouriteChannelName(1) == QStringLiteral("Demo HD"));
	assert(controller.selectFavouriteChannelNumber(2));
	assert(controller.activeChannelIdentity() == radioChannelIdentity);
	assert(!controller.selectFavouriteChannelNumber(3));
	assert(controller.selectChannel(selectedChannelIdentity));

	const auto epgNow = QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
	controller.cacheEpgEvents(
		selectedChannelIdentity,
		{
			{
				.tableId = 0x4e,
				.serviceId = 0x006c,
				.transportStreamId = 3225,
				.originalNetworkId = 3,
				.eventId = 0x1200,
				.startTimeUtcSeconds = epgNow - 10 * 60,
				.durationSeconds = 30 * 60,
				.title = "Current programme",
				.subtitle = "Current summary",
				.description = "Current description"
			},
			{
				.tableId = 0x50,
				.serviceId = 0x006c,
				.transportStreamId = 3225,
				.originalNetworkId = 3,
				.eventId = 0x1201,
				.startTimeUtcSeconds = epgNow + 20 * 60,
				.durationSeconds = 45 * 60,
				.title = "Next programme",
				.subtitle = "Next summary",
				.description = "Next description"
			},
			{
				.tableId = 0x50,
				.serviceId = 0x006c,
				.transportStreamId = 3225,
				.originalNetworkId = 3,
				.eventId = 0x1202,
				.startTimeUtcSeconds = epgNow + 65 * 60,
				.durationSeconds = 30 * 60,
				.title = "Later programme",
				.subtitle = "Later summary",
				.description = "Later description"
			}
		});
	assert(controller.currentProgramme().value(QStringLiteral("title")).toString()
		== QStringLiteral("Current programme"));
	assert(controller.currentProgramme().value(
		QStringLiteral("description")).toString()
		== QStringLiteral("Current description"));
	assert(controller.nextProgramme().value(QStringLiteral("title")).toString()
		== QStringLiteral("Next programme"));
	const auto upcomingProgrammes = controller.upcomingProgrammes(
		selectedChannelIdentity,
		6);
	assert(upcomingProgrammes.size() == 2);
	assert(upcomingProgrammes[0].toMap().value(QStringLiteral("title")).toString()
		== QStringLiteral("Next programme"));
	assert(upcomingProgrammes[1].toMap().value(QStringLiteral("title")).toString()
		== QStringLiteral("Later programme"));
	const auto selectedFavourite = controller.adjacentFavourite(
		selectedChannelIdentity,
		0);
	assert(selectedFavourite.value(QStringLiteral("channelNumber")).toInt() == 1);
	assert(selectedFavourite.value(QStringLiteral("currentProgramme")).toMap()
		.value(QStringLiteral("title")).toString()
		== QStringLiteral("Current programme"));
	const auto followingFavourite = controller.adjacentFavourite(
		selectedChannelIdentity,
		1);
	assert(followingFavourite.value(QStringLiteral("channelIdentity")).toString()
		== radioChannelIdentity);
	assert(followingFavourite.value(QStringLiteral("channelNumber")).toInt() == 2);
	assert(controller.adjacentFavourite(radioChannelIdentity, 1)
		.value(QStringLiteral("channelIdentity")).toString()
		== selectedChannelIdentity);
	assert(controller.adjacentFavourite(selectedChannelIdentity, -1)
		.value(QStringLiteral("channelIdentity")).toString()
		== radioChannelIdentity);
	assert(controller.adjacentFavourite(radioChannelIdentity, -1)
		.value(QStringLiteral("channelIdentity")).toString()
		== selectedChannelIdentity);
	{
		QFile favouritesFile(controller.favouritesDatabasePath());
		assert(favouritesFile.open(QIODevice::ReadOnly));
		const auto originalFavourites = favouritesFile.readAll();
		favouritesFile.close();
		assert(favouritesFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
		const QJsonObject staleFavourites {
			{QStringLiteral("formatVersion"), 1},
			{QStringLiteral("channelIds"), QJsonArray {
				selectedChannelIdentity,
				QStringLiteral("999:999:999:999"),
				radioChannelIdentity
			}}
		};
		const auto staleContents = QJsonDocument {staleFavourites}.toJson();
		assert(favouritesFile.write(staleContents) == staleContents.size());
		favouritesFile.close();
		{
			AppController staleFavouritesController;
			assert(staleFavouritesController.favouritesListModel()->rowCount() == 2);
			assert(staleFavouritesController.adjacentFavourite(
				selectedChannelIdentity,
				1).value(QStringLiteral("channelIdentity")).toString()
				== radioChannelIdentity);
		}
		assert(favouritesFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
		assert(favouritesFile.write(originalFavourites)
			== originalFavourites.size());
		favouritesFile.close();
	}
	assert(controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("#241b2e"), 75, 68, 76, 200,
		false, false, 0));
	assert(controller.adjacentFavourite(selectedChannelIdentity, 0)
		.value(QStringLiteral("channelNumber")).toInt() == 0);
	assert(controller.adjacentFavourite(selectedChannelIdentity, -1).isEmpty());
	assert(controller.adjacentFavourite(radioChannelIdentity, 1).isEmpty());
	assert(controller.applyProgrammeOverlaySettings(
		QStringLiteral("#e4ad3a"), QStringLiteral("#241b2e"), 75, 68, 76, 200,
		false, true, 1));
	assert(controller.activeChannelIdentity() == selectedChannelIdentity);
	{
		// Favourites are one list; bouquets are independent lists. A channel
		// keeps its favourite number in every bouquet.
		auto *bouquets = controller.bouquetEditor();
		assert(controller.bouquets().isEmpty());
		assert(controller.availableFavouriteChannelIds()
			== QStringList({selectedChannelIdentity, radioChannelIdentity}));
		bouquets->begin();
		assert(bouquets->bouquets().size() == 1);
		assert(bouquets->bouquets()[0].toMap().value(QStringLiteral("favourites")).toBool());
		assert(!bouquets->renameBouquet(0, QStringLiteral("Mine")));
		assert(!bouquets->removeBouquet(0));
		assert(bouquets->addBouquet(QStringLiteral("Radio")) == 1);
		assert(bouquets->currentBouquet() == 1);
		assert(bouquets->setChannelInBouquet(1, radioChannelIdentity, true));
		assert(!bouquets->setChannelInBouquet(1, radioChannelIdentity, true));
		assert(bouquets->hasPendingChanges());
		assert(bouquets->model()->rowCount() == 1);
		assert(bouquets->favouriteNumber(radioChannelIdentity) == 1);
		assert(controller.bouquets().isEmpty());
		assert(bouquets->apply());
		assert(!bouquets->hasPendingChanges());
		assert(controller.bouquets().size() == 1);
		assert(controller.bouquetMenuEntries().size() == 1);

		// The channel picker offers Favourites in their order, or every
		// channel, and keeps its list while channels are picked.
		auto *picker = bouquets->channelPickerModel();
		assert(!bouquets->pickerShowsAllChannels());
		bouquets->preparePicker();
		assert(picker->rowCount() == 2);
		assert(picker->index(0, 0).data(ChannelListModel::IdentityRole).toString() == selectedChannelIdentity);
		assert(picker->index(1, 0).data(ChannelListModel::FavouriteNumberRole).toInt() == 1);
		bouquets->setPickerShowsAllChannels(true);
		assert(picker->rowCount() == static_cast<int>(controller.channelListModel()->rowCount()));
		bouquets->setPickerShowsAllChannels(false);
		assert(bouquets->setChannelInBouquet(0, radioChannelIdentity, false));
		assert(picker->rowCount() == 2);
		assert(picker->index(1, 0).data(ChannelListModel::FavouriteNumberRole).toInt() == -1);
		// Removing a favourite leaves its bouquets alone.
		assert(bouquets->bouquetContains(1, radioChannelIdentity));
		bouquets->restore();

		const auto radioBouquet = controller.bouquets()[0].toMap();
		assert(radioBouquet.value(QStringLiteral("displayName")).toString() == QStringLiteral("Radio"));
		auto *radioModel = qobject_cast<ChannelListModel *>(
			radioBouquet.value(QStringLiteral("model")).value<QObject *>());
		assert(radioModel != nullptr && radioModel->count() == 1);
		assert(radioModel->index(0, 0).data(ChannelListModel::FavouriteNumberRole).toInt() == 1);
		const auto radioBouquetId = radioBouquet.value(QStringLiteral("id")).toString();
		assert(radioBouquetId != QStringLiteral("favourites"));
		assert(controller.availableBouquetChannelIds(radioBouquetId)
			== QStringList({radioChannelIdentity}));
		const auto stepped = controller.adjacentFavourite(radioChannelIdentity, 1, radioBouquetId);
		assert(stepped.value(QStringLiteral("channelIdentity")).toString() == radioChannelIdentity);
		assert(stepped.value(QStringLiteral("channelNumber")).toInt() == 2);
		{
			AppController reloadedController;
			assert(reloadedController.bouquets().size() == 1);
			assert(reloadedController.availableFavouriteChannelIds()
				== QStringList({selectedChannelIdentity, radioChannelIdentity}));
			assert(reloadedController.availableBouquetChannelIds(radioBouquetId)
				== QStringList({radioChannelIdentity}));
		}

		// The Channel Editor's star changes only Favourites.
		auto *channels = qobject_cast<ChannelListModel *>(controller.channelListModel());
		auto radioRow = -1;
		for (int row = 0; row < channels->count(); ++row)
		{
			if (channels->identityForVisibleRow(row) == radioChannelIdentity)
			{
				radioRow = row;
			}
		}
		assert(radioRow >= 0);
		assert(controller.setChannelFavourite(radioRow, false));
		assert(controller.applyChannelListChanges());
		assert(controller.availableFavouriteChannelIds() == QStringList({selectedChannelIdentity}));
		assert(controller.availableBouquetChannelIds(radioBouquetId) == QStringList({radioChannelIdentity}));
		assert(radioModel->index(0, 0).data(ChannelListModel::FavouriteNumberRole).toInt() == -1);
		assert(controller.setChannelFavourite(radioRow, true));
		assert(controller.applyChannelListChanges());
		assert(controller.availableFavouriteChannelIds()
			== QStringList({selectedChannelIdentity, radioChannelIdentity}));

		// Renaming, reordering and removing bouquets.
		bouquets->begin();
		assert(bouquets->addBouquet(QStringLiteral("Music")) == 2);
		assert(bouquets->renameBouquet(2, QStringLiteral("Concerts")));
		assert(!bouquets->renameBouquet(2, QStringLiteral("  ")));
		assert(!bouquets->moveBouquet(2, 0));
		assert(bouquets->moveBouquet(2, 1));
		assert(bouquets->currentBouquet() == 1);
		assert(bouquets->bouquets()[1].toMap().value(QStringLiteral("displayName")).toString()
			== QStringLiteral("Concerts"));
		bouquets->restore();
		assert(!bouquets->hasPendingChanges());
		assert(bouquets->bouquets().size() == 2);

		// Icons are scaled and copied into the data folder on Apply.
		const auto iconSource = QDir::temp().filePath(QStringLiteral("opentv-bouquet-icon-test.png"));
		QImage sourceIcon {200, 300, QImage::Format_ARGB32};
		sourceIcon.fill(Qt::red);
		assert(sourceIcon.save(iconSource));
		assert(!bouquets->setBouquetIcon(0, QUrl::fromLocalFile(iconSource)));
		assert(bouquets->setBouquetIcon(1, QUrl::fromLocalFile(iconSource)));
		assert(bouquets->apply());
		QFile::remove(iconSource);
		const auto storedIcon = controller.bouquets()[0].toMap().value(QStringLiteral("icon")).toUrl();
		assert(storedIcon.isLocalFile() && QFileInfo::exists(storedIcon.toLocalFile()));
		assert(QImage {storedIcon.toLocalFile()}.height() == 96);

		// A symbol replaces the image, whose file goes on Apply; it is kept
		// as text and shown instead of the position.
		assert(!bouquets->setBouquetSymbol(0, QStringLiteral("★")));
		assert(!bouquets->setBouquetSymbol(1, QStringLiteral("  ")));
		assert(!bouquets->setBouquetSymbol(1, QStringLiteral("ABCD")));
		assert(bouquets->setBouquetSymbol(1, QStringLiteral(" HD ")));
		assert(bouquets->setBouquetSymbol(1, QStringLiteral("♫")));
		assert(!bouquets->setBouquetSymbol(1, QStringLiteral("♫")));
		assert(bouquets->apply());
		assert(!QFileInfo::exists(storedIcon.toLocalFile()));
		const auto symbolBouquet = controller.bouquets()[0].toMap();
		assert(symbolBouquet.value(QStringLiteral("icon")).toUrl().isEmpty());
		assert(symbolBouquet.value(QStringLiteral("symbol")).toString() == QStringLiteral("♫"));
		assert(controller.bouquetMenuEntries()[0].toMap().value(QStringLiteral("symbol")).toString()
			== QStringLiteral("♫"));
		{
			AppController reloadedController;
			assert(reloadedController.bouquets()[0].toMap().value(QStringLiteral("symbol")).toString()
				== QStringLiteral("♫"));
		}
		assert(bouquets->clearBouquetIcon(1));
		assert(bouquets->bouquets()[1].toMap().value(QStringLiteral("symbol")).toString().isEmpty());
		bouquets->restore();

		assert(bouquets->removeBouquet(1));
		assert(bouquets->apply());
		assert(controller.bouquets().isEmpty());
		assert(controller.availableFavouriteChannelIds()
			== QStringList({selectedChannelIdentity, radioChannelIdentity}));
		bouquets->discard();

		// Plain favourites of format 2 and the first bouquet of format 3
		// become the favourites list.
		QFile favouritesFile(controller.favouritesDatabasePath());
		assert(favouritesFile.open(QIODevice::ReadOnly));
		const auto currentFavourites = favouritesFile.readAll();
		favouritesFile.close();
		assert(favouritesFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
		const QJsonObject plainFavourites {
			{QStringLiteral("formatVersion"), 2},
			{QStringLiteral("channels"), QJsonArray {
				QJsonObject {{QStringLiteral("channelId"), radioChannelIdentity}},
				QJsonObject {{QStringLiteral("channelId"), selectedChannelIdentity}}
			}}
		};
		const auto plainContents = QJsonDocument {plainFavourites}.toJson();
		assert(favouritesFile.write(plainContents) == plainContents.size());
		favouritesFile.close();
		{
			AppController migratedController;
			assert(migratedController.bouquets().isEmpty());
			assert(migratedController.availableFavouriteChannelIds()
				== QStringList({radioChannelIdentity, selectedChannelIdentity}));
			assert(favouritesFile.open(QIODevice::ReadOnly));
			assert(QJsonDocument::fromJson(favouritesFile.readAll()).object()
				.value(QStringLiteral("formatVersion")).toInt() == 4);
			favouritesFile.close();
		}
		assert(favouritesFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
		const QJsonObject combinedBouquets {
			{QStringLiteral("formatVersion"), 3},
			{QStringLiteral("bouquets"), QJsonArray {
				QJsonObject {{QStringLiteral("id"), QStringLiteral("favourites")}, {QStringLiteral("name"), QString {}},
					{QStringLiteral("channels"), QJsonArray {selectedChannelIdentity, radioChannelIdentity}}},
				QJsonObject {{QStringLiteral("id"), QStringLiteral("b1")}, {QStringLiteral("name"), QStringLiteral("Radio")},
					{QStringLiteral("channels"), QJsonArray {radioChannelIdentity}}}
			}},
			{QStringLiteral("channels"), QJsonArray {}}
		};
		const auto combinedContents = QJsonDocument {combinedBouquets}.toJson();
		assert(favouritesFile.write(combinedContents) == combinedContents.size());
		favouritesFile.close();
		{
			AppController migratedController;
			assert(migratedController.availableFavouriteChannelIds()
				== QStringList({selectedChannelIdentity, radioChannelIdentity}));
			assert(migratedController.bouquets().size() == 1);
			assert(migratedController.availableBouquetChannelIds(QStringLiteral("b1"))
				== QStringList({radioChannelIdentity}));
		}
		assert(favouritesFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
		assert(favouritesFile.write(currentFavourites) == currentFavourites.size());
		favouritesFile.close();
	}
	opentv::ProgramInformation liveMetadata {
		.programNumber = 0x006c,
		.pmtPid = 0x006c,
		.pcrPid = 0x006d,
		.transportStreamId = 1,
		.originalNetworkId = 1,
		.serviceType = 25,
		.serviceName = "Demo HD Renamed",
		.providerName = "Updated Provider",
		.streams = {
			{
				.pid = 0x006d,
				.streamType = 0x24,
				.kind = opentv::ElementaryStreamKind::Video,
				.description = "HEVC video"
			},
			{
				.pid = 0x0071,
				.streamType = 0x04,
				.kind = opentv::ElementaryStreamKind::Audio,
				.description = "MPEG audio",
				.language = "deu"
			}
		},
		.ecmPids = {
			{
				.pid = 0x0100,
				.systemId = 0x0b00
			}
		}
	};
	controller.updateChannelMetadata(selectedChannelIdentity, liveMetadata);
	assert(controller.activeChannelName() == QStringLiteral("Demo HD Renamed"));
	assert(favouritesModel->index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Demo HD Renamed"));
	liveMetadata.serviceName = "Demo HD";
	liveMetadata.providerName = "Demo Provider";
	controller.updateChannelMetadata(selectedChannelIdentity, liveMetadata);
	assert(controller.activeChannelName() == QStringLiteral("Demo HD"));
	controller.bouquetEditor()->begin();
	assert(!controller.favouritesEditorHasPendingChanges());
	assert(controller.bouquetEditor()->move(1, 0));
	assert(controller.favouritesEditorHasPendingChanges());
	assert(favouritesModel->index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Demo Radio"));
	assert(controller.favouritesListModel()->index(0, 0)
		.data(ChannelListModel::NameRole).toString() == QStringLiteral("Demo HD"));
	controller.bouquetEditor()->restore();
	assert(!controller.favouritesEditorHasPendingChanges());
	assert(favouritesModel->index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Demo HD"));
	assert(controller.bouquetEditor()->move(1, 0));
	assert(controller.bouquetEditor()->remove(0));
	assert(controller.favouritesEditorHasPendingChanges());
	assert(favouritesModel->count() == 1);
	assert(favouritesModel->index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Demo HD"));
	assert(controller.favouritesListModel()->rowCount() == 2);
	{
		AppController reloadedController;
		assert(reloadedController.bouquetEditor()->model()->rowCount() == 2);
		assert(reloadedController.activeChannelName() == QStringLiteral("Demo HD"));
	}
	assert(controller.bouquetEditor()->apply());
	assert(!controller.favouritesEditorHasPendingChanges());
	assert(controller.favouritesListModel()->rowCount() == 1);
	assert(controller.setChannelFavourite(1, true));
	assert(controller.applyChannelListChanges());
	assert(favouritesModel->count() == 2);
	assert(controller.bouquetEditor()->move(1, 0));
	assert(controller.favouritesEditorHasPendingChanges());
	controller.bouquetEditor()->discard();
	assert(!controller.favouritesEditorHasPendingChanges());
	assert(favouritesModel->index(0, 0).data(ChannelListModel::NameRole).toString()
		== QStringLiteral("Demo HD"));
	assert(controller.setChannelFavourite(1, false));
	assert(controller.applyChannelListChanges());
	assert(QFile::exists(controller.favouritesDatabasePath()));
	controller.setFavouritesFilter(QStringLiteral("missing"));
	assert(controller.favouritesListModel()->rowCount() == 0);
	controller.setFavouritesFilter({});
	assert(controller.favouritesListModel()->rowCount() == 1);
	controller.setViewerChannelFilter(QStringLiteral("radio"));
	assert(controller.viewerChannelListModel()->rowCount() == 1);
	controller.setViewerChannelFilter({});
	{
		AppController reloadedController;
		assert(reloadedController.bouquetEditor()->model()->rowCount() == 1);
		assert(reloadedController.bouquetEditor()->model()->index(0, 0)
			.data(ChannelListModel::NameRole).toString()
				== QStringLiteral("Demo HD"));
		assert(reloadedController.activeChannelName() == QStringLiteral("Demo HD"));
	}

	const auto transponders = controller.transpondersForSatellite(192);
	assert(transponders.size() == 2);
	assert(transponders[0].toMap().value(QStringLiteral("frequencyKhz")).toUInt()
		== 10729000U);
	assert(transponders[0].toMap().value(QStringLiteral("sourceIndex")).toInt() == 1);
	assert(transponders[1].toMap().value(QStringLiteral("frequencyKhz")).toUInt()
		== 11494000U);
	assert(transponders[1].toMap().value(QStringLiteral("sourceIndex")).toInt() == 0);

	const auto originalSatelliteSourcePath =
		temporaryDirectory.path() + QStringLiteral("/original-satellites.xml");
	QFile originalSatelliteSource(originalSatelliteSourcePath);
	assert(originalSatelliteSource.open(QIODevice::WriteOnly));
	assert(originalSatelliteSource.write(satelliteContents)
		== satelliteContents.size());
	originalSatelliteSource.close();
	const auto importedSatellitePath =
		temporaryDirectory.path() + QStringLiteral("/imported-satellites.xml");
	QFile importedSatelliteSource(importedSatellitePath);
	assert(importedSatelliteSource.open(QIODevice::WriteOnly));
	const QByteArray importedSatelliteContents {
		"<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
		"<satellites>\n"
		"  <sat name=\"Astra 28.2E\" position=\"282\">\n"
		"    <transponder frequency=\"10847000\" symbol_rate=\"23000000\" "
			"polarization=\"1\" fec_inner=\"3\" system=\"1\" modulation=\"2\" />\n"
		"  </sat>\n"
		"</satellites>\n"
	};
	assert(importedSatelliteSource.write(importedSatelliteContents)
		== importedSatelliteContents.size());
	importedSatelliteSource.close();
	const auto preview = controller.previewSatellites(importedSatellitePath);
	assert(preview.value(QStringLiteral("valid")).toBool());
	assert(preview.value(QStringLiteral("path")).toString()
		== importedSatellitePath);
	assert(preview.value(QStringLiteral("satellites")).toList().front()
		.toMap().value(QStringLiteral("position")).toInt() == 282);
	assert(controller.satellites().front().toMap()
		.value(QStringLiteral("position")).toInt() == 192);
	assert(controller.applySatelliteImport(importedSatellitePath));
	assert(controller.satellites().front().toMap()
		.value(QStringLiteral("position")).toInt() == 282);
	assert(controller.applySatelliteImport(originalSatelliteSourcePath));
	assert(controller.satellites().front().toMap()
		.value(QStringLiteral("position")).toInt() == 192);

	if (!controller.adapters().isEmpty())
	{
		const auto originalEnabled = controller.tunerEnabled(0);
		const auto originalPort = controller.satelliteDiseqcPort(0, 192);
		assert(controller.applyTunerSettings(
			{{QStringLiteral("0"), !originalEnabled}},
			{{QStringLiteral("0/192"), QStringLiteral("B")}},
			{{QStringLiteral("0/192/horizontalHigh"), false}}));
		assert(controller.tunerEnabled(0) == !originalEnabled);
		assert(controller.satelliteDiseqcPort(0, 192) == QStringLiteral("B"));
		assert(!controller.satelliteScanInputEnabled(
			0,
			192,
			QStringLiteral("horizontalHigh")));
		assert(controller.satelliteScanInputEnabled(
			0,
			192,
			QStringLiteral("verticalLow")));
		assert(controller.applyTunerSettings(
			{{QStringLiteral("0"), originalEnabled}},
			{{QStringLiteral("0/192"), originalPort}},
			{{QStringLiteral("0/192/horizontalHigh"), true}}));
	}

	const auto roundTripPath = dataDirectory + QStringLiteral("/roundtrip-lamedb");
	auto roundTripEntries = model->entries();
	roundTripEntries[0].streams = {
		{
			.pid = 0x006d,
			.streamType = 0x24,
			.kind = QStringLiteral("video"),
			.description = QStringLiteral("HEVC video")
		},
		{
			.pid = 0x0071,
			.streamType = 0x04,
			.kind = QStringLiteral("audio"),
			.description = QStringLiteral("MPEG audio"),
			.language = QStringLiteral("deu")
		},
		{
			.pid = 0x0072,
			.streamType = 0x06,
			.kind = QStringLiteral("subtitle"),
			.description = QStringLiteral("DVB subtitles"),
			.language = QStringLiteral("eng"),
			.subtitleType = 0x20,
			.compositionPageId = 3,
			.ancillaryPageId = 4
		}
	};
	QString saveError;
	assert(Enigma2ChannelDatabase::save(roundTripPath, roundTripEntries, saveError));
	{
		const auto failedSavePath = dataDirectory + QStringLiteral("/failed-save-lamedb");
		QFile savedChannels(failedSavePath);
		assert(savedChannels.open(QIODevice::WriteOnly));
		const QByteArray originalContents {"previous channel database\n"};
		assert(savedChannels.write(originalContents) == originalContents.size());
		savedChannels.close();
		assert(QDir {}.mkpath(failedSavePath + QStringLiteral(".opentv.json")));
		QString failedSaveError;
		assert(!Enigma2ChannelDatabase::save(failedSavePath, roundTripEntries, failedSaveError));
		assert(!failedSaveError.isEmpty());
		assert(savedChannels.open(QIODevice::ReadOnly));
		assert(savedChannels.readAll() == originalContents);
	}
	const auto roundTrip = Enigma2ChannelDatabase::load(
		roundTripPath,
		[](int)
		{
			return QStringLiteral("Astra 19.2E");
		});
	assert(roundTrip.error.isEmpty());
	assert(roundTrip.entries.size() == 2);
	const auto& roundTripEntry = roundTrip.entries.front();
	assert(roundTripEntry.name == QStringLiteral("Demo HD"));
	assert(roundTripEntry.provider == QStringLiteral("Demo Provider"));
	assert(roundTripEntry.dvbNamespace == 0x00c00000U);
	assert(roundTripEntry.transportStreamId == 1);
	assert(roundTripEntry.originalNetworkId == 1);
	assert(roundTripEntry.serviceType == 25);
	assert(roundTripEntry.pmtPid == 0x006c);
	assert(roundTripEntry.pcrPid == 0x006d);
	assert(roundTripEntry.videoPid == 0x006d);
	assert(roundTripEntry.videoType == 7);
	assert(roundTripEntry.caSystemIds == QVector<int> {0x0b00});
	assert(roundTripEntry.streams == roundTripEntries[0].streams);
	assert(QFile::exists(roundTripPath + QStringLiteral(".opentv.json")));

	controller.beginChannelListEdit();
	const auto appliedViewerCount = controller.viewerChannelListModel()->rowCount();
	const auto appliedMenuEntries = controller.favouriteMenuEntries();
	const auto removedIdentity = model->identityForVisibleRow(0);
	assert(controller.deleteChannel(0));
	assert(model->count() == 1);
	assert(controller.viewerChannelListModel()->rowCount() == appliedViewerCount);
	assert(controller.favouriteMenuEntries() == appliedMenuEntries);
	assert(controller.channel(removedIdentity).has_value());
	assert(controller.selectChannel(removedIdentity));
	assert(controller.channelListHasPendingChanges());
	const auto unchangedDatabase = Enigma2ChannelDatabase::load(
		controller.channelDatabasePath(),
		[](int)
		{
			return QStringLiteral("Astra 19.2E");
		});
	assert(unchangedDatabase.error.isEmpty());
	assert(unchangedDatabase.entries.size() == 2);

	controller.restoreChannelListChanges();
	assert(!controller.channelListHasPendingChanges());
	assert(model->count() == 2);

	assert(controller.deleteChannel(0));
	assert(controller.applyChannelListChanges());
	assert(controller.viewerChannelListModel()->rowCount() == appliedViewerCount - 1);
	assert(!controller.channel(removedIdentity).has_value());
	assert(!controller.channelListHasPendingChanges());
	const auto deletedDatabase = Enigma2ChannelDatabase::load(
		controller.channelDatabasePath(),
		[](int)
		{
			return QStringLiteral("Astra 19.2E");
		});
	assert(deletedDatabase.error.isEmpty());
	assert(deletedDatabase.entries.size() == 1);
	assert(deletedDatabase.entries.front().name == QStringLiteral("Demo Radio"));
	assert(controller.bouquetEditor()->model()->rowCount() == 0);
	{
		QFile favouritesFile(controller.favouritesDatabasePath());
		assert(favouritesFile.open(QIODevice::ReadOnly));
		const auto savedFavourites = QJsonDocument::fromJson(
			favouritesFile.readAll()).object().value(
				QStringLiteral("channels")).toArray();
		assert(savedFavourites.size() == 1);
		assert(savedFavourites[0].toObject().value(
			QStringLiteral("channelId")).toString() == selectedChannelIdentity);
		assert(savedFavourites[0].toObject().value(
			QStringLiteral("name")).toString() == QStringLiteral("Demo HD"));
	}
	QFile rebuiltDatabase(controller.channelDatabasePath());
	assert(rebuiltDatabase.open(QIODevice::WriteOnly | QIODevice::Truncate));
	assert(rebuiltDatabase.write(contents) == contents.size());
	rebuiltDatabase.close();
	{
		AppController rebuiltController;
		assert(rebuiltController.bouquetEditor()->model()->rowCount() == 1);
		assert(rebuiltController.bouquetEditor()->model()->index(0, 0)
			.data(ChannelListModel::NameRole).toString()
				== QStringLiteral("Demo HD"));
	}
	controller.discardChannelListChanges();

	QSettings legacySettings(
		controller.settingsDirectory() + QStringLiteral("/settings.ini"),
		QSettings::IniFormat);
	legacySettings.remove(QStringLiteral("dvbapi/enabled"));
	legacySettings.remove(QStringLiteral("oscam/autoStartEnabled"));
	legacySettings.setValue(QStringLiteral("oscam/enabled"), true);
	legacySettings.setValue(QStringLiteral("oscam/disclaimerVersion"), 1);
	legacySettings.sync();
	AppController legacyController;
	assert(legacyController.dvbApiEnabled());
	assert(legacyController.oscamAutoStartEnabled());
	QSettings disclaimerSettings(
		legacyController.settingsDirectory() + QStringLiteral("/settings.ini"),
		QSettings::IniFormat);
	assert(!disclaimerSettings.contains(
		QStringLiteral("oscam/disclaimerVersion")));
	assert(legacyController.applyConditionalAccessSettings(
		false,
		QStringLiteral("127.0.0.1"),
		17992,
		false,
		false,
		false,
		QStringLiteral("oscam")));
	assert(!legacyController.dvbApiEnabled());
	assert(!legacyController.oscamAutoStartEnabled());
	QSettings migratedSettings(
		legacyController.settingsDirectory() + QStringLiteral("/settings.ini"),
		QSettings::IniFormat);
	assert(!migratedSettings.contains(QStringLiteral("oscam/enabled")));

	// Volume steps are reported at once but written only after the last one,
	// and at the latest when the controller is destroyed.
	{
		QString settingsPath;
		{
			AppController volumeController;
			settingsPath = volumeController.settingsDirectory() + QStringLiteral("/settings.ini");
			volumeController.setViewerVolume(31);
			volumeController.setViewerVolume(33);
			assert(volumeController.viewerVolume() == 33);
			QSettings unsaved(settingsPath, QSettings::IniFormat);
			assert(unsaved.value(QStringLiteral("viewer/volume")).toInt() != 33);
		}
		QSettings saved(settingsPath, QSettings::IniFormat);
		assert(saved.value(QStringLiteral("viewer/volume")).toInt() == 33);
		AppController reloaded;
		assert(reloaded.viewerVolume() == 33);
	}

	// The channel search refuses an unknown tuner without starting, and a
	// window reporting a stop with no search pending changes nothing.
	{
		AppController searchController;
		auto& search = *searchController.channelSearch();
		assert(!search.active());
		assert(search.signalQuality().value(QStringLiteral("available")).toBool() == false);
		assert(!search.start(-1, 192, {}, false));
		assert(!search.active());
		assert(!search.status().isEmpty());
		assert(!search.startAllSatellites(searchController.adapters().size(), false));
		assert(!search.active());
		searchController.playbackStopped();
		assert(!search.active());
		search.cancel();
		assert(!search.active());
	}
	testImportedBouquetReplacement();
	return 0;
}
