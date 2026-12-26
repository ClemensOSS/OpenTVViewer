#pragma once

#include "ChannelEditorStaging.hpp"
#include "ChannelListModel.hpp"
#include "ChannelSearch.hpp"
#include "StreamChannelImport.hpp"
#include "StreamChannels.hpp"
#include "BouquetEditor.hpp"
#include "HardwareDecoderDevice.hpp"
#include "SubtitleTrackSelection.hpp"
#include "opentv/dvb/SatelliteCable.hpp"

#include <QAbstractItemModel>
#include <QObject>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <optional>
#include <vector>

class PidTableModel;
class AnalyzerTreeModel;
class ChannelSessionData;
class ChannelUserDataStore;
class ChannelCatalog;
class TunerSettings;
class PiconStore;
class QSettings;
class QUrl;

namespace opentv
{
	struct ProgramInformation;
	struct EpgEventInformation;
	struct TsInspectionResult;
#ifdef OPENTV_HAS_LINUX_DVB
	class LinuxDvbSession;
#endif
}

class AppController final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QVariantList adapters READ adapters NOTIFY adaptersChanged)
	Q_PROPERTY(ChannelSearch *channelSearch READ channelSearch CONSTANT)
	Q_PROPERTY(StreamChannelImport *streamImport READ streamImport CONSTANT)
	Q_PROPERTY(BouquetEditor *bouquetEditor READ bouquetEditor CONSTANT)
	Q_PROPERTY(QVariantList satellites READ satellites NOTIFY satellitesChanged)
	Q_PROPERTY(QVariantList transponders READ transponders NOTIFY transpondersChanged)
	Q_PROPERTY(QString status READ status NOTIFY statusChanged)
	Q_PROPERTY(QString settingsDirectory READ settingsDirectory CONSTANT)
	Q_PROPERTY(QString dataDirectory READ dataDirectory CONSTANT)
	Q_PROPERTY(QString satelliteDatabasePath READ satelliteDatabasePath CONSTANT)
	Q_PROPERTY(QString lastTransportStreamPath READ lastTransportStreamPath NOTIFY settingsChanged)
	Q_PROPERTY(bool favouritesPanePinned READ favouritesPanePinned WRITE setFavouritesPanePinned NOTIFY settingsChanged)
	Q_PROPERTY(bool viewerAlwaysOnTop READ viewerAlwaysOnTop WRITE setViewerAlwaysOnTop NOTIFY settingsChanged)
	Q_PROPERTY(bool viewerAlwaysOnTopSupported READ viewerAlwaysOnTopSupported CONSTANT)
	Q_PROPERTY(QString favouritesSearchMode READ favouritesSearchMode NOTIFY settingsChanged)
	Q_PROPERTY(QString uiColorScheme READ uiColorScheme NOTIFY settingsChanged)
	Q_PROPERTY(QString uiAccentColor READ uiAccentColor NOTIFY settingsChanged)
	Q_PROPERTY(QString uiDensity READ uiDensity NOTIFY settingsChanged)
	Q_PROPERTY(bool uiAlternatingRows READ uiAlternatingRows NOTIFY settingsChanged)
	Q_PROPERTY(QString uiSeparatorStyle READ uiSeparatorStyle NOTIFY settingsChanged)
	Q_PROPERTY(QString uiLanguage READ uiLanguage NOTIFY settingsChanged)
	Q_PROPERTY(QVariantList uiLanguages READ uiLanguages CONSTANT)
	Q_PROPERTY(QStringList viewerTopMenuSections READ viewerTopMenuSections NOTIFY settingsChanged)
	Q_PROPERTY(bool viewerContextMenuEnabled READ viewerContextMenuEnabled NOTIFY settingsChanged)
	Q_PROPERTY(QStringList viewerContextMenuSections READ viewerContextMenuSections NOTIFY settingsChanged)
	// The channel pane: shown or not, the tab it opens with ("last",
	// "favourites", "first" bouquet or "channels"), whether the Favourites
	// and All channels tabs are shown, and the tab shown last.
	Q_PROPERTY(bool channelPaneEnabled READ channelPaneEnabled NOTIFY settingsChanged)
	Q_PROPERTY(QString channelPaneStartTab READ channelPaneStartTab NOTIFY settingsChanged)
	Q_PROPERTY(bool channelPaneFavouritesTab READ channelPaneFavouritesTab NOTIFY settingsChanged)
	Q_PROPERTY(bool channelPaneAllChannelsTab READ channelPaneAllChannelsTab NOTIFY settingsChanged)
	Q_PROPERTY(QString channelPaneLastTab READ channelPaneLastTab WRITE setChannelPaneLastTab NOTIFY channelPaneLastTabChanged)
	Q_PROPERTY(QString playbackBackend READ playbackBackend NOTIFY settingsChanged)
	Q_PROPERTY(QString hardwareDecodingMode READ hardwareDecodingMode NOTIFY settingsChanged)
	Q_PROPERTY(QString hardwareDecoderDevice READ hardwareDecoderDevice NOTIFY settingsChanged)
	Q_PROPERTY(QVariantList hardwareDecoderDevices READ hardwareDecoderDevices NOTIFY hardwareDecoderDevicesChanged)
	Q_PROPERTY(QString videotextDisplayMode READ videotextDisplayMode NOTIFY settingsChanged)
	Q_PROPERTY(int videotextOpacity READ videotextOpacity WRITE setVideotextOpacity NOTIFY videotextSettingsChanged)
	Q_PROPERTY(QString subtitleDefaultMode READ subtitleDefaultMode NOTIFY subtitleSelectionSettingsChanged)
	Q_PROPERTY(bool rememberSubtitleChoices READ rememberSubtitleChoices NOTIFY subtitleSelectionSettingsChanged)
	Q_PROPERTY(QVariantList savedSubtitleChoices READ savedSubtitleChoices NOTIFY subtitleSelectionSettingsChanged)
	Q_PROPERTY(QStringList subtitleFontFamilies READ subtitleFontFamilies CONSTANT)
	Q_PROPERTY(QString subtitleFontFamily READ subtitleFontFamily NOTIFY settingsChanged)
	Q_PROPERTY(int subtitleTextSize READ subtitleTextSize NOTIFY settingsChanged)
	Q_PROPERTY(bool subtitleScaleWithVideo READ subtitleScaleWithVideo NOTIFY settingsChanged)
	Q_PROPERTY(QString subtitleTextColor READ subtitleTextColor NOTIFY settingsChanged)
	Q_PROPERTY(int subtitleTextOpacity READ subtitleTextOpacity NOTIFY settingsChanged)
	Q_PROPERTY(QString subtitleBackgroundColor READ subtitleBackgroundColor NOTIFY settingsChanged)
	Q_PROPERTY(int subtitleBackgroundOpacity READ subtitleBackgroundOpacity NOTIFY settingsChanged)
	Q_PROPERTY(int subtitleBackgroundPadding READ subtitleBackgroundPadding NOTIFY settingsChanged)
	Q_PROPERTY(int subtitleLineSpacing READ subtitleLineSpacing NOTIFY settingsChanged)
	Q_PROPERTY(bool subtitleSeparateLineBackgrounds READ subtitleSeparateLineBackgrounds NOTIFY settingsChanged)
	Q_PROPERTY(int subtitleHeight READ subtitleHeight NOTIFY settingsChanged)
	Q_PROPERTY(int subtitleDvbSize READ subtitleDvbSize NOTIFY settingsChanged)
	Q_PROPERTY(bool subtitleOverrideDvbPosition READ subtitleOverrideDvbPosition NOTIFY settingsChanged)
	Q_PROPERTY(bool subtitleOverrideDvbColors READ subtitleOverrideDvbColors NOTIFY settingsChanged)
	Q_PROPERTY(bool timeshiftEnabled READ timeshiftEnabled NOTIFY settingsChanged)
	Q_PROPERTY(QString timeshiftStorageMode READ timeshiftStorageMode NOTIFY settingsChanged)
	Q_PROPERTY(QString timeshiftStoragePath READ timeshiftStoragePath NOTIFY settingsChanged)
	Q_PROPERTY(int systemMemorySizeMiB READ systemMemorySizeMiB CONSTANT)
	Q_PROPERTY(int timeshiftMemoryReserveMiB READ timeshiftMemoryReserveMiB NOTIFY settingsChanged)
	Q_PROPERTY(int timeshiftMaximumMemorySizeMiB READ timeshiftMaximumMemorySizeMiB NOTIFY settingsChanged)
	Q_PROPERTY(int timeshiftMaximumFileSizeMiB READ timeshiftMaximumFileSizeMiB NOTIFY settingsChanged)
	Q_PROPERTY(int timeshiftDiskReserveMiB READ timeshiftDiskReserveMiB NOTIFY settingsChanged)
	Q_PROPERTY(QString recordingDirectory READ recordingDirectory NOTIFY settingsChanged)
	Q_PROPERTY(bool recordingWriteMetadata READ recordingWriteMetadata NOTIFY settingsChanged)
	Q_PROPERTY(QString recordingFormat READ recordingFormat NOTIFY settingsChanged)
	Q_PROPERTY(QString programmeOverlayColor READ programmeOverlayColor NOTIFY settingsChanged)
	Q_PROPERTY(QString programmeOverlayBackgroundColor READ programmeOverlayBackgroundColor NOTIFY settingsChanged)
	Q_PROPERTY(int programmeOverlayTextOpacity READ programmeOverlayTextOpacity NOTIFY settingsChanged)
	Q_PROPERTY(int programmeOverlayOpacity READ programmeOverlayOpacity NOTIFY settingsChanged)
	Q_PROPERTY(int programmeOverlayWidth READ programmeOverlayWidth NOTIFY settingsChanged)
	Q_PROPERTY(int programmeOverlaySize READ programmeOverlaySize NOTIFY settingsChanged)
	Q_PROPERTY(bool programmeOverlayScaleWithVideo READ programmeOverlayScaleWithVideo NOTIFY settingsChanged)
	Q_PROPERTY(bool programmeOverlayLooping READ programmeOverlayLooping NOTIFY settingsChanged)
	Q_PROPERTY(int programmeOverlayNumberBase READ programmeOverlayNumberBase NOTIFY settingsChanged)
	Q_PROPERTY(QString channelListPiconSet READ channelListPiconSet NOTIFY settingsChanged)
	Q_PROPERTY(QString programmeOverlayPiconSet READ programmeOverlayPiconSet NOTIFY settingsChanged)
	Q_PROPERTY(bool rememberLastChannel READ rememberLastChannel NOTIFY settingsChanged)
	Q_PROPERTY(QString qtPlatformMode READ qtPlatformMode NOTIFY settingsChanged)
	Q_PROPERTY(bool qtPlatformSelectionSupported READ qtPlatformSelectionSupported CONSTANT)
	Q_PROPERTY(bool dvbApiEnabled READ dvbApiEnabled NOTIFY settingsChanged)
	Q_PROPERTY(QString dvbApiHost READ dvbApiHost NOTIFY settingsChanged)
	Q_PROPERTY(int dvbApiPort READ dvbApiPort NOTIFY settingsChanged)
	Q_PROPERTY(bool oscamAutoStartEnabled READ oscamAutoStartEnabled NOTIFY settingsChanged)
	Q_PROPERTY(QString oscamExecutable READ oscamExecutable NOTIFY settingsChanged)
	Q_PROPERTY(QString oscamConfigDirectory READ oscamConfigDirectory CONSTANT)
	Q_PROPERTY(QString oscamWebInterfaceUrl READ oscamWebInterfaceUrl CONSTANT)
	Q_PROPERTY(QVariantList loggingCategories READ loggingCategories NOTIFY settingsChanged)
	Q_PROPERTY(QVariantMap loggingLevels READ loggingLevels NOTIFY settingsChanged)
	Q_PROPERTY(QString logFilePath READ logFilePath CONSTANT)
	Q_PROPERTY(bool terminalLoggingEnabled READ terminalLoggingEnabled NOTIFY settingsChanged)
	Q_PROPERTY(bool automaticallyUpdateChannelMetadata READ automaticallyUpdateChannelMetadata NOTIFY settingsChanged)
	Q_PROPERTY(QStringList audioPreferenceOrder READ audioPreferenceOrder NOTIFY audioPreferencesChanged)
	Q_PROPERTY(QVariantList audioPreferenceEntries READ audioPreferenceEntries NOTIFY audioPreferencesChanged)
	Q_PROPERTY(QString favouritesDatabasePath READ favouritesDatabasePath CONSTANT)
	Q_PROPERTY(QString primaryPiconDirectory READ primaryPiconDirectory CONSTANT)
	Q_PROPERTY(QString secondaryPiconDirectory READ secondaryPiconDirectory CONSTANT)
	Q_PROPERTY(int primaryPiconCount READ primaryPiconCount NOTIFY piconsChanged)
	Q_PROPERTY(int primaryAssignedPiconCount READ primaryAssignedPiconCount NOTIFY piconsChanged)
	Q_PROPERTY(int secondaryPiconCount READ secondaryPiconCount NOTIFY piconsChanged)
	Q_PROPERTY(int secondaryAssignedPiconCount READ secondaryAssignedPiconCount NOTIFY piconsChanged)
	Q_PROPERTY(int selectedSatellitePosition READ selectedSatellitePosition NOTIFY selectedSatelliteChanged)
	Q_PROPERTY(QString transponderSortColumn READ transponderSortColumn NOTIFY transponderSortChanged)
	Q_PROPERTY(bool transponderSortAscending READ transponderSortAscending NOTIFY transponderSortChanged)
	Q_PROPERTY(QAbstractItemModel *channelListModel READ channelListModel CONSTANT)
	Q_PROPERTY(QAbstractItemModel *viewerChannelListModel READ viewerChannelListModel CONSTANT)
	Q_PROPERTY(QAbstractItemModel *favouritesListModel READ favouritesListModel CONSTANT)
	Q_PROPERTY(QVariantList favouriteMenuEntries READ favouriteMenuEntries NOTIFY favouriteMenuEntriesChanged)
	// {id, displayName, icon, symbol, count, model} for each applied bouquet.
	Q_PROPERTY(QVariantList bouquets READ bouquets NOTIFY bouquetsChanged)
	// {id, displayName, icon, symbol, entries} for each bouquet, entries as in
	// favouriteMenuEntries.
	Q_PROPERTY(QVariantList bouquetMenuEntries READ bouquetMenuEntries NOTIFY favouriteMenuEntriesChanged)
	Q_PROPERTY(QString activeChannelIdentity READ activeChannelIdentity NOTIFY activeChannelChanged)
	Q_PROPERTY(QString activeChannelName READ activeChannelName NOTIFY activeChannelChanged)
	Q_PROPERTY(int activeChannelNumber READ activeChannelNumber NOTIFY activeChannelNumberChanged)
	Q_PROPERTY(QVariantMap currentProgramme READ currentProgramme NOTIFY programmeGuideChanged)
	Q_PROPERTY(QVariantMap nextProgramme READ nextProgramme NOTIFY programmeGuideChanged)
	Q_PROPERTY(bool channelListHasPendingChanges READ channelListHasPendingChanges NOTIFY channelListPendingChangesChanged)
	Q_PROPERTY(bool piconImportActive READ piconImportActive NOTIFY piconImportActiveChanged)
	Q_PROPERTY(QString channelDatabasePath READ channelDatabasePath CONSTANT)
	Q_PROPERTY(int tunerConfigurationRevision READ tunerConfigurationRevision NOTIFY tunerConfigurationChanged)

public:
	explicit AppController(QObject *parent = nullptr);
	~AppController() override;

	[[nodiscard]] QVariantList adapters() const;
	[[nodiscard]] QVariantList satellites() const;
	[[nodiscard]] QVariantList transponders() const;
	[[nodiscard]] QString status() const;
	[[nodiscard]] QString settingsDirectory() const;
	[[nodiscard]] QString dataDirectory() const;
	[[nodiscard]] QString satelliteDatabasePath() const;
	[[nodiscard]] QString lastTransportStreamPath() const;
	void setLastTransportStreamPath(const QString& path);
	// Shows a message in the status line.
	void reportStatus(QString status);
	[[nodiscard]] bool favouritesPanePinned() const;
	void setFavouritesPanePinned(bool pinned);
	[[nodiscard]] bool viewerAlwaysOnTop() const;
	void setViewerAlwaysOnTop(bool alwaysOnTop);
	[[nodiscard]] bool viewerAlwaysOnTopSupported() const;
	[[nodiscard]] QString favouritesSearchMode() const;
	[[nodiscard]] QString uiColorScheme() const;
	[[nodiscard]] QString uiAccentColor() const;
	[[nodiscard]] QString uiDensity() const;
	[[nodiscard]] bool uiAlternatingRows() const;
	[[nodiscard]] QString uiSeparatorStyle() const;
	[[nodiscard]] QString uiLanguage() const;
	[[nodiscard]] QVariantList uiLanguages() const;
	[[nodiscard]] QStringList viewerTopMenuSections() const;
	[[nodiscard]] bool viewerContextMenuEnabled() const;
	[[nodiscard]] QStringList viewerContextMenuSections() const;
	[[nodiscard]] bool channelPaneEnabled() const;
	[[nodiscard]] QString channelPaneStartTab() const;
	[[nodiscard]] bool channelPaneFavouritesTab() const;
	[[nodiscard]] bool channelPaneAllChannelsTab() const;
	[[nodiscard]] QString channelPaneLastTab() const;
	void setChannelPaneLastTab(const QString& tab);
	[[nodiscard]] QString playbackBackend() const;
	[[nodiscard]] QString hardwareDecodingMode() const;
	[[nodiscard]] QString hardwareDecoderDevice() const;
	[[nodiscard]] QVariantList hardwareDecoderDevices() const;
	[[nodiscard]] HardwareDecoderPreference hardwareDecoderPreference() const;
	void setRenderingDevice(const QString& deviceId);
	[[nodiscard]] QString videotextDisplayMode() const;
	[[nodiscard]] int videotextOpacity() const;
	void setVideotextOpacity(int opacity);
	[[nodiscard]] QString subtitleDefaultMode() const;
	[[nodiscard]] bool rememberSubtitleChoices() const;
	[[nodiscard]] QVariantList savedSubtitleChoices() const;
	[[nodiscard]] QStringList subtitleFontFamilies() const;
	[[nodiscard]] QString subtitleFontFamily() const;
	[[nodiscard]] int subtitleTextSize() const;
	[[nodiscard]] bool subtitleScaleWithVideo() const;
	[[nodiscard]] QString subtitleTextColor() const;
	[[nodiscard]] int subtitleTextOpacity() const;
	[[nodiscard]] QString subtitleBackgroundColor() const;
	[[nodiscard]] int subtitleBackgroundOpacity() const;
	[[nodiscard]] int subtitleBackgroundPadding() const;
	[[nodiscard]] int subtitleLineSpacing() const;
	[[nodiscard]] bool subtitleSeparateLineBackgrounds() const;
	[[nodiscard]] int subtitleHeight() const;
	[[nodiscard]] int subtitleDvbSize() const;
	[[nodiscard]] bool subtitleOverrideDvbPosition() const;
	[[nodiscard]] bool subtitleOverrideDvbColors() const;
	[[nodiscard]] bool timeshiftEnabled() const;
	[[nodiscard]] QString timeshiftStorageMode() const;
	[[nodiscard]] QString timeshiftStoragePath() const;
	[[nodiscard]] int systemMemorySizeMiB() const;
	[[nodiscard]] int timeshiftMemoryReserveMiB() const;
	[[nodiscard]] int timeshiftMaximumMemorySizeMiB() const;
	[[nodiscard]] int timeshiftMaximumFileSizeMiB() const;
	[[nodiscard]] int timeshiftDiskReserveMiB() const;
	[[nodiscard]] QString recordingDirectory() const;
	[[nodiscard]] bool recordingWriteMetadata() const;
	// "ts" (MPEG transport stream) or "mkv" (Matroska).
	[[nodiscard]] QString recordingFormat() const;
	[[nodiscard]] static QString defaultRecordingDirectory();
	[[nodiscard]] QString programmeOverlayColor() const;
	[[nodiscard]] QString programmeOverlayBackgroundColor() const;
	[[nodiscard]] int programmeOverlayTextOpacity() const;
	[[nodiscard]] int programmeOverlayOpacity() const;
	[[nodiscard]] int programmeOverlayWidth() const;
	[[nodiscard]] int programmeOverlaySize() const;
	[[nodiscard]] bool programmeOverlayScaleWithVideo() const;
	[[nodiscard]] bool programmeOverlayLooping() const;
	[[nodiscard]] int programmeOverlayNumberBase() const;
	[[nodiscard]] QString channelListPiconSet() const;
	[[nodiscard]] QString programmeOverlayPiconSet() const;
	[[nodiscard]] bool rememberLastChannel() const;
	[[nodiscard]] QString qtPlatformMode() const;
	[[nodiscard]] bool qtPlatformSelectionSupported() const;
	[[nodiscard]] bool dvbApiEnabled() const;
	[[nodiscard]] QString dvbApiHost() const;
	[[nodiscard]] int dvbApiPort() const;
	[[nodiscard]] bool oscamAutoStartEnabled() const;
	[[nodiscard]] QString oscamExecutable() const;
	[[nodiscard]] QString oscamConfigDirectory() const;
	[[nodiscard]] QString oscamWebInterfaceUrl() const;
	[[nodiscard]] QVariantList loggingCategories() const;
	[[nodiscard]] QVariantMap loggingLevels() const;
	[[nodiscard]] QString logFilePath() const;
	[[nodiscard]] bool terminalLoggingEnabled() const;
	[[nodiscard]] bool automaticallyUpdateChannelMetadata() const;
	[[nodiscard]] QStringList audioPreferenceOrder() const;
	[[nodiscard]] QVariantList audioPreferenceEntries() const;
	[[nodiscard]] int viewerVolume() const;
	void setViewerVolume(int volume);
	[[nodiscard]] QString favouritesDatabasePath() const;
	[[nodiscard]] QString primaryPiconDirectory() const;
	[[nodiscard]] QString secondaryPiconDirectory() const;
	[[nodiscard]] int primaryPiconCount() const;
	[[nodiscard]] int primaryAssignedPiconCount() const;
	[[nodiscard]] int secondaryPiconCount() const;
	[[nodiscard]] int secondaryAssignedPiconCount() const;
	[[nodiscard]] int selectedSatellitePosition() const;
	[[nodiscard]] QString transponderSortColumn() const;
	[[nodiscard]] bool transponderSortAscending() const;
	[[nodiscard]] QAbstractItemModel *channelListModel() const;
	[[nodiscard]] QAbstractItemModel *viewerChannelListModel() const;
	[[nodiscard]] QAbstractItemModel *favouritesListModel() const;
	// The Bouquet Editor, shown in QML as bouquetEditor.
	[[nodiscard]] BouquetEditor *bouquetEditor() const;
	[[nodiscard]] QVariantList favouriteMenuEntries() const;
	[[nodiscard]] QVariantList bouquets() const;
	[[nodiscard]] QVariantList bouquetMenuEntries() const;
	[[nodiscard]] bool favouritesEditorHasPendingChanges() const;
	[[nodiscard]] QString activeChannelIdentity() const;
	[[nodiscard]] QString activeChannelName() const;
	[[nodiscard]] int activeChannelNumber() const;
	[[nodiscard]] QVariantMap currentProgramme() const;
	[[nodiscard]] QVariantMap nextProgramme() const;
	[[nodiscard]] bool channelListHasPendingChanges() const;
	[[nodiscard]] bool piconImportActive() const;
	[[nodiscard]] QString channelDatabasePath() const;
	[[nodiscard]] int tunerConfigurationRevision() const;
	[[nodiscard]] std::optional<ChannelEntry> channel(
		const QString& identity) const;
	void updateChannelStreams(
		const QString& identity,
		QVector<ChannelStream> streams);
	void updateChannelMetadata(
		const QString& identity,
		const opentv::ProgramInformation& program);
	void cacheEpgEvents(
		const QString& sourceChannelIdentity,
		const std::vector<opentv::EpgEventInformation>& events);
	[[nodiscard]] QString channelAudioOverride(const QString& identity) const;
	bool rememberChannelAudioOverride(
		const QString& identity,
		const QString& audioTrack);
	[[nodiscard]] std::optional<SubtitlePreference> channelSubtitlePreference(
		const QString& identity) const;
	bool rememberChannelSubtitlePreference(
		const QString& identity,
		std::optional<SubtitlePreference> preference);
	void playbackStopped();
	// The channel search, shown in QML as channelSearch.
	[[nodiscard]] ChannelSearch *channelSearch() const;
	// The import of stream channels, shown in QML as streamImport.
	[[nodiscard]] StreamChannelImport *streamImport() const;
	// For the channel search: the windows that stop playback for it, asking
	// them (and the inspector's live capture) to stop, the satellite data it
	// scans, and merging what it found into the channel list.
	[[nodiscard]] int playbackStopReceivers() const;
	void requestPlaybackStop();
	[[nodiscard]] QVariantList satelliteTransponders(int position) const;
	[[nodiscard]] QString satelliteName(int position) const;
	// Whether the tuner's scan inputs include the transponder's band.
	[[nodiscard]] bool transponderScanEnabled(
		int tunerIndex,
		int satellitePosition,
		const QVariantMap& transponder) const;
	bool applyChannelScanResults(
		const QVector<ChannelEntry>& scannedEntries,
		bool clearOldChannels,
		const QSet<int>& scannedSatellitePositions);
	// Replaces the source's stream channels by the imported ones, in place,
	// and adds or updates the source. With createBouquets, each imported list
	// becomes a bouquet, or updates the one an earlier import created; the
	// bouquets are left alone while the Bouquet Editor has unapplied
	// changes. Returns an error message, empty on success.
	QString applyStreamImport(
		StreamSource source,
		QVector<ChannelEntry> channels,
		const QVector<StreamImportList>& lists,
		bool createBouquets);
	// Removes the source, its channels and the bouquets its imports created.
	QString removeStreamSource(const QString& sourceId);
	[[nodiscard]] const QVector<StreamSource>& streamSources() const;
	// The applied stream channels.
	[[nodiscard]] QVector<ChannelEntry> streamChannels() const;

	Q_INVOKABLE QVariantList licenseDocuments() const;
	Q_INVOKABLE QUrl licenseDirectory() const;
	Q_INVOKABLE void refreshAdapters();
	Q_INVOKABLE QVariantMap previewSatellites(const QString& path);
	Q_INVOKABLE bool applySatelliteImport(const QString& path);
	Q_INVOKABLE bool tunerEnabled(int tunerIndex) const;
	Q_INVOKABLE QVariantList enabledTuners() const;
	Q_INVOKABLE bool applyTunerSettings(
		const QVariantMap& tunerStates,
		const QVariantMap& diseqcPorts,
		const QVariantMap& scanInputs,
		const QVariantMap& tunerOptions = {});
	// A tuner's connection option (see TunerSettings), as stored.
	Q_INVOKABLE QVariant tunerOption(int tunerIndex, const QString& name) const;
	Q_INVOKABLE int defaultUserBandFrequency(int userBand) const;
	Q_INVOKABLE int userBandCount(const QString& distribution) const;
	Q_INVOKABLE QStringList satelliteInputs(const QString& distribution) const;
	Q_INVOKABLE QString satelliteInputName(const QString& port, const QString& distribution) const;
	// How a tuner reaches a satellite, following a tuner it shares its
	// setup with; none if it cannot.
	[[nodiscard]] std::optional<opentv::SatelliteRouting> satelliteRouting(
		int tunerIndex,
		int position) const;
	// Tuners in one cable group share a cable through a splitter.
	[[nodiscard]] QString tunerCableGroup(int tunerIndex) const;
	Q_INVOKABLE QString satelliteDiseqcPort(int tunerIndex, int position) const;
	Q_INVOKABLE bool satelliteScanInputEnabled(
		int tunerIndex,
		int position,
		const QString& input) const;
	Q_INVOKABLE QVariantList satellitesForTuner(int tunerIndex) const;
	Q_INVOKABLE QVariantList transpondersForSatellite(int position) const;
	Q_INVOKABLE QVariantList transpondersForTunerSatellite(
		int tunerIndex,
		int position) const;
	Q_INVOKABLE void selectSatellite(int position);
	Q_INVOKABLE void sortTransponders(const QString& column);
	Q_INVOKABLE void setChannelFilter(const QString& filterText);
	Q_INVOKABLE void setViewerChannelFilter(const QString& filterText);
	Q_INVOKABLE void setFavouritesFilter(const QString& filterText);
	Q_INVOKABLE void setBouquetFilter(int bouquetIndex, const QString& filterText);
	Q_INVOKABLE QVariantMap uiPaletteFor(
		const QString& colorScheme,
		const QString& accentColor,
		const QString& separatorStyle) const;
	Q_INVOKABLE bool applyUiAppearanceSettings(
		const QString& colorScheme,
		const QString& accentColor,
		const QString& density,
		bool alternatingRows,
		const QString& separatorStyle);
	Q_INVOKABLE bool applyLocalizationSettings(const QString& language);
	Q_INVOKABLE bool applyViewerMenuSettings(
		const QStringList& topMenuSections,
		bool contextMenuEnabled,
		const QStringList& contextMenuSections);
	Q_INVOKABLE bool applyChannelPaneSettings(
		bool enabled,
		const QString& startTab,
		bool favouritesTab,
		bool allChannelsTab);
	Q_INVOKABLE bool applyViewerSettings(
		const QString& favouritesSearchMode,
		const QString& playbackBackend,
		const QString& hardwareDecodingMode,
		const QString& hardwareDecoderDevice,
		bool rememberLastChannel,
		const QString& qtPlatformMode,
		bool automaticallyUpdateChannelMetadata,
		const QStringList& audioPreferenceOrder);
	Q_INVOKABLE bool applyVideotextSettings(const QString& displayMode);
	Q_INVOKABLE bool applyTimeshiftSettings(
		bool enabled,
		const QString& storageMode,
		const QString& storagePath,
		int memoryReserveMiB,
		int maximumMemorySizeMiB,
		int maximumFileSizeMiB,
		int diskReserveMiB);
	Q_INVOKABLE bool applyRecordingSettings(
		const QString& directory,
		bool writeMetadata,
		const QString& format);
	Q_INVOKABLE bool applySubtitleSettings(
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
		bool overrideDvbColors);
	Q_INVOKABLE bool applySubtitleSelectionSettings(
		const QString& defaultMode,
		bool rememberChoices,
		const QStringList& removedChannelIds);
	Q_INVOKABLE QString localPathFromUrl(const QUrl& url) const;
	Q_INVOKABLE bool applyProgrammeOverlaySettings(
		const QString& color,
		const QString& backgroundColor,
		int textOpacity,
		int opacity,
		int width,
		int size,
		bool scaleWithVideo,
		bool looping,
		int numberBase);
	Q_INVOKABLE bool applyPiconDisplaySettings(
		const QString& channelListSet,
		const QString& programmeOverlaySet);
	// The channel offset places from identity in a bouquet, or in the
	// Favourites list when bouquetId is empty; offset 0 describes identity.
	Q_INVOKABLE QVariantMap adjacentFavourite(
		const QString& identity,
		int offset,
		const QString& bouquetId = {}) const;
	Q_INVOKABLE QVariantList upcomingProgrammes(
		const QString& channelIdentity,
		int hours) const;
	// Cached programmes overlapping [from, until), ordered by start time.
	Q_INVOKABLE QVariantList programmesBetween(
		const QString& channelIdentity,
		const QDateTime& from,
		const QDateTime& until) const;
	Q_INVOKABLE bool applyConditionalAccessSettings(
		bool dvbApiEnabled,
		const QString& dvbApiHost,
		int dvbApiPort,
		bool oscamAutoStartEnabled,
		bool dvbApiDisclaimerAccepted,
		bool oscamAutoStartDisclaimerAccepted,
		const QString& executable);
	Q_INVOKABLE bool oscamConfigurationExists() const;
	Q_INVOKABLE bool initializeOscamConfiguration(bool overwriteExisting);
	Q_INVOKABLE void openOscamWebInterface();
	Q_INVOKABLE bool applyLoggingSettings(
		const QVariantMap& configuredLevels,
		bool terminalOutputEnabled);
	Q_INVOKABLE QVariantMap audioPreferenceEntry(const QString& key) const;
	Q_INVOKABLE void beginChannelListEdit();
	Q_INVOKABLE bool setChannelFavourite(int visibleRow, bool favourite);
	Q_INVOKABLE bool setChannelAudioOverride(
		int visibleRow,
		const QString& audioTrack);
	Q_INVOKABLE bool clearPiconSet(const QString& piconSet);
	Q_INVOKABLE bool importPiconFolder(
		const QString& piconSet,
		const QUrl& url);
	Q_INVOKABLE bool setChannelPicon(
		const QString& piconSet,
		int visibleRow,
		const QUrl& url);
	Q_INVOKABLE bool selectChannel(const QString& identity);
	// The current (next == false) or following programme of a channel.
	[[nodiscard]] QVariantMap programme(
		const QString& channelIdentity,
		bool next) const;
	// Favourite channels that exist in the channel list, in favourites order.
	[[nodiscard]] QStringList availableFavouriteChannelIds() const;
	// A bouquet's channels that exist in the channel list, or the
	// favourites for an empty or unknown id.
	[[nodiscard]] QStringList availableBouquetChannelIds(const QString& bouquetId) const;
	Q_INVOKABLE bool selectFavouriteChannelNumber(int number);
	Q_INVOKABLE QString favouriteChannelName(int number) const;
	Q_INVOKABLE bool selectAdjacentFavourite(int offset);
	Q_INVOKABLE bool deleteChannel(int visibleRow);
	Q_INVOKABLE bool applyChannelListChanges();
	Q_INVOKABLE void restoreChannelListChanges();
	Q_INVOKABLE void discardChannelListChanges();

signals:
	void hardwareDecoderDevicesChanged();
	void adaptersChanged();
	void satellitesChanged();
	void transpondersChanged();
	void statusChanged();
	void settingsChanged();
	void playbackConfigurationChanged();
	void subtitleStyleChanged();
	void languageChangeRequested(const QString& language);
	void audioPreferencesChanged();
	void selectedSatelliteChanged();
	void transponderSortChanged();
	void channelListPendingChangesChanged();
	void piconImportActiveChanged();
	void favouriteMenuEntriesChanged();
	void bouquetsChanged();
	void streamSourcesChanged();
	void channelPaneLastTabChanged();
	void activeChannelChanged();
	void activeChannelNumberChanged();
	void programmeGuideChanged();
	// Cached programmes changed for these channels.
	void programmeGuideUpdated(const QStringList& channelIdentities);
	void piconsChanged();
	void playbackStopRequested();
	// A channel search needs the tuners; the inspector stops live capture.
	void liveCaptureStopRequested();
	void tunerConfigurationChanged();
	void conditionalAccessSettingsChanged();
	void subtitleSelectionSettingsChanged();
	void videotextSettingsChanged();
	void oscamConfigurationChanged();

private:
	void setStatus(QString status);
	void saveViewerVolume();
	void setAppliedChannelEntries(QVector<ChannelEntry> entries);
	bool loadSatellites(
		const QString& path,
		bool storeCopy,
		QVariantList *preview = nullptr);
	void loadChannels();
	void loadFavourites();
	void loadChannelPreferences();
	bool writeOscamConfiguration(bool overwriteExisting);
	bool saveChannels(const QVector<ChannelEntry>& entries);
	bool saveFavourites(const QVector<ChannelEntry>& entries);
	QString applyStreamChanges(
		QVector<ChannelEntry> entries,
		QVector<StreamSource> sources,
		QVector<Bouquet> bouquets,
		bool importing);
	bool saveChannelPreferences();
	void updateChannelListPendingChanges();
	void updateChannelEditorFavouriteIdentities();
	bool completeChannelListApply(
		const QHash<QString, QString>& previousAudioOverrides,
		const QHash<QString, SubtitlePreference>& previousSubtitlePreferences,
		bool piconFilesChanged);
	void rollbackChannelListPersistence(
		const QHash<QString, QString>& previousAudioOverrides,
		const QHash<QString, SubtitlePreference>& previousSubtitlePreferences);
	void rebuildAudioPreferenceCatalogue();
	void rebuildSecondaryChannelModels();
	void resolvePicons();
	void refreshPiconsInBackground();
	void updateChannelModelPicons(bool forceRefresh = false);
	void updateFavouriteMenuEntries();
	void rebuildBouquetModels();
	// Whether the Channel Editor's staged changes make the channel a
	// favourite.
	[[nodiscard]] bool stagedFavourite(const QString& identity) const;
	void applyTransponderSort();
	[[nodiscard]] PiconStore *piconStore(const QString& piconSet) const;
	[[nodiscard]] std::optional<QHash<QString, QString>> *stagedPiconImports(
		const QString& piconSet);
	[[nodiscard]] QHash<QString, QString> *stagedPiconAssignments(
		const QString& piconSet);
	[[nodiscard]] const QHash<QString, QUrl>& resolvedPicons(
		const QString& piconSet) const;
	void applyStoredUiAppearance();

	QVariantList _adapters;
	QVariantList _satellites;
	QVariantList _transponders;
	QHash<int, QVariantList> _transpondersByPosition;
	int _selectedSatellitePosition {};
	QString _status;
	QString _settingsDirectory;
	QString _dataDirectory;
	QString _lastTransportStreamPath;
	QString _transponderSortColumn {QStringLiteral("frequencyKhz")};
	bool _transponderSortAscending {true};
	int _tunerConfigurationRevision {};
	QVariantList _audioPreferenceEntries;
	QStringList _audioPreferenceOrder;
	QVector<HardwareDecoderDevice> _hardwareDecoderDevices;
	QString _renderingDeviceId;
	// The applied channels, favourites and per-channel choices, with their files.
	std::unique_ptr<ChannelCatalog> _catalog;
	std::unique_ptr<TunerSettings> _tunerSettings;
	QSettings *_settings {};
	// Volume steps are stored once the user has stopped changing the volume.
	std::optional<int> _pendingViewerVolume;
	QTimer _viewerVolumeSaveTimer;
	ChannelListModel *_channelListModel {};
	ChannelListModel *_viewerChannelListModel {};
	ChannelListModel *_favouritesListModel {};
	std::unique_ptr<ChannelSessionData> _epgCache;
	std::unique_ptr<ChannelSearch> _channelSearch;
	std::unique_ptr<StreamChannelImport> _streamImport;
	std::unique_ptr<BouquetEditor> _bouquetEditor;
	// One list model per applied bouquet, for the channel pane.
	QVector<ChannelListModel *> _bouquetListModels;
	QVariantList _bouquets;
	QVariantList _bouquetMenuEntries;
	std::unique_ptr<PiconStore> _primaryPiconStore;
	std::unique_ptr<PiconStore> _secondaryPiconStore;
	bool _channelListEditing {};
	// The Channel Editor's unapplied changes and the state it started from.
	ChannelEditorStaging _channelEditor;
	bool _channelListHasPendingChanges {};
	bool _piconImportActive {};
	QHash<QString, QUrl> _resolvedPrimaryPicons;
	QHash<QString, QUrl> _resolvedSecondaryPicons;
	QVariantList _favouriteMenuEntries;
	int _primaryPiconCount {};
	int _secondaryPiconCount {};
	quint64 _piconResolutionRevision {};
	QString _activeChannelIdentity;
	QString _activeChannelName;
};
