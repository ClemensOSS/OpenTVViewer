#include "AppController.hpp"

#include "ChannelListModel.hpp"
#include "ChannelScanner.hpp"
#include "ChannelCatalog.hpp"
#include "TunerSettings.hpp"
#include "BouquetEditor.hpp"
#include "ChannelUserDataStore.hpp"
#include "Enigma2ChannelDatabase.hpp"
#include "ChannelSessionData.hpp"
#include "HardwareDecoderDevice.hpp"
#include "Logging.hpp"
#include "LocalizationManager.hpp"
#include "PiconStore.hpp"
#include "SatelliteDatabaseParser.hpp"
#include "SystemMemoryInfo.hpp"
#include "UiAppearance.hpp"

#include "opentv/core/TsInspector.hpp"

#ifdef OPENTV_HAS_LINUX_DVB
#include "opentv/dvb/LinuxDvbDiscovery.hpp"
#include "opentv/dvb/LinuxDvbTuner.hpp"
#endif

#include <QCryptographicHash>
#include <QColor>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHash>
#include <QImageReader>
#include <QMetaMethod>
#include <QMetaObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QTimeZone>
#include <QUrl>
#include <QVariantMap>
#include <QtConcurrentRun>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace
{
	constexpr auto OscamWebInterfacePort = 17891;
	constexpr auto DefaultDvbApiPort = 17992;
	constexpr auto DefaultProgrammeOverlayOpacity = 82;
	constexpr auto DefaultProgrammeOverlayWidth = 88;
	constexpr auto DefaultProgrammeOverlaySize = 100;
	const QStringList ViewerMenuSectionOrder {
		QStringLiteral("file"),
		QStringLiteral("favourites"),
		QStringLiteral("view"),
		QStringLiteral("settings"),
		QStringLiteral("playback"),
		QStringLiteral("help")
	};

	[[nodiscard]] QStringList normalizedViewerMenuSections(
		const QStringList& sections)
	{
		QStringList normalizedSections;
		for (const auto& section : ViewerMenuSectionOrder)
		{
			if (sections.contains(section))
			{
				normalizedSections.push_back(section);
			}
		}
		return normalizedSections;
	}

	struct PiconFolderStageResult
	{
		PiconFolderInspection inspection;
		QHash<QString, QUrl> resolvedPicons;
	};

	struct PiconApplyResult
	{
		bool success {};
		QString error;
		QHash<QString, QUrl> primaryPicons;
		QHash<QString, QUrl> secondaryPicons;
		int primaryFileCount {};
		int secondaryFileCount {};
	};

	struct PiconResolutionResult
	{
		QHash<QString, QUrl> primaryPicons;
		QHash<QString, QUrl> secondaryPicons;
	};

	[[nodiscard]] bool isSuitableSubtitleFontFamily(const QString& family)
	{
		const auto writingSystems = QFontDatabase::writingSystems(family);
		return !QFontDatabase::isPrivateFamily(family)
			&& QFontDatabase::isSmoothlyScalable(family)
			&& !writingSystems.isEmpty()
			&& !writingSystems.contains(QFontDatabase::Symbol);
	}

	[[nodiscard]] QVariantMap programmeMap(const EpgEvent& event)
	{
		return {
			{QStringLiteral("available"), true},
			{QStringLiteral("eventId"), event.eventId},
			{QStringLiteral("title"), event.title},
			{QStringLiteral("subtitle"), event.subtitle},
			{QStringLiteral("description"), event.description},
			{QStringLiteral("startTime"), event.startTime},
			{QStringLiteral("endTime"), event.endTime}
		};
	}

	[[nodiscard]] QString compactTunerDescription(QString description)
	{
		description = description.trimmed();
		const auto separator = description.indexOf(
			QStringLiteral(" — "));
		if (separator > 0)
		{
			description = description.left(separator);
		}
		const auto capabilities = description.lastIndexOf(
			QStringLiteral(" ("));
		if (capabilities > 0 && description.endsWith(QLatin1Char(')')))
		{
			description.truncate(capabilities);
		}
		return description.trimmed();
	}

	bool writeConfigurationFile(const QString& path, const QByteArray& contents)
	{
		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly)
			|| file.write(contents) != contents.size())
		{
			file.cancelWriting();
			return false;
		}
		return file.commit();
	}

}

AppController::AppController(QObject *parent)
	: QObject(parent)
{
	_viewerVolumeSaveTimer.setSingleShot(true);
	_viewerVolumeSaveTimer.setInterval(1000);
	connect(&_viewerVolumeSaveTimer, &QTimer::timeout, this, &AppController::saveViewerVolume);
	connect(
		this,
		&AppController::piconsChanged,
		this,
		&AppController::updateFavouriteMenuEntries);
	_hardwareDecoderDevices = detectHardwareDecoderDevices();
	for (const auto& device : _hardwareDecoderDevices)
	{
		qCInfo(applicationLog).noquote()
			<< "Detected hardware decoder" << device.label
			<< "as" << device.id << "at" << device.devicePath;
	}
	_settingsDirectory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
	_dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	_channelSearch = std::make_unique<ChannelSearch>(*this);
	_streamImport = std::make_unique<StreamChannelImport>(*this);
	_channelListModel = new ChannelListModel(this);
	_viewerChannelListModel = new ChannelListModel(this);
	_favouritesListModel = new ChannelListModel(this);
	_favouritesListModel->setSortingEnabled(false);
	QDir {}.mkpath(_settingsDirectory);
	QDir {}.mkpath(_dataDirectory);
	_settings = new QSettings(_settingsDirectory + QStringLiteral("/settings.ini"), QSettings::IniFormat, this);
	applyStoredUiAppearance();
	_tunerSettings = std::make_unique<TunerSettings>(*_settings);
	_catalog = std::make_unique<ChannelCatalog>(channelDatabasePath(), _dataDirectory);
	_bouquetEditor = std::make_unique<BouquetEditor>(*this, *_catalog);
	connect(_bouquetEditor.get(), &BouquetEditor::applied, this, [this]()
		{
			rebuildAudioPreferenceCatalogue();
			rebuildSecondaryChannelModels();
		});
	_primaryPiconStore = std::make_unique<PiconStore>(
		QDir(_dataDirectory).filePath(QStringLiteral("picons")));
	_secondaryPiconStore = std::make_unique<PiconStore>(
		QDir(_dataDirectory).filePath(QStringLiteral("picons-secondary")));
	applyLoggingLevelSelection(loggingLevels());
	setTerminalLoggingEnabled(terminalLoggingEnabled());
	_epgCache = std::make_unique<ChannelSessionData>(
		QDir(_dataDirectory).filePath(QStringLiteral("epg-cache.sqlite")),
		QDir(_settingsDirectory).filePath(QStringLiteral("channel-session.ini")));
	connect(_epgCache.get(), &ChannelSessionData::changed,
		this, &AppController::programmeGuideChanged);
	auto *programmeRefreshTimer = new QTimer(this);
	programmeRefreshTimer->setInterval(15 * 1000);
	connect(
		programmeRefreshTimer,
		&QTimer::timeout,
		this,
		&AppController::programmeGuideChanged);
	programmeRefreshTimer->start();
	qCInfo(applicationLog).noquote()
		<< "Using settings directory" << _settingsDirectory
		<< "and data directory" << _dataDirectory;
	_settings->remove(QStringLiteral("inspector/lastSatelliteSourcePath"));
	_settings->remove(QStringLiteral("oscam/disclaimerVersion"));
	_settings->sync();
	_lastTransportStreamPath = _settings->value(QStringLiteral("inspector/lastTransportStreamPath")).toString();
	refreshAdapters();

	if (QFileInfo::exists(satelliteDatabasePath()))
	{
		loadSatellites(satelliteDatabasePath(), false);
	}
	loadChannels();
	loadFavourites();
	loadChannelPreferences();
	rebuildAudioPreferenceCatalogue();
	resolvePicons();
	rebuildSecondaryChannelModels();
	auto initialChannelIdentity = rememberLastChannel()
		? ChannelSessionData::rememberedChannel(
			QDir(_settingsDirectory).filePath(QStringLiteral("channel-session.ini")),
			_settings->value(QStringLiteral("viewer/lastChannelIdentity")).toString())
		: QString {};
	const auto rememberedChannel = std::ranges::find_if(
		_channelListModel->entries(),
		[&initialChannelIdentity](const ChannelEntry& channel)
		{
			return channelIdentity(channel) == initialChannelIdentity;
		});
	if (rememberedChannel == _channelListModel->entries().end())
	{
		initialChannelIdentity =
			_favouritesListModel->identityForVisibleRow(0);
	}
	if (!initialChannelIdentity.isEmpty())
	{
		selectChannel(initialChannelIdentity);
	}
}

AppController::~AppController()
{
	saveViewerVolume();
	_streamImport.reset();
	_channelSearch.reset();
}

QVariantList AppController::adapters() const
{
	return _adapters;
}

QVariantList AppController::satellites() const
{
	return _satellites;
}

QVariantList AppController::transponders() const
{
	return _transponders;
}

QString AppController::status() const
{
	return _status;
}

QString AppController::settingsDirectory() const
{
	return _settingsDirectory;
}

QString AppController::dataDirectory() const
{
	return _dataDirectory;
}

QString AppController::satelliteDatabasePath() const
{
	return _dataDirectory + QStringLiteral("/satellites.xml");
}

QString AppController::lastTransportStreamPath() const
{
	return _lastTransportStreamPath;
}

void AppController::setLastTransportStreamPath(const QString& path)
{
	_lastTransportStreamPath = path;
	_settings->setValue(QStringLiteral("inspector/lastTransportStreamPath"), path);
	emit settingsChanged();
}

void AppController::reportStatus(QString status)
{
	setStatus(std::move(status));
}

bool AppController::favouritesPanePinned() const
{
	return _settings->value(
		QStringLiteral("viewer/favouritesPanePinned"),
		false).toBool();
}

void AppController::setFavouritesPanePinned(bool pinned)
{
	if (favouritesPanePinned() == pinned)
	{
		return;
	}
	_settings->setValue(QStringLiteral("viewer/favouritesPanePinned"), pinned);
	emit settingsChanged();
}

bool AppController::viewerAlwaysOnTop() const
{
	return _settings->value(
		QStringLiteral("viewer/alwaysOnTop"),
		false).toBool();
}

void AppController::setViewerAlwaysOnTop(bool alwaysOnTop)
{
	if (viewerAlwaysOnTop() == alwaysOnTop)
	{
		return;
	}
	_settings->setValue(
		QStringLiteral("viewer/alwaysOnTop"),
		alwaysOnTop);
	_settings->sync();
	emit settingsChanged();
}

bool AppController::viewerAlwaysOnTopSupported() const
{
	return !QGuiApplication::platformName().startsWith(
		QStringLiteral("wayland"));
}

QString AppController::favouritesSearchMode() const
{
	const auto mode = _settings->value(
		QStringLiteral("viewer/favouritesSearchMode"),
		QStringLiteral("always")).toString();
	return mode == QStringLiteral("hidden")
			|| mode == QStringLiteral("scrollbar")
		? mode
		: QStringLiteral("always");
}

QString AppController::uiColorScheme() const
{
	const auto scheme = _settings->value(
		QStringLiteral("interface/colorScheme"),
		QStringLiteral("system")).toString();
	return scheme == QStringLiteral("light")
			|| scheme == QStringLiteral("dark")
			|| scheme == QStringLiteral("oled")
		? scheme
		: QStringLiteral("system");
}

QString AppController::uiAccentColor() const
{
	const auto value = _settings->value(
		QStringLiteral("interface/accentColor"),
		QStringLiteral("system")).toString();
	const QColor color {value};
	return value == QStringLiteral("system") || !color.isValid()
		? QStringLiteral("system")
		: color.name(QColor::HexRgb);
}

QString AppController::uiDensity() const
{
	return _settings->value(
		QStringLiteral("interface/density"),
		QStringLiteral("compact")).toString() == QStringLiteral("standard")
		? QStringLiteral("standard")
		: QStringLiteral("compact");
}

bool AppController::uiAlternatingRows() const
{
	return _settings->value(
		QStringLiteral("interface/alternatingRows"),
		true).toBool();
}

QString AppController::uiSeparatorStyle() const
{
	const auto style = _settings->value(
		QStringLiteral("interface/separatorStyle"),
		QStringLiteral("subtle")).toString();
	return style == QStringLiteral("none")
			|| style == QStringLiteral("strong")
		? style
		: QStringLiteral("subtle");
}

QString AppController::uiLanguage() const
{
	const auto language = _settings->value(
		QStringLiteral("interface/language"),
		QStringLiteral("en")).toString();
	return LocalizationManager::normalizedLanguage(language);
}

QVariantList AppController::uiLanguages() const
{
	return LocalizationManager::languages();
}

QStringList AppController::viewerTopMenuSections() const
{
	const auto storedSections = _settings->value(
		QStringLiteral("viewer/topMenuSections"),
		ViewerMenuSectionOrder).toStringList();
	return normalizedViewerMenuSections(storedSections);
}

bool AppController::viewerContextMenuEnabled() const
{
	return _settings->value(
		QStringLiteral("viewer/contextMenuEnabled"),
		true).toBool();
}

QStringList AppController::viewerContextMenuSections() const
{
	const auto storedSections = _settings->value(
		QStringLiteral("viewer/contextMenuSections"),
		ViewerMenuSectionOrder).toStringList();
	return normalizedViewerMenuSections(storedSections);
}

namespace
{
	const QStringList ChannelPaneStartTabs {
		QStringLiteral("last"),
		QStringLiteral("favourites"),
		QStringLiteral("first"),
		QStringLiteral("channels")
	};

	// Before bouquets, one value chose between a hidden pane, Favourites and
	// All channels.
	[[nodiscard]] QString legacySidePaneCollection(const QSettings& settings)
	{
		return settings.value(QStringLiteral("viewer/sidePaneCollection")).toString();
	}
}

bool AppController::channelPaneEnabled() const
{
	return _settings->value(
		QStringLiteral("viewer/channelPaneEnabled"),
		legacySidePaneCollection(*_settings) != QStringLiteral("off")).toBool();
}

QString AppController::channelPaneStartTab() const
{
	const auto legacy = legacySidePaneCollection(*_settings);
	const auto fallback = legacy == QStringLiteral("channels") || legacy == QStringLiteral("favourites")
		? legacy
		: QStringLiteral("last");
	const auto tab = _settings->value(QStringLiteral("viewer/channelPaneStartTab"), fallback).toString();
	return ChannelPaneStartTabs.contains(tab) ? tab : QStringLiteral("last");
}

bool AppController::channelPaneFavouritesTab() const
{
	return _settings->value(QStringLiteral("viewer/channelPaneFavouritesTab"), true).toBool();
}

bool AppController::channelPaneAllChannelsTab() const
{
	return _settings->value(QStringLiteral("viewer/channelPaneAllChannelsTab"), true).toBool();
}

QString AppController::channelPaneLastTab() const
{
	return _settings->value(QStringLiteral("viewer/channelPaneLastTab"), QStringLiteral("favourites")).toString();
}

void AppController::setChannelPaneLastTab(const QString& tab)
{
	if (tab.isEmpty() || tab == channelPaneLastTab())
	{
		return;
	}
	_settings->setValue(QStringLiteral("viewer/channelPaneLastTab"), tab);
	_settings->sync();
	emit channelPaneLastTabChanged();
}

bool AppController::applyChannelPaneSettings(
	bool enabled,
	const QString& startTab,
	bool favouritesTab,
	bool allChannelsTab)
{
	if (!ChannelPaneStartTabs.contains(startTab))
	{
		setStatus(tr("Unable to apply invalid channel pane settings"));
		return false;
	}
	if (channelPaneEnabled() == enabled
		&& channelPaneStartTab() == startTab
		&& channelPaneFavouritesTab() == favouritesTab
		&& channelPaneAllChannelsTab() == allChannelsTab)
	{
		return true;
	}
	_settings->setValue(QStringLiteral("viewer/channelPaneEnabled"), enabled);
	_settings->setValue(QStringLiteral("viewer/channelPaneStartTab"), startTab);
	_settings->setValue(QStringLiteral("viewer/channelPaneFavouritesTab"), favouritesTab);
	_settings->setValue(QStringLiteral("viewer/channelPaneAllChannelsTab"), allChannelsTab);
	_settings->remove(QStringLiteral("viewer/sidePaneCollection"));
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save channel pane settings"));
		return false;
	}
	emit settingsChanged();
	setStatus(tr("Channel pane settings applied"));
	return true;
}

QString AppController::playbackBackend() const
{
	// Development override for one run; the stored setting is unchanged.
	const auto overrideBackend = qEnvironmentVariable("OPENTV_PLAYBACK_BACKEND");
	if (overrideBackend == QStringLiteral("gstreamer")
		|| overrideBackend == QStringLiteral("ffmpeg"))
	{
		return overrideBackend;
	}
	const auto backend = _settings->value(
		QStringLiteral("viewer/playbackBackend"),
		QStringLiteral("ffmpeg")).toString();
	if (backend == QStringLiteral("gstreamer")
		|| backend == QStringLiteral("qt"))
	{
		return QStringLiteral("gstreamer");
	}
	return QStringLiteral("ffmpeg");
}

QString AppController::hardwareDecodingMode() const
{
	const auto mode = _settings->value(
		QStringLiteral("viewer/hardwareDecodingMode"),
		QStringLiteral("automatic")).toString();
	return mode == QStringLiteral("software")
		? mode
		: QStringLiteral("automatic");
}

QString AppController::hardwareDecoderDevice() const
{
	const auto device = _settings->value(
		QStringLiteral("viewer/hardwareDecoderDevice"),
		QStringLiteral("automatic")).toString();
	return device == QStringLiteral("automatic")
			|| device.startsWith(QStringLiteral("pci:"))
		? device
		: QStringLiteral("automatic");
}

QVariantList AppController::hardwareDecoderDevices() const
{
	QVariantList choices;
	for (const auto& device : _hardwareDecoderDevices)
	{
		choices.push_back(QVariantMap {
			{QStringLiteral("label"), device.label},
			{QStringLiteral("value"), device.id},
			{QStringLiteral("available"), true},
			{QStringLiteral("recommended"), device.id == _renderingDeviceId},
			{QStringLiteral("api"), hardwareDecoderApiName(device.api)}
		});
	}
	const auto selectedDevice = hardwareDecoderDevice();
	if (selectedDevice != QStringLiteral("automatic")
		&& !::hardwareDecoderDevice(
			_hardwareDecoderDevices,
			selectedDevice).has_value())
	{
		choices.push_back(QVariantMap {
			{
				QStringLiteral("label"),
				tr("Unavailable hardware decoder (%1)").arg(selectedDevice)
			},
			{QStringLiteral("value"), selectedDevice},
			{QStringLiteral("available"), false},
			{QStringLiteral("api"), QString {}}
		});
	}
	return choices;
}

HardwareDecoderPreference AppController::hardwareDecoderPreference() const
{
	return resolveHardwareDecoderPreference(_hardwareDecoderDevices,
		hardwareDecodingMode() == QStringLiteral("software"),
		hardwareDecoderDevice(), _renderingDeviceId);
}

void AppController::setRenderingDevice(const QString& deviceId)
{
	const auto known = ::hardwareDecoderDevice(_hardwareDecoderDevices, deviceId);
	const auto recommendedId = known ? known->id : QString {};
	if (_renderingDeviceId == recommendedId)
	{
		return;
	}
	const auto previous = hardwareDecoderPreference();
	_renderingDeviceId = recommendedId;
	// Runtime discovery must not reload settings drafts or persist a selection.
	emit hardwareDecoderDevicesChanged();
	if (previous != hardwareDecoderPreference())
	{
		emit playbackConfigurationChanged();
	}
}

QString AppController::videotextDisplayMode() const
{
	const auto mode = _settings->value(
		QStringLiteral("viewer/videotextDisplayMode"),
		QStringLiteral("osd")).toString();
	return mode == QStringLiteral("window")
		? mode
		: QStringLiteral("osd");
}

int AppController::videotextOpacity() const
{
	const auto opacity = _settings->value(
		QStringLiteral("viewer/videotextOpacity"),
		100).toInt();
	return opacity == 0 || opacity == 25 || opacity == 50 || opacity == 75
		? opacity
		: 100;
}

void AppController::setVideotextOpacity(int opacity)
{
	if (opacity != 0 && opacity != 25 && opacity != 50
		&& opacity != 75 && opacity != 100)
	{
		return;
	}
	if (videotextOpacity() == opacity)
	{
		return;
	}
	_settings->setValue(QStringLiteral("viewer/videotextOpacity"), opacity);
	_settings->sync();
	emit videotextSettingsChanged();
}

QString AppController::subtitleDefaultMode() const
{
	const auto mode = _settings->value(
		QStringLiteral("viewer/subtitleDefaultMode"),
		QStringLiteral("off")).toString();
	return mode == QStringLiteral("preferDvb")
		|| mode == QStringLiteral("preferTeletext")
		? mode
		: QStringLiteral("off");
}

bool AppController::rememberSubtitleChoices() const
{
	return _settings->value(
		QStringLiteral("viewer/rememberSubtitleChoices"),
		false).toBool();
}

QVariantList AppController::savedSubtitleChoices() const
{
	const auto& preferences = _channelListEditing
		? _channelEditor.originalSubtitlePreferences
		: _catalog->subtitlePreferences();
	auto identities = preferences.keys();
	std::ranges::sort(
		identities,
		[this](const QString& left, const QString& right)
		{
			const auto leftChannel = channel(left);
			const auto rightChannel = channel(right);
			const auto leftName = leftChannel.has_value()
				? leftChannel->name
				: left;
			const auto rightName = rightChannel.has_value()
				? rightChannel->name
				: right;
			return leftName.compare(rightName, Qt::CaseInsensitive) < 0;
		});
	QVariantList choices;
	choices.reserve(identities.size());
	for (const auto& identity : identities)
	{
		const auto selectedChannel = channel(identity);
		choices.push_back(QVariantMap {
			{QStringLiteral("channelId"), identity},
			{QStringLiteral("channelName"), selectedChannel.has_value()
				? selectedChannel->name
				: identity},
			{QStringLiteral("selection"), subtitlePreferenceLabel(
				preferences.value(identity))}
		});
	}
	return choices;
}

QStringList AppController::subtitleFontFamilies() const
{
	auto families = QFontDatabase::families();
	families.erase(
		std::remove_if(
			families.begin(),
			families.end(),
			[](const QString& family)
			{
				return !isSuitableSubtitleFontFamily(family);
			}),
		families.end());
	return families;
}

QString AppController::subtitleFontFamily() const
{
	const auto family = _settings->value(
		QStringLiteral("viewer/subtitleFontFamily")).toString().trimmed();
	return family.isEmpty() || isSuitableSubtitleFontFamily(family)
		? family
		: QString {};
}

int AppController::subtitleTextSize() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/subtitleTextSizePixels"),
			24).toInt(),
		12,
		128);
}

bool AppController::subtitleScaleWithVideo() const
{
	return _settings->value(
		QStringLiteral("viewer/subtitleScaleWithVideo"),
		true).toBool();
}

QString AppController::subtitleTextColor() const
{
	const QColor color {_settings->value(
		QStringLiteral("viewer/subtitleTextColor"),
		QStringLiteral("#ffffff")).toString()};
	return color.isValid()
		? color.name(QColor::HexRgb)
		: QStringLiteral("#ffffff");
}

int AppController::subtitleTextOpacity() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/subtitleTextOpacity"),
			100).toInt(),
		0,
		100);
}

QString AppController::subtitleBackgroundColor() const
{
	const QColor color {_settings->value(
		QStringLiteral("viewer/subtitleBackgroundColor"),
		QStringLiteral("#000000")).toString()};
	return color.isValid()
		? color.name(QColor::HexRgb)
		: QStringLiteral("#000000");
}

int AppController::subtitleBackgroundOpacity() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/subtitleBackgroundOpacity"),
			70).toInt(),
		0,
		100);
}

int AppController::subtitleBackgroundPadding() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/subtitleBackgroundPadding"),
			6).toInt(),
		0,
		24);
}

int AppController::subtitleLineSpacing() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/subtitleLineSpacing"),
			0).toInt(),
		-10,
		24);
}

bool AppController::subtitleSeparateLineBackgrounds() const
{
	return _settings->value(
		QStringLiteral("viewer/subtitleSeparateLineBackgrounds"),
		false).toBool();
}

int AppController::subtitleHeight() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/subtitleHeightPercent"),
			10).toInt(),
		0,
		100);
}

int AppController::subtitleDvbSize() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/subtitleDvbSizePercent"),
			100).toInt(),
		50,
		400);
}

bool AppController::subtitleOverrideDvbPosition() const
{
	return _settings->value(
		QStringLiteral("viewer/subtitleOverrideDvbPosition"),
		false).toBool();
}

bool AppController::subtitleOverrideDvbColors() const
{
	return _settings->value(
		QStringLiteral("viewer/subtitleOverrideDvbColors"),
		false).toBool();
}

bool AppController::timeshiftEnabled() const
{
	return _settings->value(
		QStringLiteral("viewer/timeshiftEnabled"),
		true).toBool();
}

QString AppController::timeshiftStorageMode() const
{
	const auto mode = _settings->value(
		QStringLiteral("viewer/timeshiftStorageMode"),
		QStringLiteral("memory")).toString();
	return mode == QStringLiteral("file")
		? mode
		: QStringLiteral("memory");
}

QString AppController::timeshiftStoragePath() const
{
	return _settings->value(
		QStringLiteral("viewer/timeshiftStoragePath"),
		QDir {_dataDirectory}.filePath(QStringLiteral("timeshift"))).toString();
}

int AppController::systemMemorySizeMiB() const
{
	constexpr std::uint64_t Mebibyte = 1024ULL * 1024ULL;
	constexpr std::uint64_t FallbackMemoryMiB = 1048576;
	const auto totalBytes = SystemMemoryInfo::totalBytes();
	const auto memorySizeMiB = totalBytes.has_value()
		? *totalBytes / Mebibyte
		: FallbackMemoryMiB;
	return static_cast<int>(std::clamp<std::uint64_t>(
		memorySizeMiB,
		512,
		std::numeric_limits<int>::max()));
}

int AppController::timeshiftMemoryReserveMiB() const
{
	const auto maximumReserveMiB = systemMemorySizeMiB() - 256;
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/timeshiftMemoryReserveMiB"),
			2048).toInt(),
		256,
		maximumReserveMiB);
}

int AppController::timeshiftMaximumMemorySizeMiB() const
{
	const auto maximumCacheSizeMiB = systemMemorySizeMiB()
		- timeshiftMemoryReserveMiB();
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/timeshiftMaximumMemorySizeMiB"),
			8192).toInt(),
		256,
		maximumCacheSizeMiB);
}

int AppController::timeshiftMaximumFileSizeMiB() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/timeshiftMaximumFileSizeMiB"),
			8192).toInt(),
		256,
		1048576);
}

int AppController::timeshiftDiskReserveMiB() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/timeshiftDiskReserveMiB"),
			2048).toInt(),
		256,
		1048576);
}

QString AppController::defaultRecordingDirectory()
{
	auto videos = QStandardPaths::writableLocation(
		QStandardPaths::MoviesLocation);
	if (videos.isEmpty())
	{
		videos = QDir::homePath();
	}
	return QDir {videos}.filePath(QStringLiteral("OpenTVViewer"));
}

QString AppController::recordingDirectory() const
{
	const auto directory = _settings->value(
		QStringLiteral("recording/directory")).toString().trimmed();
	return directory.isEmpty()
		? defaultRecordingDirectory()
		: directory;
}

QString AppController::recordingFormat() const
{
	return _settings->value(QStringLiteral("recording/format")).toString()
		== QStringLiteral("mkv")
			? QStringLiteral("mkv")
			: QStringLiteral("ts");
}

bool AppController::recordingWriteMetadata() const
{
	return _settings->value(
		QStringLiteral("recording/writeMetadata"),
		true).toBool();
}

QString AppController::programmeOverlayColor() const
{
	const QColor color {_settings->value(
		QStringLiteral("viewer/programmeOverlayColor"),
		QStringLiteral("#36bde8")).toString()};
	return color.isValid()
		? color.name(QColor::HexRgb)
		: QStringLiteral("#36bde8");
}

QString AppController::programmeOverlayBackgroundColor() const
{
	const QColor color {_settings->value(
		QStringLiteral("viewer/programmeOverlayBackgroundColor"),
		QStringLiteral("#091421")).toString()};
	return color.isValid()
		? color.name(QColor::HexRgb)
		: QStringLiteral("#091421");
}

int AppController::programmeOverlayTextOpacity() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/programmeOverlayTextOpacity"),
			100).toInt(),
		0,
		100);
}

int AppController::programmeOverlayOpacity() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/programmeOverlayOpacity"),
			DefaultProgrammeOverlayOpacity).toInt(),
		0,
		95);
}

int AppController::programmeOverlayWidth() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/programmeOverlayWidth"),
			DefaultProgrammeOverlayWidth).toInt(),
		50,
		100);
}

int AppController::programmeOverlaySize() const
{
	return std::clamp(
		_settings->value(
			QStringLiteral("viewer/programmeOverlaySize"),
			DefaultProgrammeOverlaySize).toInt(),
		75,
		200);
}

bool AppController::programmeOverlayScaleWithVideo() const
{
	return _settings->value(
		QStringLiteral("viewer/programmeOverlayScaleWithVideo"),
		true).toBool();
}

bool AppController::programmeOverlayLooping() const
{
	return _settings->value(
		QStringLiteral("viewer/programmeOverlayLooping"),
		true).toBool();
}

int AppController::programmeOverlayNumberBase() const
{
	return _settings->value(
		QStringLiteral("viewer/programmeOverlayNumberBase"),
		1).toInt() == 0 ? 0 : 1;
}

QString AppController::channelListPiconSet() const
{
	const auto piconSet = _settings->value(
		QStringLiteral("viewer/channelListPiconSet"),
		QStringLiteral("primary")).toString();
	return piconSet == QStringLiteral("secondary")
			|| piconSet == QStringLiteral("none")
		? piconSet
		: QStringLiteral("primary");
}

QString AppController::programmeOverlayPiconSet() const
{
	const auto piconSet = _settings->value(
		QStringLiteral("viewer/programmeOverlayPiconSet"),
		QStringLiteral("primary")).toString();
	return piconSet == QStringLiteral("secondary")
			|| piconSet == QStringLiteral("none")
		? piconSet
		: QStringLiteral("primary");
}

bool AppController::rememberLastChannel() const
{
	return _settings->value(
		QStringLiteral("viewer/rememberLastChannel"),
		true).toBool();
}

QString AppController::qtPlatformMode() const
{
	const auto mode = _settings->value(
		QStringLiteral("interface/qtPlatformMode"),
		QStringLiteral("xwayland")).toString();
	return mode == QStringLiteral("wayland")
			|| mode == QStringLiteral("automatic")
		? mode
		: QStringLiteral("xwayland");
}

bool AppController::qtPlatformSelectionSupported() const
{
#ifdef Q_OS_LINUX
	return true;
#else
	return false;
#endif
}

bool AppController::dvbApiEnabled() const
{
	return _settings->value(
		QStringLiteral("dvbapi/enabled"),
		_settings->value(
			QStringLiteral("oscam/enabled"),
			false)).toBool();
}

QString AppController::dvbApiHost() const
{
	const auto host = _settings->value(
		QStringLiteral("dvbapi/host"),
		QStringLiteral("127.0.0.1")).toString().trimmed();
	return host.isEmpty() ? QStringLiteral("127.0.0.1") : host;
}

int AppController::dvbApiPort() const
{
	const auto port = _settings->value(
		QStringLiteral("dvbapi/port"),
		DefaultDvbApiPort).toInt();
	return port >= 1 && port <= 65535 ? port : DefaultDvbApiPort;
}

bool AppController::oscamAutoStartEnabled() const
{
	return _settings->value(
		QStringLiteral("oscam/autoStartEnabled"),
		_settings->value(
			QStringLiteral("oscam/enabled"),
			false)).toBool();
}

QString AppController::oscamExecutable() const
{
	const auto executable = _settings->value(
		QStringLiteral("oscam/executable"),
		QStringLiteral("oscam")).toString().trimmed();
	return executable.isEmpty() ? QStringLiteral("oscam") : executable;
}

QString AppController::oscamConfigDirectory() const
{
	return _settingsDirectory + QStringLiteral("/oscam");
}

QString AppController::oscamWebInterfaceUrl() const
{
	return QStringLiteral("http://127.0.0.1:%1/").arg(OscamWebInterfacePort);
}

QVariantList AppController::loggingCategories() const
{
	return loggingCategoryEntries();
}

QVariantMap AppController::loggingLevels() const
{
	return normalizedLoggingLevels(
		_settings->value(QStringLiteral("logging/categoryLevels")).toMap(),
		_settings->value(
			QStringLiteral("logging/enabledCategories")).toStringList());
}

QString AppController::logFilePath() const
{
	return applicationLogFilePath();
}

bool AppController::terminalLoggingEnabled() const
{
	return _settings->value(
		QStringLiteral("logging/terminalOutputEnabled"), false).toBool();
}

bool AppController::automaticallyUpdateChannelMetadata() const
{
	return _settings->value(
		QStringLiteral("viewer/automaticallyUpdateChannelMetadata"),
		true).toBool();
}

QStringList AppController::audioPreferenceOrder() const
{
	return _audioPreferenceOrder;
}

QVariantList AppController::audioPreferenceEntries() const
{
	return _audioPreferenceEntries;
}

int AppController::viewerVolume() const
{
	if (_pendingViewerVolume.has_value())
	{
		return *_pendingViewerVolume;
	}
	return std::clamp(
		_settings->value(QStringLiteral("viewer/volume"), 70).toInt(),
		0,
		100);
}

void AppController::setViewerVolume(int volume)
{
	volume = std::clamp(volume, 0, 100);
	if (viewerVolume() == volume)
	{
		return;
	}
	// Every wheel step would otherwise write the settings file.
	_pendingViewerVolume = volume;
	_viewerVolumeSaveTimer.start();
}

void AppController::saveViewerVolume()
{
	_viewerVolumeSaveTimer.stop();
	if (!_pendingViewerVolume.has_value() || _settings == nullptr)
	{
		return;
	}
	_settings->setValue(QStringLiteral("viewer/volume"), *_pendingViewerVolume);
	_pendingViewerVolume.reset();
	_settings->sync();
}

QString AppController::favouritesDatabasePath() const
{
	return _catalog->favouritesPath();
}

QString AppController::primaryPiconDirectory() const
{
	return _primaryPiconStore->directoryPath();
}

QString AppController::secondaryPiconDirectory() const
{
	return _secondaryPiconStore->directoryPath();
}

int AppController::primaryPiconCount() const
{
	return !_channelEditor.primaryPiconImports
		? _primaryPiconCount
		: _channelEditor.primaryPiconImports->size();
}

int AppController::primaryAssignedPiconCount() const
{
	return _resolvedPrimaryPicons.size();
}

int AppController::secondaryPiconCount() const
{
	return !_channelEditor.secondaryPiconImports
		? _secondaryPiconCount
		: _channelEditor.secondaryPiconImports->size();
}

int AppController::secondaryAssignedPiconCount() const
{
	return _resolvedSecondaryPicons.size();
}

int AppController::selectedSatellitePosition() const
{
	return _selectedSatellitePosition;
}

QString AppController::transponderSortColumn() const
{
	return _transponderSortColumn;
}

bool AppController::transponderSortAscending() const
{
	return _transponderSortAscending;
}

QAbstractItemModel *AppController::channelListModel() const
{
	return _channelListModel;
}

QAbstractItemModel *AppController::viewerChannelListModel() const
{
	return _viewerChannelListModel;
}

QAbstractItemModel *AppController::favouritesListModel() const
{
	return _favouritesListModel;
}

BouquetEditor *AppController::bouquetEditor() const
{
	return _bouquetEditor.get();
}

QVariantList AppController::bouquets() const
{
	return _bouquets;
}

QVariantList AppController::bouquetMenuEntries() const
{
	return _bouquetMenuEntries;
}

void AppController::setBouquetFilter(int bouquetIndex, const QString& filterText)
{
	if (bouquetIndex >= 0 && bouquetIndex < _bouquetListModels.size())
	{
		_bouquetListModels[bouquetIndex]->setFilterText(filterText);
	}
}

QStringList AppController::availableBouquetChannelIds(const QString& bouquetId) const
{
	for (const auto& bouquet : _catalog->bouquets())
	{
		if (!bouquetId.isEmpty() && bouquet.id == bouquetId)
		{
			QStringList channels;
			for (const auto& identity : bouquet.channels)
			{
				if (_catalog->contains(identity))
				{
					channels.push_back(identity);
				}
			}
			return channels;
		}
	}
	return availableFavouriteChannelIds();
}

QVariantList AppController::favouriteMenuEntries() const
{
	return _favouriteMenuEntries;
}

void AppController::updateFavouriteMenuEntries()
{
	const auto& picons = resolvedPicons(channelListPiconSet());
	const auto menuEntries = [this, &picons](const QStringList& identities)
	{
		QVariantList entries;
		entries.reserve(identities.size());
		for (const auto& identity : identities)
		{
			const auto favouriteChannel = channel(identity);
			if (!favouriteChannel.has_value())
			{
				continue;
			}
			entries.push_back(QVariantMap {
				{QStringLiteral("channelIdentity"), identity},
				{QStringLiteral("name"), favouriteChannel->name},
				{QStringLiteral("picon"), picons.value(identity)},
				{QStringLiteral("active"), identity == _activeChannelIdentity}
			});
		}
		return entries;
	};
	auto entries = menuEntries(availableFavouriteChannelIds());
	QVariantList bouquetEntries;
	for (const auto& bouquet : _catalog->bouquets())
	{
		bouquetEntries.push_back(QVariantMap {
			{QStringLiteral("id"), bouquet.id},
			{QStringLiteral("displayName"), BouquetEditor::displayName(bouquet)},
			{QStringLiteral("icon"), BouquetEditor::iconUrl(_dataDirectory, bouquet.icon)},
			{QStringLiteral("symbol"), BouquetEditor::iconSymbol(bouquet.icon)},
			{QStringLiteral("entries"), menuEntries(availableBouquetChannelIds(bouquet.id))}
		});
	}
	if (_favouriteMenuEntries == entries && _bouquetMenuEntries == bouquetEntries)
	{
		return;
	}
	_favouriteMenuEntries = std::move(entries);
	_bouquetMenuEntries = std::move(bouquetEntries);
	emit favouriteMenuEntriesChanged();
}

bool AppController::favouritesEditorHasPendingChanges() const
{
	return _bouquetEditor->hasPendingChanges();
}

QString AppController::activeChannelIdentity() const
{
	return _activeChannelIdentity;
}

QString AppController::activeChannelName() const
{
	return _activeChannelName;
}

int AppController::activeChannelNumber() const
{
	const auto index = availableFavouriteChannelIds().indexOf(
		_activeChannelIdentity);
	return index >= 0 ? index + 1 : 0;
}

QStringList AppController::availableFavouriteChannelIds() const
{
	return _catalog->availableFavourites();
}

QVariantMap AppController::currentProgramme() const
{
	return programme(_activeChannelIdentity, false);
}

QVariantMap AppController::nextProgramme() const
{
	return programme(_activeChannelIdentity, true);
}

QVariantMap AppController::programme(
	const QString& channelIdentity,
	bool next) const
{
	if (_epgCache == nullptr || channelIdentity.isEmpty())
	{
		return {};
	}
	const auto now = QDateTime::currentDateTimeUtc();
	const auto events = _epgCache->events(
		channelIdentity,
		now.addSecs(-24 * 60 * 60),
		now.addDays(8));
	const EpgEvent *currentEvent = nullptr;
	for (const auto& event : events)
	{
		if (event.startTime <= now && event.endTime > now
			&& (currentEvent == nullptr
				|| event.startTime > currentEvent->startTime))
		{
			currentEvent = &event;
		}
	}

	const EpgEvent *selectedEvent = currentEvent;
	if (next)
	{
		selectedEvent = nullptr;
		for (const auto& event : events)
		{
			const auto followsCurrent = currentEvent != nullptr
				? event.startTime > currentEvent->startTime
				: event.startTime >= now;
			if (followsCurrent
				&& (selectedEvent == nullptr
					|| event.startTime < selectedEvent->startTime))
			{
				selectedEvent = &event;
			}
		}
	}
	if (selectedEvent == nullptr)
	{
		return {};
	}
	return programmeMap(*selectedEvent);
}

bool AppController::channelListHasPendingChanges() const
{
	return _channelListHasPendingChanges;
}

bool AppController::piconImportActive() const
{
	return _piconImportActive;
}

QString AppController::channelDatabasePath() const
{
	return _dataDirectory + QStringLiteral("/lamedb");
}

int AppController::tunerConfigurationRevision() const
{
	return _tunerConfigurationRevision;
}

std::optional<ChannelEntry> AppController::channel(const QString& identity) const
{
	return _catalog->channel(identity);
}

void AppController::setAppliedChannelEntries(QVector<ChannelEntry> entries)
{
	_catalog->setChannels(std::move(entries));
}

void AppController::updateChannelStreams(
	const QString& identity,
	QVector<ChannelStream> streams)
{
	if (!automaticallyUpdateChannelMetadata())
	{
		return;
	}
	if (_channelListEditing && _channelListHasPendingChanges)
	{
		return;
	}
	if (!_channelListModel->updateStreams(identity, std::move(streams)))
	{
		return;
	}
	if (!saveChannels(_channelListModel->entries()))
	{
		setStatus(tr("Unable to cache stream information for %1").arg(_activeChannelName));
	}
	else
	{
		setAppliedChannelEntries(_channelListModel->entries());
	}
	rebuildAudioPreferenceCatalogue();
	rebuildSecondaryChannelModels();
}

void AppController::updateChannelMetadata(
	const QString& identity,
	const opentv::ProgramInformation& program)
{
	if (program.streams.empty() || (_channelListEditing && _channelListHasPendingChanges))
	{
		return;
	}
	const auto existing = channel(identity);
	if (!existing.has_value())
	{
		return;
	}
	// A stream channel's PIDs are its scan and always follow the stream; its
	// name, like a tuner channel's metadata, only with the setting and a
	// name in the stream.
	const auto updateNames = automaticallyUpdateChannelMetadata() && !program.serviceName.empty();
	if (!updateNames && !isStreamChannel(*existing))
	{
		return;
	}

	auto updated = *existing;
	applyProgramInformation(updated, program, updateNames);

	if (!_channelListModel->updateEntry(identity, std::move(updated)))
	{
		return;
	}
	if (!saveChannels(_channelListModel->entries()))
	{
		_channelListModel->updateEntry(identity, *existing);
		rebuildSecondaryChannelModels();
		setStatus(tr("Unable to update metadata for %1").arg(_activeChannelName));
		return;
	}
	setAppliedChannelEntries(_channelListModel->entries());
	const auto refreshed = channel(identity);
	if (refreshed.has_value()
		&& identity == _activeChannelIdentity
		&& _activeChannelName != refreshed->name)
	{
		_activeChannelName = refreshed->name;
		emit activeChannelChanged();
	}
	rebuildAudioPreferenceCatalogue();
	rebuildSecondaryChannelModels();
	refreshPiconsInBackground();
}

void AppController::cacheEpgEvents(
	const QString& sourceChannelIdentity,
	const std::vector<opentv::EpgEventInformation>& events)
{
	if (_epgCache == nullptr || events.empty())
	{
		return;
	}
	const auto sourceChannel = channel(sourceChannelIdentity);
	if (!sourceChannel.has_value())
	{
		return;
	}

	QHash<quint64, QStringList> identitiesByService;
	QHash<int, QStringList> tunedTransportIdentitiesByService;
	for (qsizetype index = 0; index < _catalog->channels().size(); ++index)
	{
		const auto& entry = _catalog->channels()[index];
		if (entry.satellitePosition != sourceChannel->satellitePosition)
		{
			continue;
		}
		const auto key =
			(static_cast<quint64>(entry.originalNetworkId) << 32U)
			| (static_cast<quint64>(entry.transportStreamId) << 16U)
			| static_cast<quint64>(entry.serviceId);
		const auto& identity = _catalog->identityAt(index);
		identitiesByService[key].push_back(identity);
		if (entry.frequencyKhz == sourceChannel->frequencyKhz
			&& entry.symbolRate == sourceChannel->symbolRate
			&& entry.polarization == sourceChannel->polarization
			&& entry.system == sourceChannel->system
			&& entry.modulation == sourceChannel->modulation)
		{
			tunedTransportIdentitiesByService[entry.serviceId].push_back(identity);
		}
	}

	QVector<EpgEvent> cacheEvents;
	auto activeChannelUpdated = false;
	QStringList updatedChannelIdentities;
	for (const auto& event : events)
	{
		const auto key =
			(static_cast<quint64>(event.originalNetworkId) << 32U)
			| (static_cast<quint64>(event.transportStreamId) << 16U)
			| static_cast<quint64>(event.serviceId);
		const auto actualTransportTable = event.tableId == 0x4e
			|| (event.tableId >= 0x50 && event.tableId <= 0x5f);
		const auto identities = actualTransportTable
			? tunedTransportIdentitiesByService.value(event.serviceId)
			: identitiesByService.value(key);
		for (const auto& identity : identities)
		{
			const auto startTime = QDateTime::fromSecsSinceEpoch(
				event.startTimeUtcSeconds,
				QTimeZone::UTC);
			cacheEvents.push_back({
				identity,
				event.eventId,
				startTime,
				startTime.addSecs(event.durationSeconds),
				QString::fromStdString(event.title),
				QString::fromStdString(event.subtitle),
				QString::fromStdString(event.description)
			});
			activeChannelUpdated = activeChannelUpdated
				|| identity == _activeChannelIdentity;
			if (!updatedChannelIdentities.contains(identity))
			{
				updatedChannelIdentities.push_back(identity);
			}
		}
	}
	if (!cacheEvents.isEmpty() && _epgCache->store(cacheEvents))
	{
		emit programmeGuideUpdated(updatedChannelIdentities);
		if (activeChannelUpdated)
		{
			emit programmeGuideChanged();
		}
	}
}

QString AppController::channelAudioOverride(const QString& identity) const
{
	return (_channelListEditing
		? _channelEditor.originalAudioOverrides
		: _catalog->audioOverrides()).value(identity);
}

bool AppController::rememberChannelAudioOverride(
	const QString& identity,
	const QString& audioTrack)
{
	if (_channelListEditing && _channelListHasPendingChanges)
	{
		setStatus(tr(
			"Apply or discard pending Channel Editor changes before remembering audio"));
		return false;
	}
	const auto previousOverrides = _catalog->audioOverrides();
	if (audioTrack.isEmpty())
	{
		_catalog->audioOverrides().remove(identity);
	}
	else
	{
		_catalog->audioOverrides().insert(identity, audioTrack);
	}
	if (!saveChannelPreferences())
	{
		_catalog->audioOverrides() = previousOverrides;
		return false;
	}
	if (_channelListEditing)
	{
		_channelEditor.originalAudioOverrides = _catalog->audioOverrides();
	}
	rebuildSecondaryChannelModels();
	setStatus(audioTrack.isEmpty()
		? tr("Automatic audio selection remembered for this channel")
		: tr("Audio-track override remembered for this channel"));
	return true;
}

std::optional<SubtitlePreference> AppController::channelSubtitlePreference(
	const QString& identity) const
{
	if (!rememberSubtitleChoices())
	{
		return std::nullopt;
	}
	const auto& preferences = _channelListEditing
		? _channelEditor.originalSubtitlePreferences
		: _catalog->subtitlePreferences();
	const auto preference = preferences.constFind(identity);
	return preference == preferences.cend()
		? std::nullopt
		: std::optional<SubtitlePreference> {preference.value()};
}

bool AppController::rememberChannelSubtitlePreference(
	const QString& identity,
	std::optional<SubtitlePreference> preference)
{
	if (!rememberSubtitleChoices())
	{
		return true;
	}
	if (identity.isEmpty()
		|| (preference
			&& preference->format != QStringLiteral("off")
			&& preference->format != QStringLiteral("dvb")
			&& preference->format != QStringLiteral("teletext")))
	{
		return false;
	}
	if (_channelListEditing && _channelListHasPendingChanges)
	{
		setStatus(tr(
			"Apply or discard pending Channel Editor changes before remembering subtitles"));
		return false;
	}
	const auto previousPreferences = _catalog->subtitlePreferences();
	if (preference)
	{
		_catalog->subtitlePreferences().insert(identity, std::move(*preference));
	}
	else
	{
		_catalog->subtitlePreferences().remove(identity);
	}
	if (!saveChannelPreferences())
	{
		_catalog->subtitlePreferences() = previousPreferences;
		return false;
	}
	if (_channelListEditing)
	{
		_channelEditor.originalSubtitlePreferences =
			_catalog->subtitlePreferences();
	}
	emit subtitleSelectionSettingsChanged();
	setStatus(preference
		? tr("Subtitle choice remembered for this channel")
		: tr("Default subtitle selection restored for this channel"));
	return true;
}

QUrl AppController::licenseDirectory() const
{
	const QDir directory(QCoreApplication::applicationDirPath()
		+ QStringLiteral("/../share/doc/opentvviewer"));
	return directory.exists() ? QUrl::fromLocalFile(directory.canonicalPath()) : QUrl {};
}

QVariantList AppController::licenseDocuments() const
{
	QVariantList documents;
	const auto appendDocument = [&documents](const QString& title, const QString& path)
	{
		QFile file(path);
		if (file.open(QIODevice::ReadOnly))
		{
			documents.append(QVariantMap {
				{QStringLiteral("title"), title},
				{QStringLiteral("text"), QString::fromUtf8(file.readAll())}
			});
		}
	};
	appendDocument(tr("Third-party notices"), QStringLiteral(":/notices/THIRD_PARTY_NOTICES.md"));
	appendDocument(tr("OpenTVViewer — GNU GPL v3"), QStringLiteral(":/notices/LICENSE"));
	appendDocument(tr("libplacebo copyright"), QStringLiteral(":/notices/licenses/libplacebo/copyright"));
	appendDocument(tr("GNU LGPL v2.1"), QStringLiteral(":/notices/licenses/libplacebo/LGPL-2.1.txt"));
	const auto directory = licenseDirectory();
	if (!directory.isEmpty())
	{
		appendDocument(tr("Bundled AppImage packages"),
			directory.toLocalFile() + QStringLiteral("/ThirdPartyPackages.txt"));
	}
	return documents;
}

void AppController::refreshAdapters()
{
	_adapters.clear();

#ifdef OPENTV_HAS_LINUX_DVB
	const auto frontends = opentv::LinuxDvbDiscovery::discover();
	qCInfo(dvbLog) << "Discovered" << frontends.size() << "DVB frontends";
	QHash<QString, int> descriptionCounts;
	for (const auto& frontend : frontends)
	{
		auto description = compactTunerDescription(
			QString::fromStdString(frontend.description));
		if (description.isEmpty())
		{
			description = tr("DVB frontend");
		}
		++descriptionCounts[description];
	}
	for (const auto& frontend : frontends)
	{
		const auto locator = QStringLiteral("%1:%2")
			.arg(frontend.adapter)
			.arg(frontend.frontend);
		const auto description = QString::fromStdString(frontend.description);
		QStringList deliverySystems;
		for (const auto& system : frontend.deliverySystems)
		{
			deliverySystems.push_back(QString::fromStdString(system));
		}
		// Frontends whose capabilities could not be read are assumed to be
		// satellite tuners, as before capabilities were checked.
		const auto satellite = deliverySystems.isEmpty()
			|| deliverySystems.contains(QStringLiteral("DVB-S"))
			|| deliverySystems.contains(QStringLiteral("DVB-S2"));
		auto displayName = compactTunerDescription(description);
		if (displayName.isEmpty())
		{
			displayName = tr("DVB frontend");
		}
		if (descriptionCounts.value(displayName) > 1)
		{
			displayName = QStringLiteral("%1 [%2]")
				.arg(displayName, locator);
		}
		_adapters.push_back(QVariantMap {
			{"name", locator},
			{"description", description},
			{"displayName", displayName},
			{"path", QString::fromStdString(frontend.frontendDevicePath.string())},
			{"accessible", frontend.isAccessible},
			{"deliverySystems", deliverySystems},
			{"satellite", satellite}
		});
		qCDebug(dvbLog).noquote()
			<< "Frontend" << locator << displayName
			<< (frontend.isAccessible ? "is accessible at" : "is unavailable at")
			<< QString::fromStdString(frontend.frontendDevicePath.string());
	}
#endif

	QStringList frontendPaths;
	for (const auto& adapter : std::as_const(_adapters))
	{
		frontendPaths.push_back(adapter.toMap().value(QStringLiteral("path")).toString());
	}
	_tunerSettings->setFrontends(std::move(frontendPaths));
	emit adaptersChanged();
	setStatus(tr("%1 tuner frontend(s) discovered").arg(_adapters.size()));
}

QVariantMap AppController::previewSatellites(const QString& path)
{
	QVariantList satellites;
	const auto valid = loadSatellites(path, false, &satellites);
	const QUrl url {path.trimmed()};
	return {
		{QStringLiteral("valid"), valid},
		{QStringLiteral("satellites"), satellites},
		{QStringLiteral("path"),
			url.isLocalFile() ? url.toLocalFile() : path.trimmed()}
	};
}

bool AppController::applySatelliteImport(const QString& path)
{
	return path.trimmed().isEmpty()
		|| loadSatellites(path, true);
}

bool AppController::loadSatellites(
	const QString& path,
	bool storeCopy,
	QVariantList *preview)
{
	const QUrl url {path.trimmed()};
	const auto localPath = url.isLocalFile() ? url.toLocalFile() : path.trimmed();
	QFile file(localPath);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		qCWarning(storageLog).noquote()
			<< "Unable to open satellite database" << localPath << ':'
			<< file.errorString();
		setStatus(tr("Unable to open %1: %2").arg(path, file.errorString()));
		return false;
	}

	const auto contents = file.readAll();
	file.close();
	auto database = SatelliteDatabaseParser::parse(contents);
	if (!database.valid())
	{
		qCWarning(storageLog).noquote()
			<< "Invalid satellite database" << localPath << "at line"
			<< database.errorLine << ':' << database.error;
		setStatus(tr("Invalid satellites.xml at line %1: %2")
			.arg(database.errorLine)
			.arg(database.error));
		return false;
	}

	if (preview != nullptr)
	{
		*preview = database.satellites;
		setStatus(tr("Loaded a preview of %1 satellite position(s) from %2")
			.arg(database.satellites.size())
			.arg(localPath));
		return true;
	}

	const auto storedPath = satelliteDatabasePath();
	if (storeCopy)
	{
		QSaveFile storedFile(storedPath);
		if (!storedFile.open(QIODevice::WriteOnly)
			|| storedFile.write(contents) != contents.size()
			|| !storedFile.commit())
		{
			qCWarning(storageLog).noquote()
				<< "Unable to store satellite database at" << storedPath << ':'
				<< storedFile.errorString();
			setStatus(tr("Imported XML but could not save %1: %2").arg(storedPath, storedFile.errorString()));
			return false;
		}
	}

	_satellites = std::move(database.satellites);
	_transpondersByPosition = std::move(database.transpondersByPosition);
	emit satellitesChanged();
	if (!_satellites.isEmpty())
	{
		selectSatellite(_satellites.front().toMap().value(QStringLiteral("position")).toInt());
	}
	if (!_channelListModel->entries().isEmpty() && QFileInfo::exists(channelDatabasePath()))
	{
		loadChannels();
	}
	setStatus(storeCopy
		? tr("Imported %1 satellite position(s); replaced %2").arg(_satellites.size()).arg(storedPath)
		: tr("Loaded %1 satellite position(s) from %2").arg(_satellites.size()).arg(storedPath));
	qCInfo(storageLog).noquote()
		<< (storeCopy ? "Imported" : "Loaded") << _satellites.size()
		<< "satellite positions from" << localPath;
	return true;
}

bool AppController::tunerEnabled(int tunerIndex) const
{
	return _tunerSettings->enabled(tunerIndex);
}

QVariantList AppController::enabledTuners() const
{
	QVariantList tuners;
	for (int index = 0; index < _adapters.size(); ++index)
	{
		auto tuner = _adapters[index].toMap();
		if (!tunerEnabled(index) || !tuner.value(QStringLiteral("satellite")).toBool())
		{
			continue;
		}
		tuner[QStringLiteral("tunerIndex")] = index;
		tuners.push_back(tuner);
	}
	return tuners;
}

bool AppController::applyTunerSettings(
	const QVariantMap& tunerStates,
	const QVariantMap& diseqcPorts,
	const QVariantMap& scanInputs,
	const QVariantMap& tunerOptions)
{
	const auto error = _tunerSettings->apply(tunerStates, diseqcPorts, scanInputs, tunerOptions);
	if (!error.isEmpty())
	{
		setStatus(error);
		return false;
	}
	if (!tunerStates.isEmpty()
		|| !diseqcPorts.isEmpty()
		|| !scanInputs.isEmpty()
		|| !tunerOptions.isEmpty())
	{
		++_tunerConfigurationRevision;
		emit tunerConfigurationChanged();
	}
	setStatus(tr("Settings applied"));
	return true;
}

QString AppController::satelliteDiseqcPort(int tunerIndex, int position) const
{
	return _tunerSettings->satellitePort(tunerIndex, position);
}

bool AppController::satelliteScanInputEnabled(
	int tunerIndex,
	int position,
	const QString& input) const
{
	return _tunerSettings->scanInputEnabled(tunerIndex, position, input);
}

QVariant AppController::tunerOption(int tunerIndex, const QString& name) const
{
	return _tunerSettings->option(tunerIndex, name);
}

int AppController::defaultUserBandFrequency(int userBand) const
{
	return TunerSettings::defaultUserBandFrequency(userBand);
}

int AppController::userBandCount(const QString& distribution) const
{
	return TunerSettings::userBandCount(distribution);
}

QStringList AppController::satelliteInputs(const QString& distribution) const
{
	return TunerSettings::satelliteInputs(distribution);
}

QString AppController::satelliteInputName(const QString& port, const QString& distribution) const
{
	return TunerSettings::satelliteInputName(port, distribution);
}

std::optional<opentv::SatelliteRouting> AppController::satelliteRouting(
	int tunerIndex,
	int position) const
{
	if (!_adapters.value(tunerIndex).toMap().value(QStringLiteral("satellite")).toBool())
	{
		return std::nullopt;
	}
	return _tunerSettings->routing(tunerIndex, position);
}

QString AppController::tunerCableGroup(int tunerIndex) const
{
	return _tunerSettings->cableGroup(tunerIndex);
}

QVariantList AppController::satellitesForTuner(int tunerIndex) const
{
	QVariantList configuredSatellites;
	const auto setupTuner = _tunerSettings->setupTuner(tunerIndex);
	for (const auto& satelliteValue : _satellites)
	{
		auto satellite = satelliteValue.toMap();
		const auto position = satellite.value(QStringLiteral("position")).toInt();
		if (!satelliteRouting(tunerIndex, position))
		{
			continue;
		}
		satellite[QStringLiteral("diseqcPort")] = satelliteDiseqcPort(setupTuner, position);
		configuredSatellites.push_back(satellite);
	}
	return configuredSatellites;
}

QVariantList AppController::transpondersForSatellite(int position) const
{
	QVariantList transponders;
	const auto sourceTransponders = _transpondersByPosition.value(position);
	for (int sourceIndex = 0; sourceIndex < sourceTransponders.size(); ++sourceIndex)
	{
		auto transponder = sourceTransponders[sourceIndex].toMap();
		transponder[QStringLiteral("sourceIndex")] = sourceIndex;
		transponders.push_back(transponder);
	}
	std::stable_sort(
		transponders.begin(),
		transponders.end(),
		[](const QVariant& leftValue, const QVariant& rightValue)
		{
			const auto left = leftValue.toMap();
			const auto right = rightValue.toMap();
			const auto leftFrequency = left.value(QStringLiteral("frequencyKhz")).toUInt();
			const auto rightFrequency = right.value(QStringLiteral("frequencyKhz")).toUInt();
			if (leftFrequency != rightFrequency)
			{
				return leftFrequency < rightFrequency;
			}
			const auto leftPolarization = left.value(QStringLiteral("polarization")).toInt();
			const auto rightPolarization = right.value(QStringLiteral("polarization")).toInt();
			if (leftPolarization != rightPolarization)
			{
				return leftPolarization < rightPolarization;
			}
			return left.value(QStringLiteral("symbolRate")).toUInt()
				< right.value(QStringLiteral("symbolRate")).toUInt();
		});
	return transponders;
}

bool AppController::transponderScanEnabled(
	int tunerIndex,
	int satellitePosition,
	const QVariantMap& transponder) const
{
	return _tunerSettings->transponderScanEnabled(
		tunerIndex,
		satellitePosition,
		transponder.value(QStringLiteral("frequencyKhz")).toUInt(),
		transponder.value(QStringLiteral("polarization")).toInt());
}

QVariantList AppController::transpondersForTunerSatellite(
	int tunerIndex,
	int position) const
{
	QVariantList transponders;
	const auto sourceTransponders = _transpondersByPosition.value(position);
	for (int sourceIndex = 0;
		sourceIndex < sourceTransponders.size();
		++sourceIndex)
	{
		auto transponder = sourceTransponders[sourceIndex].toMap();
		if (!transponderScanEnabled(tunerIndex, position, transponder))
		{
			continue;
		}
		transponder[QStringLiteral("sourceIndex")] = sourceIndex;
		transponders.push_back(transponder);
	}
	return transponders;
}

void AppController::selectSatellite(int position)
{
	const auto positionChanged = _selectedSatellitePosition != position;
	_selectedSatellitePosition = position;
	_transponders = _transpondersByPosition.value(position);
	applyTransponderSort();
	if (positionChanged)
	{
		emit selectedSatelliteChanged();
	}
	emit transpondersChanged();
	setStatus(tr("%1 transponder(s) loaded for orbital position %2").arg(_transponders.size()).arg(position));
}

void AppController::setChannelFilter(const QString& filterText)
{
	_channelListModel->setFilterText(filterText);
}

void AppController::setViewerChannelFilter(const QString& filterText)
{
	_viewerChannelListModel->setFilterText(filterText);
}

void AppController::setFavouritesFilter(const QString& filterText)
{
	_favouritesListModel->setFilterText(filterText);
}

QVariantMap AppController::uiPaletteFor(
	const QString& colorScheme,
	const QString& accentColor,
	const QString& separatorStyle) const
{
	return UiAppearance::paletteMap(UiAppearance::palette(
		colorScheme,
		accentColor,
		separatorStyle));
}

void AppController::applyStoredUiAppearance()
{
	auto *application = qobject_cast<QGuiApplication *>(
		QCoreApplication::instance());
	if (application == nullptr)
	{
		return;
	}
	application->setPalette(UiAppearance::palette(
		uiColorScheme(),
		uiAccentColor(),
		uiSeparatorStyle()));
}

bool AppController::applyUiAppearanceSettings(
	const QString& colorScheme,
	const QString& accentColor,
	const QString& density,
	bool alternatingRows,
	const QString& separatorStyle)
{
	static const QSet<QString> supportedColorSchemes {
		QStringLiteral("system"),
		QStringLiteral("light"),
		QStringLiteral("dark"),
		QStringLiteral("oled")
	};
	static const QSet<QString> supportedDensities {
		QStringLiteral("compact"),
		QStringLiteral("standard")
	};
	static const QSet<QString> supportedSeparatorStyles {
		QStringLiteral("none"),
		QStringLiteral("subtle"),
		QStringLiteral("strong")
	};
	const QColor parsedAccent {accentColor};
	if (!supportedColorSchemes.contains(colorScheme)
		|| (accentColor != QStringLiteral("system")
			&& !parsedAccent.isValid())
		|| !supportedDensities.contains(density)
		|| !supportedSeparatorStyles.contains(separatorStyle))
	{
		setStatus(tr("Unable to apply invalid appearance settings"));
		return false;
	}
	const auto normalizedAccent = accentColor == QStringLiteral("system")
		? accentColor
		: parsedAccent.name(QColor::HexRgb);
	if (uiColorScheme() == colorScheme
		&& uiAccentColor() == normalizedAccent
		&& uiDensity() == density
		&& uiAlternatingRows() == alternatingRows
		&& uiSeparatorStyle() == separatorStyle)
	{
		return true;
	}
	_settings->setValue(
		QStringLiteral("interface/colorScheme"),
		colorScheme);
	_settings->setValue(
		QStringLiteral("interface/accentColor"),
		normalizedAccent);
	_settings->setValue(
		QStringLiteral("interface/density"),
		density);
	_settings->setValue(
		QStringLiteral("interface/alternatingRows"),
		alternatingRows);
	_settings->setValue(
		QStringLiteral("interface/separatorStyle"),
		separatorStyle);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save appearance settings"));
		return false;
	}
	applyStoredUiAppearance();
	emit settingsChanged();
	setStatus(tr("Appearance settings applied"));
	return true;
}

bool AppController::applyLocalizationSettings(const QString& language)
{
	if (!LocalizationManager::supportsLanguage(language))
	{
		setStatus(tr("Unable to apply an unsupported interface language"));
		return false;
	}
	if (uiLanguage() == language)
	{
		return true;
	}
	if (!LocalizationManager::languageAvailable(language))
	{
		setStatus(tr("Unable to load translations for %1").arg(language));
		return false;
	}
	_settings->setValue(QStringLiteral("interface/language"), language);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save the interface language"));
		return false;
	}
	emit languageChangeRequested(language);
	emit settingsChanged();
	setStatus(tr("Interface language applied"));
	return true;
}

bool AppController::applyViewerMenuSettings(
	const QStringList& topMenuSections,
	bool contextMenuEnabled,
	const QStringList& contextMenuSections)
{
	const auto normalizedTopSections = normalizedViewerMenuSections(
		topMenuSections);
	const auto normalizedContextSections = normalizedViewerMenuSections(
		contextMenuSections);
	if (normalizedTopSections.size() != topMenuSections.size()
		|| normalizedContextSections.size() != contextMenuSections.size())
	{
		setStatus(tr("Unable to apply invalid viewer menu settings"));
		return false;
	}
	if (viewerTopMenuSections() == normalizedTopSections
		&& viewerContextMenuEnabled() == contextMenuEnabled
		&& viewerContextMenuSections() == normalizedContextSections)
	{
		return true;
	}
	_settings->setValue(
		QStringLiteral("viewer/topMenuSections"),
		normalizedTopSections);
	_settings->setValue(
		QStringLiteral("viewer/contextMenuEnabled"),
		contextMenuEnabled);
	_settings->setValue(
		QStringLiteral("viewer/contextMenuSections"),
		normalizedContextSections);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save viewer menu settings"));
		return false;
	}
	emit settingsChanged();
	setStatus(tr("Viewer menu settings applied"));
	return true;
}

bool AppController::applyViewerSettings(
	const QString& favouritesSearchMode,
	const QString& playbackBackend,
	const QString& hardwareDecodingMode,
	const QString& hardwareDecoderDevice,
	bool rememberLastChannel,
	const QString& qtPlatformMode,
	bool automaticallyUpdateChannelMetadata,
	const QStringList& audioPreferenceOrder)
{
	static const QSet<QString> supportedModes {
		QStringLiteral("always"),
		QStringLiteral("hidden"),
		QStringLiteral("scrollbar")
	};
	if (!supportedModes.contains(favouritesSearchMode))
	{
		setStatus(tr("Unable to apply an invalid favourites search setting"));
		return false;
	}
	static const QSet<QString> supportedBackends {
		QStringLiteral("gstreamer"),
		QStringLiteral("ffmpeg")
	};
	if (!supportedBackends.contains(playbackBackend))
	{
		setStatus(tr("Unable to apply an invalid playback backend"));
		return false;
	}
	static const QSet<QString> supportedHardwareDecodingModes {
		QStringLiteral("automatic"),
		QStringLiteral("software")
	};
	if (!supportedHardwareDecodingModes.contains(hardwareDecodingMode))
	{
		setStatus(tr("Unable to apply an invalid hardware decoding mode"));
		return false;
	}
	const auto selectedHardwareDecoder = ::hardwareDecoderDevice(
		_hardwareDecoderDevices,
		hardwareDecoderDevice);
	if (hardwareDecoderDevice != QStringLiteral("automatic")
		&& !selectedHardwareDecoder.has_value()
		&& hardwareDecoderDevice != this->hardwareDecoderDevice())
	{
		setStatus(tr("Unable to apply an unavailable hardware decoder"));
		return false;
	}
	static const QSet<QString> supportedQtPlatformModes {
		QStringLiteral("automatic"),
		QStringLiteral("wayland"),
		QStringLiteral("xwayland")
	};
	if (!supportedQtPlatformModes.contains(qtPlatformMode))
	{
		setStatus(tr("Unable to apply an invalid display backend"));
		return false;
	}
	QSet<QString> seenPreferences;
	for (const auto& preference : audioPreferenceOrder)
	{
		if ((preference != QStringLiteral("fallback:any")
				&& !preference.startsWith(QStringLiteral("language:"))
				&& !preference.startsWith(QStringLiteral("codec:")))
			|| preference.endsWith(QLatin1Char {':'})
			|| seenPreferences.contains(preference))
		{
			setStatus(tr("Unable to apply an invalid audio preference order"));
			return false;
		}
		seenPreferences.insert(preference);
	}

	const auto favouritesChanged =
		this->favouritesSearchMode() != favouritesSearchMode;
	const auto backendChanged = this->playbackBackend() != playbackBackend;
	const auto hardwareDecodingChanged =
		this->hardwareDecodingMode() != hardwareDecodingMode;
	const auto hardwareDecoderDeviceChanged =
		this->hardwareDecoderDevice() != hardwareDecoderDevice;
	const auto rememberLastChannelChanged =
		this->rememberLastChannel() != rememberLastChannel;
	const auto qtPlatformModeChanged =
		this->qtPlatformMode() != qtPlatformMode;
	const auto metadataChanged =
		this->automaticallyUpdateChannelMetadata()
			!= automaticallyUpdateChannelMetadata;
	const auto preferenceOrderChanged =
		_audioPreferenceOrder != audioPreferenceOrder;
	if (favouritesChanged)
	{
		_settings->setValue(
			QStringLiteral("viewer/favouritesSearchMode"),
			favouritesSearchMode);
	}
	if (backendChanged)
	{
		_settings->setValue(
			QStringLiteral("viewer/playbackBackend"),
			playbackBackend);
	}
	if (hardwareDecodingChanged)
	{
		_settings->setValue(
			QStringLiteral("viewer/hardwareDecodingMode"),
			hardwareDecodingMode);
	}
	if (hardwareDecoderDeviceChanged)
	{
		_settings->setValue(
			QStringLiteral("viewer/hardwareDecoderDevice"),
			hardwareDecoderDevice);
	}
	if (rememberLastChannelChanged)
	{
		_settings->setValue(
			QStringLiteral("viewer/rememberLastChannel"),
			rememberLastChannel);
		if (rememberLastChannel && !_activeChannelIdentity.isEmpty())
		{
			_epgCache->rememberChannel(_activeChannelIdentity);
			_settings->setValue(
				QStringLiteral("viewer/lastChannelIdentity"),
				_activeChannelIdentity);
		}
		else if (!rememberLastChannel)
		{
			_epgCache->rememberChannel({});
			_settings->remove(QStringLiteral("viewer/lastChannelIdentity"));
		}
	}
	if (qtPlatformModeChanged)
	{
		_settings->setValue(
			QStringLiteral("interface/qtPlatformMode"),
			qtPlatformMode);
	}
	if (metadataChanged)
	{
		_settings->setValue(
			QStringLiteral("viewer/automaticallyUpdateChannelMetadata"),
			automaticallyUpdateChannelMetadata);
	}
	if (preferenceOrderChanged)
	{
		_settings->setValue(
			QStringLiteral("viewer/audioPreferenceOrder"),
			audioPreferenceOrder);
	}
	if (!favouritesChanged
		&& !backendChanged
		&& !hardwareDecodingChanged
		&& !hardwareDecoderDeviceChanged
		&& !rememberLastChannelChanged
		&& !qtPlatformModeChanged
		&& !metadataChanged
		&& !preferenceOrderChanged)
	{
		return true;
	}
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save viewer settings"));
		return false;
	}
	if (preferenceOrderChanged)
	{
		_audioPreferenceOrder = audioPreferenceOrder;
		rebuildAudioPreferenceCatalogue();
		rebuildSecondaryChannelModels();
	}
	if (backendChanged || hardwareDecodingChanged || hardwareDecoderDeviceChanged)
	{
		emit playbackConfigurationChanged();
	}
	emit settingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

bool AppController::applyVideotextSettings(const QString& displayMode)
{
	if (displayMode != QStringLiteral("osd")
		&& displayMode != QStringLiteral("window"))
	{
		setStatus(tr("Unable to apply an invalid videotext display mode"));
		return false;
	}
	if (videotextDisplayMode() == displayMode)
	{
		return true;
	}
	_settings->setValue(
		QStringLiteral("viewer/videotextDisplayMode"),
		displayMode);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save videotext settings"));
		return false;
	}
	emit settingsChanged();
	setStatus(tr("Videotext settings applied"));
	return true;
}

bool AppController::applyTimeshiftSettings(
	bool enabled,
	const QString& storageMode,
	const QString& storagePath,
	int memoryReserveMiB,
	int maximumMemorySizeMiB,
	int maximumFileSizeMiB,
	int diskReserveMiB)
{
	const auto memorySizeMiB = systemMemorySizeMiB();
	if (storageMode != QStringLiteral("memory")
		&& storageMode != QStringLiteral("file"))
	{
		setStatus(tr("Unable to apply an invalid timeshift storage mode"));
		return false;
	}
	const auto cleanStoragePath = QDir::cleanPath(storagePath.trimmed());
	if (cleanStoragePath.isEmpty()
		|| memoryReserveMiB < 256
		|| memoryReserveMiB > memorySizeMiB - 256
		|| maximumMemorySizeMiB < 256
		|| maximumMemorySizeMiB > memorySizeMiB - memoryReserveMiB
		|| maximumFileSizeMiB < 256
		|| maximumFileSizeMiB > 1048576
		|| diskReserveMiB < 256
		|| diskReserveMiB > 1048576)
	{
		setStatus(tr("Unable to apply invalid timeshift limits"));
		return false;
	}
	if (storageMode == QStringLiteral("file"))
	{
		QDir storageDirectory {cleanStoragePath};
		if (!storageDirectory.exists()
			&& !storageDirectory.mkpath(QStringLiteral(".")))
		{
			setStatus(tr("Unable to create the timeshift storage directory"));
			return false;
		}
	}

	const auto changed = timeshiftEnabled() != enabled
		|| timeshiftStorageMode() != storageMode
		|| timeshiftStoragePath() != cleanStoragePath
		|| timeshiftMemoryReserveMiB() != memoryReserveMiB
		|| timeshiftMaximumMemorySizeMiB() != maximumMemorySizeMiB
		|| timeshiftMaximumFileSizeMiB() != maximumFileSizeMiB
		|| timeshiftDiskReserveMiB() != diskReserveMiB;
	if (!changed)
	{
		return true;
	}
	_settings->setValue(QStringLiteral("viewer/timeshiftEnabled"), enabled);
	_settings->setValue(
		QStringLiteral("viewer/timeshiftStorageMode"),
		storageMode);
	_settings->setValue(
		QStringLiteral("viewer/timeshiftStoragePath"),
		cleanStoragePath);
	_settings->setValue(
		QStringLiteral("viewer/timeshiftMemoryReserveMiB"),
		memoryReserveMiB);
	_settings->setValue(
		QStringLiteral("viewer/timeshiftMaximumMemorySizeMiB"),
		maximumMemorySizeMiB);
	_settings->setValue(
		QStringLiteral("viewer/timeshiftMaximumFileSizeMiB"),
		maximumFileSizeMiB);
	_settings->setValue(
		QStringLiteral("viewer/timeshiftDiskReserveMiB"),
		diskReserveMiB);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save timeshift settings"));
		return false;
	}
	emit playbackConfigurationChanged();
	emit settingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

bool AppController::applyRecordingSettings(
	const QString& directory,
	bool writeMetadata,
	const QString& format)
{
	if (format != QStringLiteral("ts") && format != QStringLiteral("mkv"))
	{
		setStatus(tr("Unable to apply an invalid recording format"));
		return false;
	}
	const auto cleanDirectory = QDir::cleanPath(directory.trimmed());
	if (cleanDirectory.isEmpty() || QDir::isRelativePath(cleanDirectory))
	{
		setStatus(tr("Unable to apply an invalid recordings folder"));
		return false;
	}
	if (recordingDirectory() == cleanDirectory
		&& recordingWriteMetadata() == writeMetadata
		&& recordingFormat() == format)
	{
		return true;
	}
	_settings->setValue(QStringLiteral("recording/format"), format);
	_settings->setValue(QStringLiteral("recording/directory"), cleanDirectory);
	_settings->setValue(QStringLiteral("recording/writeMetadata"), writeMetadata);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save recording settings"));
		return false;
	}
	emit settingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

bool AppController::applySubtitleSettings(
	const QString& fontFamily,
	int textSize,
	bool scaleWithVideo,
	const QString& textColor,
	int textOpacity,
	const QString& backgroundColor,
	int backgroundOpacity,
	int backgroundPadding,
	int lineSpacing,
	bool separateLineBackgrounds,
	int height,
	int dvbSize,
	bool overrideDvbPosition,
	bool overrideDvbColors)
{
	const auto cleanFontFamily = fontFamily.trimmed();
	const QColor parsedTextColor {textColor};
	const QColor parsedBackgroundColor {backgroundColor};
	if ((!cleanFontFamily.isEmpty()
			&& !isSuitableSubtitleFontFamily(cleanFontFamily))
		|| textSize < 12
		|| textSize > 128
		|| !parsedTextColor.isValid()
		|| textOpacity < 0
		|| textOpacity > 100
		|| !parsedBackgroundColor.isValid()
		|| backgroundOpacity < 0
		|| backgroundOpacity > 100
		|| backgroundPadding < 0
		|| backgroundPadding > 24
		|| lineSpacing < -10
		|| lineSpacing > 24
		|| height < 0
		|| height > 100
		|| dvbSize < 50
		|| dvbSize > 400)
	{
		setStatus(tr("Unable to apply invalid subtitle settings"));
		return false;
	}
	const auto normalizedTextColor = parsedTextColor.name(QColor::HexRgb);
	const auto normalizedBackgroundColor =
		parsedBackgroundColor.name(QColor::HexRgb);
	if (subtitleFontFamily() == cleanFontFamily
		&& subtitleTextSize() == textSize
		&& subtitleScaleWithVideo() == scaleWithVideo
		&& subtitleTextColor() == normalizedTextColor
		&& subtitleTextOpacity() == textOpacity
		&& subtitleBackgroundColor() == normalizedBackgroundColor
		&& subtitleBackgroundOpacity() == backgroundOpacity
		&& subtitleBackgroundPadding() == backgroundPadding
		&& subtitleLineSpacing() == lineSpacing
		&& subtitleSeparateLineBackgrounds() == separateLineBackgrounds
		&& subtitleHeight() == height
		&& subtitleDvbSize() == dvbSize
		&& subtitleOverrideDvbPosition() == overrideDvbPosition
		&& subtitleOverrideDvbColors() == overrideDvbColors)
	{
		return true;
	}
	_settings->setValue(
		QStringLiteral("viewer/subtitleFontFamily"),
		cleanFontFamily);
	_settings->setValue(
		QStringLiteral("viewer/subtitleTextSizePixels"),
		textSize);
	_settings->setValue(
		QStringLiteral("viewer/subtitleScaleWithVideo"),
		scaleWithVideo);
	_settings->setValue(
		QStringLiteral("viewer/subtitleTextColor"),
		normalizedTextColor);
	_settings->setValue(
		QStringLiteral("viewer/subtitleTextOpacity"),
		textOpacity);
	_settings->setValue(
		QStringLiteral("viewer/subtitleBackgroundColor"),
		normalizedBackgroundColor);
	_settings->setValue(
		QStringLiteral("viewer/subtitleBackgroundOpacity"),
		backgroundOpacity);
	_settings->setValue(
		QStringLiteral("viewer/subtitleBackgroundPadding"),
		backgroundPadding);
	_settings->setValue(
		QStringLiteral("viewer/subtitleLineSpacing"),
		lineSpacing);
	_settings->setValue(
		QStringLiteral("viewer/subtitleSeparateLineBackgrounds"),
		separateLineBackgrounds);
	_settings->setValue(
		QStringLiteral("viewer/subtitleHeightPercent"),
		height);
	_settings->setValue(
		QStringLiteral("viewer/subtitleDvbSizePercent"),
		dvbSize);
	_settings->setValue(
		QStringLiteral("viewer/subtitleOverrideDvbPosition"),
		overrideDvbPosition);
	_settings->setValue(
		QStringLiteral("viewer/subtitleOverrideDvbColors"),
		overrideDvbColors);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save subtitle settings"));
		return false;
	}
	emit subtitleStyleChanged();
	emit settingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

bool AppController::applySubtitleSelectionSettings(
	const QString& defaultMode,
	bool rememberChoices,
	const QStringList& removedChannelIds)
{
	if (defaultMode != QStringLiteral("off")
		&& defaultMode != QStringLiteral("preferDvb")
		&& defaultMode != QStringLiteral("preferTeletext"))
	{
		setStatus(tr("Unable to apply invalid subtitle selection settings"));
		return false;
	}
	const auto previousDefaultMode = subtitleDefaultMode();
	const auto previousRememberChoices = rememberSubtitleChoices();
	const auto previousPreferences = _catalog->subtitlePreferences();
	for (const auto& identity : removedChannelIds)
	{
		_catalog->subtitlePreferences().remove(identity);
	}
	const auto preferencesChanged =
		_catalog->subtitlePreferences() != previousPreferences;
	const auto selectionSettingsChanged = previousDefaultMode != defaultMode
		|| previousRememberChoices != rememberChoices;
	if (!preferencesChanged && !selectionSettingsChanged)
	{
		return true;
	}
	_settings->setValue(
		QStringLiteral("viewer/subtitleDefaultMode"),
		defaultMode);
	_settings->setValue(
		QStringLiteral("viewer/rememberSubtitleChoices"),
		rememberChoices);
	_settings->sync();
	if (_settings->status() != QSettings::NoError
		|| (preferencesChanged && !saveChannelPreferences()))
	{
		_catalog->subtitlePreferences() = previousPreferences;
		_settings->setValue(
			QStringLiteral("viewer/subtitleDefaultMode"),
			previousDefaultMode);
		_settings->setValue(
			QStringLiteral("viewer/rememberSubtitleChoices"),
			previousRememberChoices);
		_settings->sync();
		setStatus(tr("Unable to save subtitle selection settings"));
		return false;
	}
	if (_channelListEditing)
	{
		_channelEditor.originalSubtitlePreferences =
			_catalog->subtitlePreferences();
	}
	emit settingsChanged();
	emit subtitleSelectionSettingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

QString AppController::localPathFromUrl(const QUrl& url) const
{
	return url.isLocalFile()
		? url.toLocalFile()
		: QString {};
}

bool AppController::applyProgrammeOverlaySettings(
	const QString& color,
	const QString& backgroundColor,
	int textOpacity,
	int opacity,
	int width,
	int size,
	bool scaleWithVideo,
	bool looping,
	int numberBase)
{
	const QColor parsedColor {color};
	const QColor parsedBackgroundColor {backgroundColor};
	if (!parsedColor.isValid()
		|| !parsedBackgroundColor.isValid()
		|| textOpacity < 0
		|| textOpacity > 100
		|| opacity < 0
		|| opacity > 95
		|| width < 50
		|| width > 100
		|| size < 75
		|| size > 200
		|| (numberBase != 0 && numberBase != 1))
	{
		setStatus(tr("Unable to apply invalid programme overlay settings"));
		return false;
	}
	const auto normalizedColor = parsedColor.name(QColor::HexRgb);
	const auto normalizedBackgroundColor =
		parsedBackgroundColor.name(QColor::HexRgb);
	if (programmeOverlayColor() == normalizedColor
		&& programmeOverlayBackgroundColor() == normalizedBackgroundColor
		&& programmeOverlayTextOpacity() == textOpacity
		&& programmeOverlayOpacity() == opacity
		&& programmeOverlayWidth() == width
		&& programmeOverlaySize() == size
		&& programmeOverlayScaleWithVideo() == scaleWithVideo
		&& programmeOverlayLooping() == looping
		&& programmeOverlayNumberBase() == numberBase)
	{
		return true;
	}
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayColor"),
		normalizedColor);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayBackgroundColor"),
		normalizedBackgroundColor);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayTextOpacity"),
		textOpacity);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayOpacity"),
		opacity);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayWidth"),
		width);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlaySize"),
		size);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayScaleWithVideo"),
		scaleWithVideo);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayLooping"),
		looping);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayNumberBase"),
		numberBase);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save programme overlay settings"));
		return false;
	}
	emit settingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

bool AppController::applyPiconDisplaySettings(
	const QString& channelListSet,
	const QString& programmeOverlaySet)
{
	static const QSet<QString> supportedSets {
		QStringLiteral("primary"),
		QStringLiteral("secondary"),
		QStringLiteral("none")
	};
	if (!supportedSets.contains(channelListSet)
		|| !supportedSets.contains(programmeOverlaySet))
	{
		setStatus(tr("Unable to apply an invalid picon selection"));
		return false;
	}
	const auto channelListChanged = channelListPiconSet() != channelListSet;
	const auto programmeOverlayChanged =
		programmeOverlayPiconSet() != programmeOverlaySet;
	if (!channelListChanged && !programmeOverlayChanged)
	{
		return true;
	}
	_settings->setValue(
		QStringLiteral("viewer/channelListPiconSet"),
		channelListSet);
	_settings->setValue(
		QStringLiteral("viewer/programmeOverlayPiconSet"),
		programmeOverlaySet);
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save picon display settings"));
		return false;
	}
	if (channelListChanged)
	{
		updateChannelModelPicons();
	}
	emit settingsChanged();
	emit piconsChanged();
	setStatus(tr("Picon display settings applied"));
	return true;
}

QVariantMap AppController::adjacentFavourite(
	const QString& identity,
	int offset,
	const QString& bouquetId) const
{
	const auto stepChannelIds = availableBouquetChannelIds(bouquetId);
	if (stepChannelIds.isEmpty() && offset != 0)
	{
		return {};
	}

	auto targetIdentity = identity;
	if (offset != 0)
	{
		const auto count = stepChannelIds.size();
		auto stepIndex = stepChannelIds.indexOf(identity);
		if (stepIndex < 0)
		{
			stepIndex = offset < 0 ? count : -1;
		}
		const auto requestedIndex = stepIndex + offset;
		if (!programmeOverlayLooping()
			&& (requestedIndex < 0 || requestedIndex >= count))
		{
			return {};
		}
		targetIdentity = stepChannelIds[((requestedIndex % count) + count) % count];
	}
	// Channels keep their Favourites number in every bouquet.
	const auto targetIndex = availableFavouriteChannelIds().indexOf(targetIdentity);

	const auto entry = channel(targetIdentity);
	if (!entry.has_value())
	{
		return {};
	}
	return {
		{QStringLiteral("channelIdentity"), targetIdentity},
		{QStringLiteral("channelName"), entry->name},
		{QStringLiteral("picon"),
			resolvedPicons(programmeOverlayPiconSet()).value(targetIdentity)},
		{QStringLiteral("channelNumber"), targetIndex >= 0
			? targetIndex + programmeOverlayNumberBase()
			: -1},
		{QStringLiteral("currentProgramme"), programme(targetIdentity, false)},
		{QStringLiteral("nextProgramme"), programme(targetIdentity, true)}
	};
}

QVariantList AppController::upcomingProgrammes(
	const QString& channelIdentity,
	int hours) const
{
	QVariantList result;
	if (_epgCache == nullptr || channelIdentity.isEmpty())
	{
		return result;
	}

	const auto now = QDateTime::currentDateTimeUtc();
	const auto until = now.addSecs(std::clamp(hours, 1, 24) * 60 * 60);
	const auto events = _epgCache->events(channelIdentity, now, until);
	result.reserve(events.size());
	for (const auto& event : events)
	{
		if (event.startTime >= now)
		{
			result.push_back(programmeMap(event));
		}
	}
	return result;
}

QVariantList AppController::programmesBetween(
	const QString& channelIdentity,
	const QDateTime& from,
	const QDateTime& until) const
{
	QVariantList result;
	if (_epgCache == nullptr || channelIdentity.isEmpty()
		|| !from.isValid() || !until.isValid() || until <= from)
	{
		return result;
	}
	for (const auto& event : _epgCache->events(channelIdentity, from, until))
	{
		result.push_back(programmeMap(event));
	}
	return result;
}

bool AppController::applyConditionalAccessSettings(
	bool requestedDvbApiEnabled,
	const QString& requestedDvbApiHost,
	int requestedDvbApiPort,
	bool requestedOscamAutoStartEnabled,
	bool dvbApiDisclaimerAccepted,
	bool oscamAutoStartDisclaimerAccepted,
	const QString& executable)
{
	const auto normalizedHost = requestedDvbApiHost.trimmed();
	const auto normalizedExecutable = executable.trimmed();
	if (requestedDvbApiEnabled
		&& !dvbApiEnabled()
		&& !dvbApiDisclaimerAccepted)
	{
		setStatus(tr(
			"You must accept responsibility before enabling DVBAPI descrambling"));
		return false;
	}
	if (requestedOscamAutoStartEnabled
		&& !oscamAutoStartEnabled()
		&& !oscamAutoStartDisclaimerAccepted)
	{
		setStatus(tr(
			"You must accept responsibility before enabling OSCam automatic startup"));
		return false;
	}
	if (requestedDvbApiEnabled && normalizedHost.isEmpty())
	{
		setStatus(tr("Enter the DVBAPI server address"));
		return false;
	}
	if (requestedDvbApiEnabled
		&& (requestedDvbApiPort < 1 || requestedDvbApiPort > 65535))
	{
		setStatus(tr("Enter a DVBAPI port between 1 and 65535"));
		return false;
	}
	if (requestedOscamAutoStartEnabled && normalizedExecutable.isEmpty())
	{
		setStatus(tr("Enter the OSCam executable name or path"));
		return false;
	}

	const auto dvbApiEnabledChanged =
		dvbApiEnabled() != requestedDvbApiEnabled;
	const auto hostChanged = dvbApiHost() != normalizedHost;
	const auto portChanged = dvbApiPort() != requestedDvbApiPort;
	const auto autoStartChanged =
		oscamAutoStartEnabled() != requestedOscamAutoStartEnabled;
	const auto executableChanged = oscamExecutable() != normalizedExecutable;
	const auto legacySettingPresent =
		_settings->contains(QStringLiteral("oscam/enabled"));
	if (!dvbApiEnabledChanged
		&& !hostChanged
		&& !portChanged
		&& !autoStartChanged
		&& !executableChanged
		&& !legacySettingPresent)
	{
		return true;
	}

	_settings->setValue(
		QStringLiteral("dvbapi/enabled"),
		requestedDvbApiEnabled);
	_settings->setValue(QStringLiteral("dvbapi/host"), normalizedHost);
	_settings->setValue(QStringLiteral("dvbapi/port"), requestedDvbApiPort);
	_settings->setValue(
		QStringLiteral("oscam/autoStartEnabled"),
		requestedOscamAutoStartEnabled);
	_settings->setValue(
		QStringLiteral("oscam/executable"),
		normalizedExecutable);
	_settings->remove(QStringLiteral("oscam/enabled"));
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save OSCam settings"));
		return false;
	}
	emit settingsChanged();
	emit conditionalAccessSettingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

bool AppController::oscamConfigurationExists() const
{
	const auto directory = oscamConfigDirectory();
	return QFileInfo::exists(directory + QStringLiteral("/oscam.conf"))
		|| QFileInfo::exists(directory + QStringLiteral("/oscam.user"))
		|| QFileInfo::exists(directory + QStringLiteral("/oscam.server"))
		|| QFileInfo::exists(directory + QStringLiteral("/oscam.dvbapi"));
}

bool AppController::initializeOscamConfiguration(bool overwriteExisting)
{
	if (oscamConfigurationExists() && !overwriteExisting)
	{
		setStatus(tr(
			"OSCam configuration files already exist; confirm before overwriting them"));
		return false;
	}
	if (!writeOscamConfiguration(overwriteExisting))
	{
		setStatus(tr("Unable to initialize the OSCam configuration"));
		return false;
	}
	emit oscamConfigurationChanged();
	setStatus(tr("OSCam example configuration initialized"));
	return true;
}

void AppController::openOscamWebInterface()
{
	if (!QDesktopServices::openUrl(QUrl {oscamWebInterfaceUrl()}))
	{
		setStatus(tr("Unable to open the OSCam Web Interface"));
	}
}

bool AppController::applyLoggingSettings(
	const QVariantMap& configuredLevels,
	bool terminalOutputEnabled)
{
	if (!isValidLoggingLevelSelection(configuredLevels))
	{
		setStatus(tr("Unable to apply an invalid logging configuration"));
		return false;
	}
	const auto normalizedLevels = normalizedLoggingLevels(configuredLevels);
	const auto legacySettingPresent = _settings->contains(
		QStringLiteral("logging/enabledCategories"));
	if (!legacySettingPresent
		&& loggingLevels() == normalizedLevels
		&& terminalLoggingEnabled() == terminalOutputEnabled)
	{
		applyLoggingLevelSelection(normalizedLevels);
		setTerminalLoggingEnabled(terminalOutputEnabled);
		return true;
	}
	if (normalizedLevels.isEmpty())
	{
		_settings->remove(QStringLiteral("logging/categoryLevels"));
	}
	else
	{
		_settings->setValue(
			QStringLiteral("logging/categoryLevels"),
			normalizedLevels);
	}
	_settings->remove(QStringLiteral("logging/enabledCategories"));
	if (terminalOutputEnabled)
	{
		_settings->setValue(
			QStringLiteral("logging/terminalOutputEnabled"), true);
	}
	else
	{
		_settings->remove(QStringLiteral("logging/terminalOutputEnabled"));
	}
	_settings->sync();
	if (_settings->status() != QSettings::NoError)
	{
		setStatus(tr("Unable to save logging settings"));
		return false;
	}
	applyLoggingLevelSelection(normalizedLevels);
	setTerminalLoggingEnabled(terminalOutputEnabled);
	emit settingsChanged();
	setStatus(tr("Settings applied"));
	return true;
}

QVariantMap AppController::audioPreferenceEntry(const QString& key) const
{
	for (const auto& value : _audioPreferenceEntries)
	{
		const auto entry = value.toMap();
		if (entry.value(QStringLiteral("key")).toString() == key)
		{
			return entry;
		}
	}
	return {
		{QStringLiteral("key"), key},
		{QStringLiteral("label"), audioPreferenceLabel(key)},
		{QStringLiteral("category"), audioPreferenceCategory(key)},
		{QStringLiteral("channelCount"), 0},
		{QStringLiteral("favouriteChannelCount"), 0},
		{QStringLiteral("catalogueChannelCount"), 0},
		{QStringLiteral("catalogueFavouriteChannelCount"), 0},
		{QStringLiteral("available"), false}
	};
}

bool AppController::writeOscamConfiguration(bool overwriteExisting)
{
	const auto directory = oscamConfigDirectory();
	if (oscamConfigurationExists() && !overwriteExisting)
	{
		return false;
	}
	if (!QDir {}.mkpath(directory)
		|| !QDir {}.mkpath(directory + QStringLiteral("/runtime")))
	{
		return false;
	}

	const auto configuration = QStringLiteral(
		"[global]\n"
		"logfile                       = %1/oscam.log\n"
		"clienttimeout                 = 5000\n"
		"waitforcards                  = 0\n"
		"\n"
		"[webif]\n"
		"httpport                      = %2\n"
		"serverip                      = 127.0.0.1\n"
		"httpallowed                   = 127.0.0.1\n"
		"httprefresh                   = 10\n"
		"\n"
		"[dvbapi]\n"
		"enabled                       = 1\n"
		"au                            = 1\n"
		"pmt_mode                      = 4\n"
		"listen_port                   = %3\n"
		"serverip                      = 127.0.0.1\n"
		"user                          = opentv\n"
		"boxtype                       = pc-nodmx\n"
		"extended_cw_api               = 1\n")
			.arg(directory)
			.arg(OscamWebInterfacePort)
			.arg(dvbApiPort())
			.toUtf8();
	const QByteArray userConfiguration {
		"[account]\n"
		"user                          = opentv\n"
		"group                         = 1\n"
		"au                            = 1\n"
	};
	const QByteArray readerConfiguration {
		"# Disabled example network reader. Replace every example value before enabling it.\n"
		"[reader]\n"
		"label                         = example_reader\n"
		"description                   = Disabled example reader\n"
		"enable                        = 0\n"
		"protocol                      = cs378x\n"
		"device                        = 192.0.2.1,23501\n"
		"user                          = example\n"
		"password                      = example\n"
		"group                         = 1\n"
	};
	const QByteArray priorityConfiguration {
		"# Optional DVBAPI priorities configured by the user.\n"
	};

	return writeConfigurationFile(
			directory + QStringLiteral("/oscam.conf"),
			configuration)
		&& writeConfigurationFile(
			directory + QStringLiteral("/oscam.user"),
			userConfiguration)
		&& writeConfigurationFile(
			directory + QStringLiteral("/oscam.server"),
			readerConfiguration)
		&& writeConfigurationFile(
			directory + QStringLiteral("/oscam.dvbapi"),
			priorityConfiguration);
}

void AppController::beginChannelListEdit()
{
	if (_channelListEditing)
	{
		return;
	}
	_channelEditor.start(_catalog->audioOverrides(), _catalog->subtitlePreferences(),
		_resolvedPrimaryPicons, _resolvedSecondaryPicons);
	++_piconResolutionRevision;
	_channelListEditing = true;
	_channelListHasPendingChanges = false;
	emit channelListPendingChangesChanged();
}

bool AppController::stagedFavourite(const QString& identity) const
{
	if (_channelEditor.favouriteAdditions.value(DefaultBouquetId).contains(identity))
	{
		return true;
	}
	return _catalog->favourites().contains(identity)
		&& !_channelEditor.favouriteRemovals.value(DefaultBouquetId).contains(identity);
}

bool AppController::setChannelFavourite(int visibleRow, bool favourite)
{
	if (_piconImportActive)
	{
		setStatus(tr("Wait for the picon import to finish"));
		return false;
	}
	const auto identity = _channelListModel->identityForVisibleRow(visibleRow);
	if (identity.isEmpty())
	{
		setStatus(tr("Select a valid channel"));
		return false;
	}
	beginChannelListEdit();
	if (stagedFavourite(identity) == favourite)
	{
		return true;
	}
	auto& additions = _channelEditor.favouriteAdditions[DefaultBouquetId];
	auto& removals = _channelEditor.favouriteRemovals[DefaultBouquetId];
	additions.removeAll(identity);
	removals.remove(identity);
	if (favourite != _catalog->favourites().contains(identity))
	{
		if (favourite)
		{
			additions.push_back(identity);
		}
		else
		{
			removals.insert(identity);
		}
	}
	updateChannelListPendingChanges();
	updateChannelEditorFavouriteIdentities();
	return true;
}

bool AppController::setChannelAudioOverride(
	int visibleRow,
	const QString& audioTrack)
{
	if (!_channelListEditing)
	{
		beginChannelListEdit();
	}
	const auto identity = _channelListModel->identityForVisibleRow(visibleRow);
	if (identity.isEmpty())
	{
		setStatus(tr("Select a valid channel"));
		return false;
	}
	if (audioTrack.isEmpty())
	{
		_catalog->audioOverrides().remove(identity);
	}
	else
	{
		_catalog->audioOverrides().insert(identity, audioTrack);
	}
	updateChannelListPendingChanges();
	rebuildSecondaryChannelModels();
	setStatus(tr("Audio preference changed; press Apply to save"));
	return true;
}

PiconStore *AppController::piconStore(const QString& piconSet) const
{
	if (piconSet == QStringLiteral("primary"))
	{
		return _primaryPiconStore.get();
	}
	if (piconSet == QStringLiteral("secondary"))
	{
		return _secondaryPiconStore.get();
	}
	return nullptr;
}

std::optional<QHash<QString, QString>> *AppController::stagedPiconImports(
	const QString& piconSet)
{
	if (piconSet == QStringLiteral("primary"))
	{
		return &_channelEditor.primaryPiconImports;
	}
	if (piconSet == QStringLiteral("secondary"))
	{
		return &_channelEditor.secondaryPiconImports;
	}
	return nullptr;
}

QHash<QString, QString> *AppController::stagedPiconAssignments(
	const QString& piconSet)
{
	if (piconSet == QStringLiteral("primary"))
	{
		return &_channelEditor.primaryPiconAssignments;
	}
	if (piconSet == QStringLiteral("secondary"))
	{
		return &_channelEditor.secondaryPiconAssignments;
	}
	return nullptr;
}

const QHash<QString, QUrl>& AppController::resolvedPicons(
	const QString& piconSet) const
{
	static const QHash<QString, QUrl> noPicons;
	if (piconSet == QStringLiteral("primary"))
	{
		return _resolvedPrimaryPicons;
	}
	if (piconSet == QStringLiteral("secondary"))
	{
		return _resolvedSecondaryPicons;
	}
	return noPicons;
}

bool AppController::clearPiconSet(const QString& piconSet)
{
	auto *imports = stagedPiconImports(piconSet);
	if (_piconImportActive || !imports)
	{
		return false;
	}
	if (!_channelListEditing)
	{
		beginChannelListEdit();
	}
	++_piconResolutionRevision;
	const auto primary = piconSet == QStringLiteral("primary");
	if ((primary ? _primaryPiconCount : _secondaryPiconCount) > 0)
	{
		imports->emplace();
	}
	else
	{
		imports->reset();
	}
	stagedPiconAssignments(piconSet)->clear();
	(primary ? _resolvedPrimaryPicons : _resolvedSecondaryPicons).clear();
	updateChannelListPendingChanges();
	updateChannelModelPicons();
	emit piconsChanged();
	setStatus(imports->has_value()
		? tr("Press Apply to remove the picon set")
		: tr("Pending picon changes for this set cancelled"));
	return true;
}

bool AppController::importPiconFolder(
	const QString& piconSet,
	const QUrl& url)
{
	if (_piconImportActive)
	{
		setStatus(tr("Wait for the current picon operation to finish"));
		return false;
	}
	if (!_channelListEditing)
	{
		beginChannelListEdit();
	}
	auto *store = piconStore(piconSet);
	auto *stagedImports = this->stagedPiconImports(piconSet);
	if (store == nullptr || stagedImports == nullptr)
	{
		setStatus(tr("Select a valid picon set"));
		return false;
	}
	const auto path = localPathFromUrl(url);
	++_piconResolutionRevision;
	const auto channelEntries = _channelListModel->entries();
	const auto assignments = *stagedPiconAssignments(piconSet);
	auto *watcher = new QFutureWatcher<PiconFolderStageResult>(this);
	connect(
		watcher,
		&QFutureWatcher<PiconFolderStageResult>::finished,
		this,
		[this, watcher, piconSet]()
		{
			const auto result = watcher->result();
			watcher->deleteLater();
			_piconImportActive = false;
			emit piconImportActiveChanged();
			if (!result.inspection.error.isEmpty())
			{
				setStatus(tr("Unable to inspect picon folder: %1").arg(
					result.inspection.error));
				return;
			}
			if (result.inspection.files.isEmpty())
			{
				setStatus(tr("The selected folder contains no SRP/SNP picons"));
				return;
			}

			auto *imports = stagedPiconImports(piconSet);
			if (imports == nullptr)
			{
				return;
			}
			*imports = result.inspection.files;
			if (piconSet == QStringLiteral("primary"))
			{
				_resolvedPrimaryPicons = result.resolvedPicons;
			}
			else
			{
				_resolvedSecondaryPicons = result.resolvedPicons;
			}
			updateChannelListPendingChanges();
			updateChannelModelPicons();
			emit piconsChanged();
			const auto setName = piconSet == QStringLiteral("primary")
				? tr("Primary")
				: tr("Secondary");
			auto message = tr(
				"%1: %2 picons staged, %3 assigned; press Apply to import")
				.arg(setName)
				.arg(result.inspection.files.size())
				.arg(result.resolvedPicons.size());
			if (result.inspection.ignoredFileCount > 0)
			{
				message += tr("; %1 invalid files skipped").arg(
					result.inspection.ignoredFileCount);
			}
			setStatus(std::move(message));
		});
	_piconImportActive = true;
	emit piconImportActiveChanged();
	watcher->setFuture(QtConcurrent::run(
		[store = PiconStore {store->directoryPath()},
			path,
			channelEntries,
			assignments]() mutable
		{
			PiconFolderStageResult result;
			result.inspection = store.inspectFolder(path);
			if (result.inspection.error.isEmpty()
				&& !result.inspection.files.isEmpty())
			{
				result.resolvedPicons = store.resolve(
					channelEntries,
					result.inspection.files,
					assignments);
			}
			return result;
		}));
	setStatus(tr("Inspecting the picon folder in the background…"));
	return true;
}

bool AppController::setChannelPicon(
	const QString& piconSet,
	int visibleRow,
	const QUrl& url)
{
	auto *assignments = stagedPiconAssignments(piconSet);
	if (assignments == nullptr)
	{
		setStatus(tr("Select a valid picon set"));
		return false;
	}
	if (!_channelListEditing)
	{
		beginChannelListEdit();
	}
	const auto identity = _channelListModel->identityForVisibleRow(visibleRow);
	const auto path = localPathFromUrl(url);
	QImageReader reader(path);
	if (identity.isEmpty() || path.isEmpty() || !reader.canRead())
	{
		setStatus(tr("Select a valid channel and image file"));
		return false;
	}
	assignments->insert(identity, path);
	++_piconResolutionRevision;
	if (piconSet == QStringLiteral("primary"))
	{
		_resolvedPrimaryPicons.insert(identity, QUrl::fromLocalFile(path));
	}
	else
	{
		_resolvedSecondaryPicons.insert(identity, QUrl::fromLocalFile(path));
	}
	updateChannelListPendingChanges();
	updateChannelModelPicons();
	emit piconsChanged();
	const auto setName = piconSet == QStringLiteral("primary")
		? tr("Primary")
		: tr("Secondary");
	setStatus(tr("%1 channel picon staged; press Apply to save").arg(
		setName));
	return true;
}

void AppController::updateChannelListPendingChanges()
{
	const auto pending =
		_channelListModel->entries() != _catalog->channels()
		|| _catalog->audioOverrides() != _channelEditor.originalAudioOverrides
		|| _channelEditor.hasFavouriteChanges()
		|| _channelEditor.hasPiconChanges();
	if (_channelListHasPendingChanges == pending)
	{
		return;
	}
	_channelListHasPendingChanges = pending;
	emit channelListPendingChangesChanged();
}

bool AppController::selectChannel(const QString& identity)
{
	const auto entry = std::ranges::find_if(
		_catalog->channels(),
		[&identity](const ChannelEntry& channel)
		{
			return channelIdentity(channel) == identity;
		});
	if (entry == _catalog->channels().end())
	{
		setStatus(tr("Unable to select an unavailable channel"));
		return false;
	}
	if (_activeChannelIdentity == identity)
	{
		return true;
	}

	_activeChannelIdentity = identity;
	_activeChannelName = entry->name;
	const auto now = QDateTime::currentDateTimeUtc();
	_epgCache->events(identity, now.addDays(-1), now.addDays(8));
	if (rememberLastChannel())
	{
		_epgCache->rememberChannel(identity);
	}
	emit activeChannelChanged();
	emit activeChannelNumberChanged();
	bool favouriteSelectionChanged = false;
	for (auto& value : _favouriteMenuEntries)
	{
		auto item = value.toMap();
		const auto active = item.value(QStringLiteral("channelIdentity")).toString() == identity;
		if (item.value(QStringLiteral("active")).toBool() != active)
		{
			item[QStringLiteral("active")] = active;
			value = std::move(item);
			favouriteSelectionChanged = true;
		}
	}
	if (favouriteSelectionChanged)
	{
		emit favouriteMenuEntriesChanged();
	}
	emit programmeGuideChanged();
	setStatus(tr("%1 selected").arg(entry->name));
	return true;
}

bool AppController::selectFavouriteChannelNumber(int number)
{
	const auto favouriteChannelIds = availableFavouriteChannelIds();
	const auto index = number - programmeOverlayNumberBase();
	if (index < 0 || index >= favouriteChannelIds.size())
	{
		setStatus(tr("No favourite channel has number %1").arg(number));
		return false;
	}
	return selectChannel(favouriteChannelIds[index]);
}

QString AppController::favouriteChannelName(int number) const
{
	const auto favouriteChannelIds = availableFavouriteChannelIds();
	const auto index = number - programmeOverlayNumberBase();
	if (index < 0 || index >= favouriteChannelIds.size())
	{
		return {};
	}
	const auto entry = channel(favouriteChannelIds[index]);
	return entry.has_value() ? entry->name : QString {};
}

bool AppController::selectAdjacentFavourite(int offset)
{
	if (offset == 0)
	{
		return false;
	}
	const auto favourite = adjacentFavourite(_activeChannelIdentity, offset);
	const auto identity = favourite.value(
		QStringLiteral("channelIdentity")).toString();
	return !identity.isEmpty() && selectChannel(identity);
}

bool AppController::deleteChannel(int visibleRow)
{
	if (!_channelListEditing)
	{
		beginChannelListEdit();
	}
	if (!_channelListModel->removeVisibleRow(visibleRow))
	{
		setStatus(tr("Select a valid channel to delete"));
		return false;
	}
	rebuildSecondaryChannelModels();
	updateChannelListPendingChanges();
	setStatus(tr("Channel marked for deletion; press Apply to save the change"));
	return true;
}

bool AppController::applyChannelListChanges()
{
	if (_piconImportActive)
	{
		setStatus(tr("Wait for the picon import to finish"));
		return false;
	}
	if (!_channelListEditing || !_channelListHasPendingChanges)
	{
		return true;
	}
	QSet<QString> availableChannelIds;
	for (const auto& entry : _channelListModel->entries())
	{
		availableChannelIds.insert(channelIdentity(entry));
	}
	const auto previousAudioOverrides = _channelEditor.originalAudioOverrides;
	const auto previousSubtitlePreferences =
		_channelEditor.originalSubtitlePreferences;
	const auto channelEntriesChanged =
		_channelListModel->entries() != _catalog->channels();
	const auto hadPiconChanges = _channelEditor.hasPiconChanges();
	for (auto iterator = _catalog->audioOverrides().begin();
		iterator != _catalog->audioOverrides().end();)
	{
		if (!availableChannelIds.contains(iterator.key()))
		{
			iterator = _catalog->audioOverrides().erase(iterator);
		}
		else
		{
			++iterator;
		}
	}
	for (auto iterator = _catalog->subtitlePreferences().begin();
		iterator != _catalog->subtitlePreferences().end();)
	{
		if (!availableChannelIds.contains(iterator.key()))
		{
			iterator = _catalog->subtitlePreferences().erase(iterator);
		}
		else
		{
			++iterator;
		}
	}
	if (channelEntriesChanged && !saveChannels(_channelListModel->entries()))
	{
		return false;
	}
	const auto preferencesChanged =
		_catalog->audioOverrides() != previousAudioOverrides
		|| _catalog->subtitlePreferences() != previousSubtitlePreferences;
	if (preferencesChanged && !saveChannelPreferences())
	{
		if (channelEntriesChanged)
		{
			saveChannels(_catalog->channels());
		}
		return false;
	}
	if (hadPiconChanges)
	{
		++_piconResolutionRevision;
		auto primaryFiles = _channelEditor.primaryPiconImports;
		auto secondaryFiles = _channelEditor.secondaryPiconImports;
		auto primaryAssignments = _channelEditor.primaryPiconAssignments;
		auto secondaryAssignments = _channelEditor.secondaryPiconAssignments;
		auto *watcher = new QFutureWatcher<PiconApplyResult>(this);
		connect(
			watcher,
			&QFutureWatcher<PiconApplyResult>::finished,
			this,
			[this,
				watcher,
				previousAudioOverrides,
				previousSubtitlePreferences]()
			{
				const auto result = watcher->result();
				watcher->deleteLater();
				_piconImportActive = false;
				emit piconImportActiveChanged();
				if (!result.success)
				{
					rollbackChannelListPersistence(
						previousAudioOverrides,
						previousSubtitlePreferences);
					setStatus(tr("Unable to apply picon changes: %1").arg(
						result.error));
					return;
				}
				_resolvedPrimaryPicons = result.primaryPicons;
				_resolvedSecondaryPicons = result.secondaryPicons;
				_primaryPiconCount = result.primaryFileCount;
				_secondaryPiconCount = result.secondaryFileCount;
				completeChannelListApply(
					previousAudioOverrides,
					previousSubtitlePreferences,
					true);
			});
		_piconImportActive = true;
		emit piconImportActiveChanged();
		const auto fileCount = (primaryFiles ? primaryFiles->size() : 0)
			+ (secondaryFiles ? secondaryFiles->size() : 0)
			+ primaryAssignments.size() + secondaryAssignments.size();
		const auto channelEntries = _channelListModel->entries();
		watcher->setFuture(QtConcurrent::run(
			[primaryStore = PiconStore {
					_primaryPiconStore->directoryPath()},
				secondaryStore = PiconStore {
					_secondaryPiconStore->directoryPath()},
				primaryFiles = std::move(primaryFiles),
				secondaryFiles = std::move(secondaryFiles),
				primaryAssignments = std::move(primaryAssignments),
				secondaryAssignments = std::move(secondaryAssignments),
				channelEntries]() mutable
			{
				PiconApplyResult result;
				auto applySet = [&result](
					PiconStore& store,
					std::optional<QHash<QString, QString>> files,
					const QHash<QString, QString>& assignments,
					const QVector<ChannelEntry>& entries,
					const QString& setName)
				{
					if (store.applyChannelChanges(
						entries,
						std::move(files),
						assignments,
						result.error))
					{
						return true;
					}
					result.error = QStringLiteral("%1: %2").arg(
						setName,
						result.error);
					return false;
				};
				result.success = applySet(
					primaryStore,
					primaryFiles,
					primaryAssignments,
					channelEntries,
					QStringLiteral("Primary"))
					&& applySet(
						secondaryStore,
						secondaryFiles,
						secondaryAssignments,
						channelEntries,
						QStringLiteral("Secondary"));
				if (result.success)
				{
					result.primaryPicons = primaryStore.resolve(channelEntries);
					result.secondaryPicons = secondaryStore.resolve(channelEntries);
					result.primaryFileCount = primaryStore.installedFileCount();
					result.secondaryFileCount = secondaryStore.installedFileCount();
				}
				return result;
			}));
		setStatus(fileCount == 0
			? tr("Removing picons…")
			: tr("Applying %1 picons in the background…").arg(fileCount));
		return true;
	}
	return completeChannelListApply(
		previousAudioOverrides,
		previousSubtitlePreferences,
		false);
}

bool AppController::completeChannelListApply(
	const QHash<QString, QString>& previousAudioOverrides,
	const QHash<QString, SubtitlePreference>& previousSubtitlePreferences,
	bool piconFilesChanged)
{
	const auto previousFavourites = _catalog->favourites();
	auto favourites = previousFavourites;
	for (const auto& identity : _channelEditor.favouriteRemovals.value(DefaultBouquetId))
	{
		favourites.removeAll(identity);
	}
	for (const auto& identity : _channelEditor.favouriteAdditions.value(DefaultBouquetId))
	{
		if (!favourites.contains(identity))
		{
			favourites.push_back(identity);
		}
	}
	if (favourites != previousFavourites)
	{
		_catalog->setFavourites(favourites);
		if (!saveFavourites(_channelListModel->entries()))
		{
			_catalog->setFavourites(previousFavourites);
			rollbackChannelListPersistence(
				previousAudioOverrides,
				previousSubtitlePreferences);
			return false;
		}
	}
	_bouquetEditor->mergeChannelEditorChanges(_channelEditor.favouriteAdditions, _channelEditor.favouriteRemovals);
	_channelEditor.clearFavouriteChanges();
	setAppliedChannelEntries(_channelListModel->entries());
	_channelEditor.start(_catalog->audioOverrides(), _catalog->subtitlePreferences(),
		_resolvedPrimaryPicons, _resolvedSecondaryPicons);
	rebuildAudioPreferenceCatalogue();
	rebuildSecondaryChannelModels();
	if (piconFilesChanged)
	{
		updateChannelModelPicons(true);
	}
	_channelListHasPendingChanges = false;
	emit channelListPendingChangesChanged();
	if (_catalog->audioOverrides() != previousAudioOverrides)
	{
		emit audioPreferencesChanged();
	}
	if (_catalog->subtitlePreferences() != previousSubtitlePreferences)
	{
		emit subtitleSelectionSettingsChanged();
	}
	if (piconFilesChanged)
	{
		emit piconsChanged();
	}
	setStatus(tr("Channel-list changes applied"));
	return true;
}

void AppController::rollbackChannelListPersistence(
	const QHash<QString, QString>& previousAudioOverrides,
	const QHash<QString, SubtitlePreference>& previousSubtitlePreferences)
{
	const auto stagedAudioOverrides = _catalog->audioOverrides();
	const auto stagedSubtitlePreferences = _catalog->subtitlePreferences();
	_catalog->audioOverrides() = previousAudioOverrides;
	_catalog->subtitlePreferences() = previousSubtitlePreferences;
	saveChannels(_catalog->channels());
	if (stagedAudioOverrides != previousAudioOverrides
		|| stagedSubtitlePreferences != previousSubtitlePreferences)
	{
		saveChannelPreferences();
	}
	_catalog->audioOverrides() = stagedAudioOverrides;
	_catalog->subtitlePreferences() = stagedSubtitlePreferences;
	rebuildSecondaryChannelModels();
}

void AppController::restoreChannelListChanges()
{
	if (_piconImportActive)
	{
		setStatus(tr("Wait for the picon import to finish"));
		return;
	}
	if (!_channelListEditing || !_channelListHasPendingChanges)
	{
		return;
	}
	_channelListModel->setEntries(_catalog->channels());
	_channelEditor.clearFavouriteChanges();
	_catalog->audioOverrides() = _channelEditor.originalAudioOverrides;
	_catalog->subtitlePreferences() = _channelEditor.originalSubtitlePreferences;
	const auto hadPiconChanges = _channelEditor.hasPiconChanges();
	_channelEditor.clearPiconChanges();
	_resolvedPrimaryPicons = _channelEditor.originalPrimaryPicons;
	_resolvedSecondaryPicons = _channelEditor.originalSecondaryPicons;
	++_piconResolutionRevision;
	rebuildSecondaryChannelModels();
	_channelListHasPendingChanges = false;
	emit channelListPendingChangesChanged();
	if (hadPiconChanges)
	{
		emit piconsChanged();
	}
	setStatus(tr("Channel-list changes restored"));
}

void AppController::discardChannelListChanges()
{
	if (_piconImportActive)
	{
		setStatus(tr("Wait for the picon import to finish"));
		return;
	}
	if (!_channelListEditing)
	{
		return;
	}
	const auto hadPendingChanges = _channelListHasPendingChanges;
	_channelEditor.clearFavouriteChanges();
	if (hadPendingChanges)
	{
		_channelListModel->setEntries(_catalog->channels());
		_catalog->audioOverrides() = _channelEditor.originalAudioOverrides;
		_catalog->subtitlePreferences() = _channelEditor.originalSubtitlePreferences;
		_channelEditor.clearPiconChanges();
		_resolvedPrimaryPicons = _channelEditor.originalPrimaryPicons;
		_resolvedSecondaryPicons = _channelEditor.originalSecondaryPicons;
		++_piconResolutionRevision;
		rebuildSecondaryChannelModels();
		emit piconsChanged();
	}
	_channelEditor.clear();
	_channelListEditing = false;
	_channelListHasPendingChanges = false;
	emit channelListPendingChangesChanged();
	if (hadPendingChanges)
	{
		setStatus(tr("Unapplied channel-list changes discarded"));
	}
}

QString AppController::satelliteName(int position) const
{
	for (const auto& satelliteValue : _satellites)
	{
		const auto satellite = satelliteValue.toMap();
		if (satellite.value(QStringLiteral("position")).toInt() == position)
		{
			return satellite.value(QStringLiteral("name")).toString();
		}
	}
	return tr("Orbital position %1").arg(position);
}

void AppController::loadChannels()
{
	const auto error = _catalog->loadChannels([this](int position)
		{
			return satelliteName(position);
		});
	if (!error.isEmpty())
	{
		qCWarning(storageLog).noquote() << "Unable to load channel database:" << error;
		setStatus(tr("Unable to load channel database: %1").arg(error));
	}
	// The applied channels are the model's, as the editor would apply them.
	_channelListModel->setEntries(_catalog->channels());
	setAppliedChannelEntries(_channelListModel->entries());
	qCInfo(storageLog) << "Loaded" << _catalog->channels().size() << "channels";
}

void AppController::loadFavourites()
{
	auto needsMigration = false;
	const auto error = _catalog->loadFavourites(needsMigration);
	if (!error.isEmpty())
	{
		qCWarning(storageLog).noquote() << "Unable to load favourites:" << error;
		setStatus(tr("Unable to load favourites: %1").arg(error));
		return;
	}
	if (needsMigration && (!_catalog->favourites().isEmpty() || !_catalog->bouquets().isEmpty()))
	{
		saveFavourites(_catalog->channels());
	}
	qCInfo(storageLog) << "Loaded" << _catalog->favourites().size() << "favourites";
}

void AppController::loadChannelPreferences()
{
	const auto error = _catalog->loadPreferences();
	if (!error.isEmpty())
	{
		qCWarning(storageLog).noquote() << "Unable to load channel preferences:" << error;
		setStatus(tr("Unable to load channel preferences: %1").arg(error));
		return;
	}
	qCInfo(storageLog) << "Loaded" << _catalog->audioOverrides().size()
		<< "channel audio overrides and" << _catalog->subtitlePreferences().size()
		<< "channel subtitle choices";
}

bool AppController::saveChannels(const QVector<ChannelEntry>& entries)
{
	const auto error = _catalog->saveChannels(entries);
	if (!error.isEmpty())
	{
		qCWarning(storageLog).noquote() << "Unable to save channel database:" << error;
		_channelSearch->setStatus(tr("Unable to save channel database: %1").arg(error));
		setStatus(tr("Unable to save channel database: %1").arg(error));
		return false;
	}
	qCInfo(storageLog) << "Saved" << entries.size() << "channels";
	return true;
}

bool AppController::saveFavourites(const QVector<ChannelEntry>& entries)
{
	const auto error = _catalog->saveFavourites(entries);
	if (!error.isEmpty())
	{
		qCWarning(storageLog).noquote() << "Unable to save favourites:" << error;
		setStatus(tr("Unable to save favourites: %1").arg(error));
		return false;
	}
	qCInfo(storageLog) << "Saved" << _catalog->favourites().size() << "favourites";
	return true;
}

bool AppController::saveChannelPreferences()
{
	const auto error = _catalog->savePreferences();
	if (!error.isEmpty())
	{
		qCWarning(storageLog).noquote() << "Unable to save channel preferences:" << error;
		setStatus(tr("Unable to save channel preferences: %1").arg(error));
		return false;
	}
	qCInfo(storageLog) << "Saved" << _catalog->audioOverrides().size()
		<< "channel audio overrides and" << _catalog->subtitlePreferences().size()
		<< "channel subtitle choices";
	return true;
}

void AppController::rebuildAudioPreferenceCatalogue()
{
	QHash<QString, QSet<QString>> channelIdsByPreference;
	QHash<QString, QSet<QString>> favouriteChannelIdsByPreference;
	const QSet<QString> favouriteChannelIds {
		_catalog->favourites().cbegin(),
		_catalog->favourites().cend()
	};
	auto catalogueFavouriteChannelCount = 0;
	for (const auto& entry : _channelListModel->entries())
	{
		const auto identity = channelIdentity(entry);
		if (favouriteChannelIds.contains(identity))
		{
			++catalogueFavouriteChannelCount;
		}
		for (const auto& stream : entry.streams)
		{
			if (stream.kind.compare(
				QStringLiteral("audio"),
				Qt::CaseInsensitive) == 0)
			{
				channelIdsByPreference[QStringLiteral("fallback:any")].insert(
					identity);
				if (favouriteChannelIds.contains(identity))
				{
					favouriteChannelIdsByPreference[
						QStringLiteral("fallback:any")].insert(identity);
				}
			}
			for (const auto& key : audioPreferenceKeys(stream))
			{
				channelIdsByPreference[key].insert(identity);
				if (favouriteChannelIds.contains(identity))
				{
					favouriteChannelIdsByPreference[key].insert(identity);
				}
			}
		}
	}

	auto order = _audioPreferenceOrder;
	if (order.isEmpty())
	{
		order = _settings->value(
			QStringLiteral("viewer/audioPreferenceOrder")).toStringList();
	}
	if (order.isEmpty())
	{
		order.push_back(QStringLiteral("fallback:any"));
	}
	QStringList normalizedOrder;
	QSet<QString> seenKeys;
	for (const auto& key : order)
	{
		if (!key.isEmpty() && !seenKeys.contains(key))
		{
			seenKeys.insert(key);
			normalizedOrder.push_back(key);
		}
	}
	auto discoveredKeys = channelIdsByPreference.keys();
	std::sort(
		discoveredKeys.begin(),
		discoveredKeys.end(),
		[](const QString& left, const QString& right)
		{
			const auto categoryComparison = QString::localeAwareCompare(
				audioPreferenceCategory(left),
				audioPreferenceCategory(right));
			return categoryComparison == 0
				? QString::localeAwareCompare(
					audioPreferenceLabel(left),
					audioPreferenceLabel(right)) < 0
				: categoryComparison < 0;
		});
	for (const auto& key : discoveredKeys)
	{
		if (!seenKeys.contains(key))
		{
			seenKeys.insert(key);
			normalizedOrder.push_back(key);
		}
	}
	if (!seenKeys.contains(QStringLiteral("fallback:any")))
	{
		normalizedOrder.push_back(QStringLiteral("fallback:any"));
	}

	QVariantList entries;
	entries.reserve(normalizedOrder.size());
	for (const auto& key : normalizedOrder)
	{
		const auto channelCount = channelIdsByPreference.value(key).size();
		const auto favouriteChannelCount =
			favouriteChannelIdsByPreference.value(key).size();
		entries.push_back(QVariantMap {
			{QStringLiteral("key"), key},
			{QStringLiteral("label"), audioPreferenceLabel(key)},
			{QStringLiteral("category"), audioPreferenceCategory(key)},
			{QStringLiteral("channelCount"), channelCount},
			{QStringLiteral("favouriteChannelCount"), favouriteChannelCount},
			{QStringLiteral("catalogueChannelCount"),
				_channelListModel->entries().size()},
			{QStringLiteral("catalogueFavouriteChannelCount"),
				catalogueFavouriteChannelCount},
			{QStringLiteral("available"), channelCount > 0}
		});
	}
	const auto changed =
		_audioPreferenceOrder != normalizedOrder
		|| _audioPreferenceEntries != entries;
	_audioPreferenceOrder = std::move(normalizedOrder);
	_audioPreferenceEntries = std::move(entries);
	if (changed)
	{
		emit audioPreferencesChanged();
	}
}

void AppController::updateChannelEditorFavouriteIdentities()
{
	QSet<QString> identities;
	for (const auto& identity : _catalog->favourites())
	{
		if (stagedFavourite(identity))
		{
			identities.insert(identity);
		}
	}
	for (const auto& identity : _channelEditor.favouriteAdditions.value(DefaultBouquetId))
	{
		identities.insert(identity);
	}
	_channelListModel->setFavouriteIdentities(identities);
}

void AppController::rebuildSecondaryChannelModels()
{
	const auto favourites = availableFavouriteChannelIds();
	updateChannelEditorFavouriteIdentities();
	_channelListModel->setAudioSelection(
		_audioPreferenceOrder,
		_catalog->audioOverrides());

	const auto& channelEntries = _catalog->channels();
	_viewerChannelListModel->setEntries(channelEntries);
	_viewerChannelListModel->setFavouriteOrder(favourites);
	_viewerChannelListModel->setAudioSelection(
		_audioPreferenceOrder,
		_catalog->audioOverrides());

	QVector<ChannelEntry> favouriteEntries;
	favouriteEntries.reserve(favourites.size());
	for (const auto& identity : favourites)
	{
		if (const auto entry = _catalog->channel(identity))
		{
			favouriteEntries.push_back(*entry);
		}
	}
	_favouritesListModel->setEntries(favouriteEntries);
	_favouritesListModel->setFavouriteOrder(favourites);
	_favouritesListModel->setAudioSelection(
		_audioPreferenceOrder,
		_catalog->audioOverrides());
	rebuildBouquetModels();
	_bouquetEditor->rebuildModel();
	updateChannelModelPicons();
	emit activeChannelNumberChanged();
	updateFavouriteMenuEntries();
}

void AppController::rebuildBouquetModels()
{
	const auto& bouquets = _catalog->bouquets();
	const auto favourites = availableFavouriteChannelIds();
	while (_bouquetListModels.size() < bouquets.size())
	{
		auto *model = new ChannelListModel(this);
		model->setSortingEnabled(false);
		_bouquetListModels.push_back(model);
	}
	QVariantList descriptions;
	for (int index = 0; index < bouquets.size(); ++index)
	{
		auto *model = _bouquetListModels[index];
		QVector<ChannelEntry> entries;
		for (const auto& identity : bouquets[index].channels)
		{
			if (const auto entry = _catalog->channel(identity))
			{
				entries.push_back(*entry);
			}
		}
		model->setEntries(std::move(entries));
		model->setFavouriteOrder(favourites);
		model->setAudioSelection(_audioPreferenceOrder, _catalog->audioOverrides());
		descriptions.push_back(QVariantMap {
			{QStringLiteral("id"), bouquets[index].id},
			{QStringLiteral("displayName"), BouquetEditor::displayName(bouquets[index])},
			{QStringLiteral("icon"), BouquetEditor::iconUrl(_dataDirectory, bouquets[index].icon)},
			{QStringLiteral("symbol"), BouquetEditor::iconSymbol(bouquets[index].icon)},
			{QStringLiteral("count"), model->count()},
			{QStringLiteral("model"), QVariant::fromValue<QObject *>(model)}
		});
	}
	// Models of removed bouquets go once QML no longer shows them.
	while (_bouquetListModels.size() > bouquets.size())
	{
		_bouquetListModels.takeLast()->deleteLater();
	}
	if (descriptions != _bouquets)
	{
		_bouquets = std::move(descriptions);
		emit bouquetsChanged();
	}
}

void AppController::resolvePicons()
{
	_resolvedPrimaryPicons = _primaryPiconStore->resolve(
		_channelListModel->entries(),
		_channelEditor.primaryPiconImports,
		_channelEditor.primaryPiconAssignments);
	_resolvedSecondaryPicons = _secondaryPiconStore->resolve(
		_channelListModel->entries(),
		_channelEditor.secondaryPiconImports,
		_channelEditor.secondaryPiconAssignments);
	_primaryPiconCount = _primaryPiconStore->installedFileCount();
	_secondaryPiconCount = _secondaryPiconStore->installedFileCount();
}

void AppController::refreshPiconsInBackground()
{
	const auto revision = ++_piconResolutionRevision;
	const auto channelEntries = _channelListModel->entries();
	const auto primaryImports = _channelEditor.primaryPiconImports;
	const auto secondaryImports = _channelEditor.secondaryPiconImports;
	const auto primaryAssignments = _channelEditor.primaryPiconAssignments;
	const auto secondaryAssignments = _channelEditor.secondaryPiconAssignments;
	auto *watcher = new QFutureWatcher<PiconResolutionResult>(this);
	connect(
		watcher,
		&QFutureWatcher<PiconResolutionResult>::finished,
		this,
		[this, watcher, revision]()
		{
			const auto result = watcher->result();
			watcher->deleteLater();
			if (revision != _piconResolutionRevision)
			{
				return;
			}
			const auto changed = _resolvedPrimaryPicons != result.primaryPicons
				|| _resolvedSecondaryPicons != result.secondaryPicons;
			_resolvedPrimaryPicons = result.primaryPicons;
			_resolvedSecondaryPicons = result.secondaryPicons;
			if (changed)
			{
				updateChannelModelPicons();
				emit piconsChanged();
			}
		});
	watcher->setFuture(QtConcurrent::run(
		[primaryStore = PiconStore {_primaryPiconStore->directoryPath()},
			secondaryStore = PiconStore {_secondaryPiconStore->directoryPath()},
			channelEntries,
			primaryImports,
			secondaryImports,
			primaryAssignments,
			secondaryAssignments]()
		{
			return PiconResolutionResult {
				.primaryPicons = primaryStore.resolve(
					channelEntries,
					primaryImports,
					primaryAssignments),
				.secondaryPicons = secondaryStore.resolve(
					channelEntries,
					secondaryImports,
					secondaryAssignments)
			};
		}));
}

void AppController::updateChannelModelPicons(bool forceRefresh)
{
	const auto& selectedPicons = resolvedPicons(channelListPiconSet());
	_channelListModel->setPicons(selectedPicons, forceRefresh);
	_channelListModel->setPiconPreviews(
		_resolvedPrimaryPicons,
		_resolvedSecondaryPicons,
		forceRefresh);
	_viewerChannelListModel->setPicons(selectedPicons, forceRefresh);
	_favouritesListModel->setPicons(selectedPicons, forceRefresh);
	for (auto *model : _bouquetListModels)
	{
		model->setPicons(selectedPicons, forceRefresh);
	}
	_bouquetEditor->listModel().setPicons(selectedPicons, forceRefresh);
	_bouquetEditor->pickerListModel().setPicons(selectedPicons, forceRefresh);
}

void AppController::playbackStopped()
{
	_channelSearch->playbackStopped();
}

ChannelSearch *AppController::channelSearch() const
{
	return _channelSearch.get();
}

int AppController::playbackStopReceivers() const
{
	return receivers(SIGNAL(playbackStopRequested()));
}

void AppController::requestPlaybackStop()
{
	emit playbackStopRequested();
	emit liveCaptureStopRequested();
}

QVariantList AppController::satelliteTransponders(int position) const
{
	return _transpondersByPosition.value(position);
}

bool AppController::applyChannelScanResults(
	const QVector<ChannelEntry>& scannedEntries,
	bool clearOldChannels,
	const QSet<int>& scannedSatellitePositions)
{
	const auto previousEntries = _channelListModel->entries();
	QSet<QString> scannedChannelIds;
	for (const auto& entry : scannedEntries)
	{
		scannedChannelIds.insert(channelIdentity(entry));
	}
	QVector<ChannelEntry> favouriteSnapshots;
	auto savedIdentities = _catalog->favourites();
	for (const auto& identity : combinedBouquetChannels(_catalog->bouquets()))
	{
		if (!savedIdentities.contains(identity))
		{
			savedIdentities.push_back(identity);
		}
	}
	favouriteSnapshots.reserve(savedIdentities.size());
	for (const auto& identity : savedIdentities)
	{
		if (const auto snapshot = _catalog->favouriteSnapshot(identity))
		{
			favouriteSnapshots.push_back(*snapshot);
		}
	}
	auto identityReplacements = matchChannelIdentityReplacements(
		favouriteSnapshots,
		scannedEntries);
	QHash<QString, QString> channelListIdentityReplacements;
	auto entries = mergeChannelScanEntries(
		previousEntries,
		scannedEntries,
		&channelListIdentityReplacements);
	for (auto iterator = channelListIdentityReplacements.cbegin();
		iterator != channelListIdentityReplacements.cend();
		++iterator)
	{
		identityReplacements.insert(iterator.key(), iterator.value());
	}
	if (clearOldChannels)
	{
		entries = clearUnavailableScannedSatelliteEntries(
			std::move(entries),
			scannedSatellitePositions,
			scannedChannelIds);
	}

	_channelListModel->setEntries(std::move(entries));
	if (!saveChannels(_channelListModel->entries()))
	{
		_channelListModel->setEntries(previousEntries);
		rebuildSecondaryChannelModels();
		return false;
	}
	setAppliedChannelEntries(_channelListModel->entries());

	QSet<QString> availableChannelIds;
	for (const auto& entry : _channelListModel->entries())
	{
		availableChannelIds.insert(channelIdentity(entry));
	}
	const auto previousAudioOverrides = _catalog->audioOverrides();
	const auto previousSubtitlePreferences = _catalog->subtitlePreferences();
	const auto previousActiveIdentity = _activeChannelIdentity;
	_catalog->setFavourites(relinkChannelIdentityList(_catalog->favourites(), identityReplacements));
	auto relinkedBouquets = _catalog->bouquets();
	for (auto& bouquet : relinkedBouquets)
	{
		bouquet.channels = relinkChannelIdentityList(bouquet.channels, identityReplacements);
	}
	_catalog->setBouquets(std::move(relinkedBouquets));
	QHash<QString, QString> relinkedAudioOverrides;
	for (auto iterator = _catalog->audioOverrides().cbegin();
		iterator != _catalog->audioOverrides().cend();
		++iterator)
	{
		const auto identity = replacedChannelIdentity(
			iterator.key(),
			identityReplacements);
		if (availableChannelIds.contains(identity)
			&& !relinkedAudioOverrides.contains(identity))
		{
			relinkedAudioOverrides.insert(identity, iterator.value());
		}
	}
	_catalog->audioOverrides() = std::move(relinkedAudioOverrides);
	QHash<QString, SubtitlePreference> relinkedSubtitlePreferences;
	for (auto iterator = _catalog->subtitlePreferences().cbegin();
		iterator != _catalog->subtitlePreferences().cend();
		++iterator)
	{
		const auto identity = replacedChannelIdentity(
			iterator.key(),
			identityReplacements);
		if (availableChannelIds.contains(identity)
			&& !relinkedSubtitlePreferences.contains(identity))
		{
			relinkedSubtitlePreferences.insert(identity, iterator.value());
		}
	}
	_catalog->subtitlePreferences() = std::move(relinkedSubtitlePreferences);
	_activeChannelIdentity = replacedChannelIdentity(
		_activeChannelIdentity,
		identityReplacements);
	if (!availableChannelIds.contains(_activeChannelIdentity))
	{
		_activeChannelIdentity.clear();
		_activeChannelName.clear();
	}
	else
	{
		const auto activeEntry = channel(_activeChannelIdentity);
		_activeChannelName = activeEntry.has_value() ? activeEntry->name : QString {};
	}

	if (!_catalog->favourites().isEmpty() || !_catalog->bouquets().isEmpty())
	{
		saveFavourites(_catalog->channels());
	}
	if (_catalog->audioOverrides() != previousAudioOverrides
		|| _catalog->subtitlePreferences() != previousSubtitlePreferences)
	{
		saveChannelPreferences();
	}
	if (_catalog->subtitlePreferences() != previousSubtitlePreferences)
	{
		emit subtitleSelectionSettingsChanged();
	}
	if (_activeChannelIdentity != previousActiveIdentity)
	{
		if (rememberLastChannel() && !_activeChannelIdentity.isEmpty())
		{
			_epgCache->rememberChannel(_activeChannelIdentity);
			_settings->setValue(
				QStringLiteral("viewer/lastChannelIdentity"),
				_activeChannelIdentity);
		}
		else
		{
			_epgCache->rememberChannel({});
			_settings->remove(QStringLiteral("viewer/lastChannelIdentity"));
		}
		_settings->sync();
		emit activeChannelChanged();
		emit programmeGuideChanged();
	}
	_bouquetEditor->followCatalog(identityReplacements);
	rebuildAudioPreferenceCatalogue();
	rebuildSecondaryChannelModels();
	refreshPiconsInBackground();
	return true;
}

QString AppController::applyStreamImport(
	StreamSource source,
	QVector<ChannelEntry> channels,
	const QVector<StreamImportList>& lists,
	bool createBouquets)
{
	if (channelListHasPendingChanges())
	{
		return tr("Apply or discard the pending channel-list changes before importing");
	}
	const auto previousEntries = _channelListModel->entries();

	// The source's channels are replaced where they were in the list.
	QVector<ChannelEntry> entries;
	entries.reserve(previousEntries.size() + channels.size());
	qsizetype insertAt = -1;
	for (const auto& entry : previousEntries)
	{
		if (entry.sourceId == source.id && isStreamChannel(entry))
		{
			if (insertAt < 0)
			{
				insertAt = entries.size();
			}
			continue;
		}
		entries.push_back(entry);
	}
	if (insertAt < 0)
	{
		insertAt = entries.size();
	}
	for (auto& channel : channels)
	{
		channel.sourceId = source.id;
		channel.satelliteName = source.name;
	}
	entries.insert(insertAt, channels.size(), ChannelEntry {});
	std::ranges::move(channels, entries.begin() + insertAt);

	auto bouquets = _catalog->bouquets();
	if (createBouquets && !_bouquetEditor->hasPendingChanges())
	{
		for (const auto& list : lists)
		{
			const auto id = source.bouquetIds.value(list.key);
			auto bouquet = std::ranges::find(bouquets, id, &Bouquet::id);
			if (id.isEmpty() || bouquet == bouquets.end())
			{
				bouquets.push_back({
					.id = newBouquetId(),
					.name = list.name,
					.icon = {},
					.channels = {}
				});
				bouquet = std::prev(bouquets.end());
				source.bouquetIds.insert(list.key, bouquet->id);
			}
			bouquet->channels = list.identities;
		}
	}

	auto sources = _catalog->streamSources();
	const auto existing = std::ranges::find(sources, source.id, &StreamSource::id);
	if (existing != sources.end())
	{
		*existing = std::move(source);
	}
	else
	{
		sources.push_back(std::move(source));
	}
	return applyStreamChanges(std::move(entries), std::move(sources), std::move(bouquets), true);
}

QString AppController::removeStreamSource(const QString& sourceId)
{
	const auto *source = _catalog->streamSource(sourceId);
	if (source == nullptr)
	{
		return {};
	}
	if (channelListHasPendingChanges())
	{
		return tr("Apply or discard the pending channel-list changes first");
	}
	auto entries = _channelListModel->entries();
	entries.removeIf([&sourceId](const ChannelEntry& entry)
		{
			return isStreamChannel(entry) && entry.sourceId == sourceId;
		});
	auto bouquets = _catalog->bouquets();
	if (!_bouquetEditor->hasPendingChanges())
	{
		const auto created = source->bouquetIds.values();
		bouquets.removeIf([&created](const Bouquet& bouquet)
			{
				return created.contains(bouquet.id);
			});
	}
	auto sources = _catalog->streamSources();
	sources.removeIf([&sourceId](const StreamSource& candidate) { return candidate.id == sourceId; });
	return applyStreamChanges(std::move(entries), std::move(sources), std::move(bouquets), false);
}

QString AppController::applyStreamChanges(
	QVector<ChannelEntry> entries,
	QVector<StreamSource> sources,
	QVector<Bouquet> bouquets,
	bool importing)
{
	const auto previousEntries = _channelListModel->entries();
	const auto previousSources = _catalog->streamSources();
	const auto previousBouquets = _catalog->bouquets();
	const auto updateFavourites = bouquets != previousBouquets
		|| (importing && (!_catalog->favourites().isEmpty() || !bouquets.isEmpty()));

	_catalog->setStreamSources(std::move(sources));
	_catalog->setBouquets(std::move(bouquets));
	_channelListModel->setEntries(std::move(entries));
	const auto channelsSaved = saveChannels(_channelListModel->entries());
	if (!channelsSaved || (updateFavourites && !saveFavourites(_channelListModel->entries())))
	{
		_catalog->setStreamSources(previousSources);
		_catalog->setBouquets(previousBouquets);
		_channelListModel->setEntries(previousEntries);
		if (channelsSaved)
		{
			saveChannels(previousEntries);
		}
		rebuildSecondaryChannelModels();
		return _status;
	}
	setAppliedChannelEntries(_channelListModel->entries());
	_bouquetEditor->followCatalog();
	rebuildAudioPreferenceCatalogue();
	rebuildSecondaryChannelModels();
	if (importing)
	{
		refreshPiconsInBackground();
	}
	emit streamSourcesChanged();
	return {};
}

const QVector<StreamSource>& AppController::streamSources() const
{
	return _catalog->streamSources();
}

QVector<ChannelEntry> AppController::streamChannels() const
{
	QVector<ChannelEntry> channels;
	for (const auto& entry : _catalog->channels())
	{
		if (isStreamChannel(entry))
		{
			channels.push_back(entry);
		}
	}
	return channels;
}

StreamChannelImport *AppController::streamImport() const
{
	return _streamImport.get();
}

void AppController::sortTransponders(const QString& column)
{
	static const QStringList supportedColumns {
		QStringLiteral("frequencyKhz"),
		QStringLiteral("polarization"),
		QStringLiteral("symbolRate"),
		QStringLiteral("system"),
		QStringLiteral("modulation"),
		QStringLiteral("fec")
	};
	if (!supportedColumns.contains(column))
	{
		return;
	}

	if (_transponderSortColumn == column)
	{
		_transponderSortAscending = !_transponderSortAscending;
	}
	else
	{
		_transponderSortColumn = column;
		_transponderSortAscending = true;
	}
	applyTransponderSort();
	emit transponderSortChanged();
	emit transpondersChanged();
}

void AppController::applyTransponderSort()
{
	const auto sortColumn = _transponderSortColumn;
	const auto ascending = _transponderSortAscending;
	std::stable_sort(_transponders.begin(), _transponders.end(),
		[sortColumn, ascending](const QVariant& leftValue, const QVariant& rightValue)
		{
			const auto left = leftValue.toMap();
			const auto right = rightValue.toMap();
			const auto leftNumber = left.value(sortColumn).toLongLong();
			const auto rightNumber = right.value(sortColumn).toLongLong();
			if (leftNumber == rightNumber)
			{
				return left.value(QStringLiteral("frequencyKhz")).toUInt()
					< right.value(QStringLiteral("frequencyKhz")).toUInt();
			}
			return ascending ? leftNumber < rightNumber : leftNumber > rightNumber;
		});
}

void AppController::setStatus(QString status)
{
	qCDebug(applicationLog).noquote() << "Status:" << status;
	_status = std::move(status);
	emit statusChanged();
}

