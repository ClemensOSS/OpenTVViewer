cmake_minimum_required(VERSION 3.24)

project(OpenTVViewer VERSION 0.5.4 LANGUAGES C CXX)
add_compile_definitions(OPENTV_VERSION="${PROJECT_VERSION}")

include(CTest)
find_package(Iconv REQUIRED)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(opentv-core STATIC
	src/core/DvbText.cpp
	src/core/TeletextPage.cpp
	src/core/TsInspector.cpp
	src/dvb/SatelliteCable.cpp
)

target_include_directories(opentv-core
	PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		$<INSTALL_INTERFACE:include>
)

target_compile_features(opentv-core PUBLIC cxx_std_20)
target_link_libraries(opentv-core PUBLIC Iconv::Iconv)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(opentv-core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(UNIX AND NOT APPLE)
	find_path(DVBCSA_INCLUDE_DIR dvbcsa/dvbcsa.h REQUIRED)
	find_library(DVBCSA_LIBRARY dvbcsa REQUIRED)

	target_sources(opentv-core PRIVATE
		src/dvb/LinuxDvbDiscovery.cpp
		src/dvb/LinuxDvbTuner.cpp
	)
	target_compile_definitions(opentv-core PUBLIC OPENTV_HAS_LINUX_DVB=1)

	find_package(PkgConfig REQUIRED)
	pkg_check_modules(PLACEBO REQUIRED IMPORTED_TARGET libplacebo>=7.349)
	pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
	pkg_check_modules(
		GSTREAMER
		REQUIRED
		IMPORTED_TARGET
		gstreamer-1.0
		gstreamer-app-1.0
		gstreamer-gl-1.0
		gstreamer-video-1.0
	)
	pkg_check_modules(
		FFMPEG
		REQUIRED
		IMPORTED_TARGET
		libavcodec
		libavfilter
		libavformat
		libavutil
		libswresample
		libswscale
	)
	pkg_check_modules(
		ZVBI
		REQUIRED
		IMPORTED_TARGET
		zvbi-0.2
	)
endif()

find_package(Qt6 REQUIRED COMPONENTS Concurrent Core Gui LinguistTools Multimedia Network Qml Quick Sql)
if(UNIX AND NOT APPLE)
	find_package(Qt6 REQUIRED COMPONENTS OpenGL)
endif()

if(NOT QT6_IS_SHARED_LIBS_BUILD)
	message(FATAL_ERROR "OpenTVViewer requires a shared Qt build")
endif()

qt_standard_project_setup()
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

set_source_files_properties(
	src/app/qml/UiMetrics.qml
	PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)

qt_add_library(opentv-app STATIC
	src/app/AnalyzerTreeModel.cpp
	src/app/AnalyzerTreeModel.hpp
	src/app/ApplicationIdentity.cpp
	src/app/ApplicationIdentity.hpp
	src/app/AudioTrackSelection.cpp
	src/app/AudioTrackSelection.hpp
	src/app/AppController.cpp
	src/app/AppController.hpp
	src/app/ChannelListModel.cpp
	src/app/ChannelListModel.hpp
	src/app/Channel.cpp
	src/app/Channel.hpp
	src/app/ChannelStream.hpp
	src/app/BouquetEditor.cpp
	src/app/Bouquet.hpp
	src/app/BouquetEditor.hpp
	src/app/ChannelSearch.cpp
	src/app/ChannelSearch.hpp
	src/app/TunerSettings.cpp
	src/app/TunerSettings.hpp
	src/app/ChannelScanner.cpp
	src/app/ChannelScanner.hpp
	src/app/ChannelCatalog.cpp
	src/app/ChannelCatalog.hpp
	src/app/ChannelUserDataStore.cpp
	src/app/ChannelUserDataStore.hpp
	src/app/Enigma2ChannelDatabase.cpp
	src/app/Enigma2ChannelDatabase.hpp
	src/app/EpgCache.cpp
	src/app/EpgCache.hpp
	src/app/ChannelSessionData.cpp
	src/app/ChannelSessionData.hpp
	src/app/HardwareDecoderDevice.cpp
	src/app/HardwareDecoderDevice.hpp
	src/app/Logging.cpp
	src/app/Logging.hpp
	src/app/LocalizationManager.cpp
	src/app/LocalizationManager.hpp
	src/app/PidTableModel.cpp
	src/app/PidTableModel.hpp
	src/app/PiconStore.cpp
	src/app/PiconStore.hpp
	src/app/QtPlatformSelection.cpp
	src/app/QtPlatformSelection.hpp
	src/app/RenderingDevice.cpp
	src/app/RenderingDevice.hpp
	src/app/SatelliteDatabaseParser.cpp
	src/app/SatelliteDatabaseParser.hpp
	src/app/SingleInstanceGuard.cpp
	src/app/SingleInstanceGuard.hpp
	src/app/StreamChannels.cpp
	src/app/StreamChannels.hpp
	src/app/HttpTransportStream.cpp
	src/app/HttpTransportStream.hpp
	src/app/StreamChannelImport.cpp
	src/app/StreamChannelImport.hpp
	src/app/SubtitleTrackSelection.cpp
	src/app/SubtitleTrackSelection.hpp
	src/app/SystemMemoryInfo.cpp
	src/app/SystemMemoryInfo.hpp
	src/app/UiAppearance.cpp
	src/app/UiAppearance.hpp
)
target_include_directories(opentv-app PUBLIC src/app)
target_link_libraries(
	opentv-app
	PUBLIC Qt6::Concurrent Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql opentv-core
	PRIVATE Qt6::Quick
)
if(UNIX AND NOT APPLE)
	target_link_libraries(opentv-app PRIVATE PkgConfig::EGL)
endif()

qt_add_executable(opentv-inspector
	src/app/main.cpp
	src/app/InspectorController.cpp
	src/app/InspectorController.hpp
	src/cli/InspectorCli.cpp
	src/cli/InspectorCli.hpp
)
qt_add_qml_module(opentv-inspector
	URI OpenTVViewer
	VERSION 1.0
	# QML plugins are runtime dependencies of the required shared Qt build.
	NO_IMPORT_SCAN
	QML_FILES
		src/app/qml/LicenseDialog.qml
		src/app/qml/WindowCloseGuard.qml
		src/app/qml/AudioPreferencesSettingsPage.qml
		src/app/qml/ConditionalAccessSettingsPage.qml
		src/app/qml/DesktopFolderDialog.qml
		src/app/qml/DesktopScrollBar.qml
		src/app/qml/ReorderableListView.qml
		src/app/qml/DisplayBackendSettingsPage.qml
		src/app/qml/DvbSubtitleSettingsPage.qml
		src/app/qml/ChannelPaneSettingsPage.qml
		src/app/qml/ChannelProgrammeToolTip.qml
		src/app/qml/InterfaceSettingsPage.qml
		src/app/qml/LoggingSettingsPage.qml
		src/app/qml/Main.qml
		src/app/qml/MetadataSettingsPage.qml
		src/app/qml/PlaybackSettingsPage.qml
		src/app/qml/ProgrammeOverlayPanel.qml
		src/app/qml/ProgrammeOverlaySettingsPage.qml
		src/app/qml/SatelliteDatabaseSettingsPage.qml
		src/app/qml/SettingsColorButton.qml
		src/app/qml/SettingsComboBox.qml
		src/app/qml/SettingsDraft.qml
		src/app/qml/SettingsPageScrollView.qml
		src/app/qml/SettingsWindow.qml
		src/app/qml/StorageSettingsPage.qml
		src/app/qml/SubtitleSettingsPage.qml
		src/app/qml/SubtitleSelectionSettingsPage.qml
		src/app/qml/TimeshiftSettingsPage.qml
		src/app/qml/RecordingSettingsPage.qml
		src/app/qml/TunerSettingsPage.qml
		src/app/qml/UiMetrics.qml
		src/app/qml/VideotextSettingsPage.qml
)
target_link_libraries(opentv-inspector PRIVATE Qt6::Qml Qt6::Quick opentv-app)
qt_add_resources(
	opentv-inspector
	"opentv-inspector-icons"
	PREFIX
		"/icons"
	BASE
		"assets/icons"
	FILES
		assets/icons/opentvviewer.png
)

qt_add_executable(opentv-viewer
	src/viewer/main.cpp
	src/playback/FFmpegPlaybackBackend.cpp
	src/playback/FFmpegPlaybackBackend.hpp
	src/playback/DvbSubtitleDecoder.cpp
	src/playback/DvbSubtitleDecoder.hpp
	src/playback/FfmpegVideoItem.cpp
	src/playback/FfmpegVideoItem.hpp
	src/playback/GStreamerPlaybackBackend.cpp
	src/playback/GStreamerPlaybackBackend.hpp
	src/playback/OscamManager.cpp
	src/playback/OscamManager.hpp
	src/playback/PlaybackBackend.hpp
	src/playback/PlaybackBackendTypes.hpp
	src/playback/PlaybackController.cpp
	src/playback/PlaybackController.hpp
	src/playback/PlaybackResourceMonitor.cpp
	src/playback/PlaybackDiagnosticsReport.cpp
	src/playback/PlaybackDiagnosticsReport.hpp
	src/playback/PlaybackResourceMonitor.hpp
	src/playback/PlaybackVideoOutput.cpp
	src/playback/PlaybackVideoOutput.hpp
	src/playback/SubtitleCue.hpp
	src/playback/SubtitleItem.cpp
	src/playback/SubtitleItem.hpp
	src/playback/SubtitleStreamEngine.cpp
	src/playback/SubtitleStreamEngine.hpp
	src/playback/TeletextSubtitleDecoder.cpp
	src/playback/TeletextSubtitleDecoder.hpp
	src/playback/VideotextSession.cpp
	src/playback/VideotextSession.hpp
	src/playback/TeletextPageCache.cpp
	src/playback/TeletextPageCache.hpp
	src/playback/TeletextSlicer.hpp
	src/playback/TransportStreamSubtitleExtractor.cpp
	src/playback/TransportStreamSubtitleExtractor.hpp
	src/playback/TransportStreamPidFilter.cpp
	src/playback/TransportStreamPidFilter.hpp
	src/playback/TimeshiftSave.cpp
	src/playback/TimeshiftSave.hpp
	src/playback/TimeshiftBuffer.cpp
	src/playback/TimeshiftBuffer.hpp
	src/playback/TransportStreamFileWriter.cpp
	src/playback/TransportStreamFileWriter.hpp
	src/playback/MediaFileProbe.cpp
	src/playback/MediaFileProbe.hpp
	src/playback/MatroskaRecordingWriter.cpp
	src/playback/MatroskaRecordingWriter.hpp
	src/playback/RecordingWriter.hpp
	src/playback/VideotextImageProvider.cpp
	src/playback/VideotextImageProvider.hpp
	src/viewer/ViewerSession.cpp
	src/viewer/ViewerSession.hpp
	src/viewer/ViewerWindowManager.cpp
	src/viewer/ViewerWindowManager.hpp
	src/viewer/ViewerWindowState.cpp
	src/viewer/ViewerWindowState.hpp
)
qt_add_qml_module(opentv-viewer
	URI OpenTVViewer.Viewer
	VERSION 1.0
	# QML plugins are runtime dependencies of the required shared Qt build.
	NO_IMPORT_SCAN
	QML_FILES
		src/app/qml/LicenseDialog.qml
		src/app/qml/WindowCloseGuard.qml
		src/app/qml/AudioPreferencesSettingsPage.qml
		src/app/qml/ConditionalAccessSettingsPage.qml
		src/app/qml/DesktopFolderDialog.qml
		src/app/qml/DesktopScrollBar.qml
		src/app/qml/ReorderableListView.qml
		src/app/qml/DisplayBackendSettingsPage.qml
		src/app/qml/DvbSubtitleSettingsPage.qml
		src/app/qml/ChannelPaneSettingsPage.qml
		src/app/qml/ChannelProgrammeToolTip.qml
		src/app/qml/InterfaceSettingsPage.qml
		src/app/qml/LoggingSettingsPage.qml
		src/app/qml/MetadataSettingsPage.qml
		src/app/qml/PlaybackSettingsPage.qml
		src/app/qml/ProgrammeOverlayPanel.qml
		src/app/qml/ProgrammeOverlaySettingsPage.qml
		src/app/qml/SatelliteDatabaseSettingsPage.qml
		src/app/qml/SettingsColorButton.qml
		src/app/qml/SettingsComboBox.qml
		src/app/qml/SettingsDraft.qml
		src/app/qml/SettingsPageScrollView.qml
		src/app/qml/StorageSettingsPage.qml
		src/app/qml/SubtitleSettingsPage.qml
		src/app/qml/SubtitleSelectionSettingsPage.qml
		src/app/qml/UiMetrics.qml
		src/app/qml/VideotextSettingsPage.qml
		src/viewer/qml/Viewer.qml
		src/viewer/qml/AudioTrackMenu.qml
		src/viewer/qml/SubtitleTrackMenu.qml
		src/viewer/qml/CopyIcon.qml
		src/viewer/qml/PlaybackDiagnosticsOverlay.qml
		src/viewer/qml/PlaybackSurface.qml
		src/viewer/qml/PinIcon.qml
		src/viewer/qml/ProgrammeCurrentCard.qml
		src/viewer/qml/ProgrammeDetailsOverlay.qml
		src/viewer/qml/ProgrammeOverlay.qml
		src/viewer/qml/MediaInfoOverlay.qml
		src/viewer/qml/ProgrammeSchedule.qml
		src/viewer/qml/ViewerMenuChrome.qml
		src/viewer/qml/ViewerMenuFactory.qml
		src/viewer/qml/ViewerInputState.qml
		src/viewer/qml/ViewerContextMenu.qml
		src/viewer/qml/ViewerFileMenu.qml
		src/viewer/qml/ViewerChannelMenu.qml
		src/viewer/qml/ViewerFavouritesMenu.qml
		src/viewer/qml/ViewerViewMenu.qml
		src/viewer/qml/ViewerSettingsMenu.qml
		src/viewer/qml/ViewerPlaybackMenu.qml
		src/viewer/qml/ViewerHelpMenu.qml
		src/viewer/qml/ViewerOverlayLayer.qml
		src/viewer/qml/ViewerFavouritesPane.qml
		src/viewer/qml/TimeshiftOverlay.qml
		src/viewer/qml/TransportIcon.qml
		src/viewer/qml/SaveTimeshiftDialog.qml
		src/viewer/qml/TeletextPageEntry.qml
		src/viewer/qml/VideotextView.qml
		src/viewer/qml/VideotextWindow.qml
		src/viewer/qml/VolumeOverlay.qml
		src/viewer/qml/ChannelListWindow.qml
		src/viewer/qml/ChannelSearchWindow.qml
		src/viewer/qml/StreamImportPage.qml
		src/viewer/qml/BouquetEditorWindow.qml
		src/viewer/qml/BouquetIcon.qml
		src/viewer/qml/BouquetSymbolPicker.qml
		src/viewer/qml/KeyboardShortcutsOverlay.qml
		src/app/qml/SettingsWindow.qml
		src/app/qml/TimeshiftSettingsPage.qml
		src/app/qml/RecordingSettingsPage.qml
		src/app/qml/TunerSettingsPage.qml
)
target_link_libraries(
	opentv-viewer
	PRIVATE
		Qt6::Multimedia
		Qt6::Network
		Qt6::Qml
		Qt6::Quick
		opentv-app
)
qt_add_resources(
	opentv-viewer
	"opentv-viewer-icons"
	PREFIX
		"/icons"
	BASE
		"assets/icons"
	FILES
		assets/icons/opentvviewer.png
)
if(UNIX AND NOT APPLE)
	target_sources(
		opentv-viewer
		PRIVATE
			src/playback/DvbCsaDescrambler.cpp
			src/playback/RecordingManager.cpp
			src/playback/RecordingManager.hpp
			src/playback/ServiceStream.cpp
			src/playback/ServiceStream.hpp
			src/playback/TunerPool.cpp
			src/playback/TunerPool.hpp
			src/playback/LiveInput.cpp
			src/playback/LiveInput.hpp
			src/playback/LiveLease.hpp
			src/playback/NetworkStreamPool.cpp
			src/playback/NetworkStreamPool.hpp
			src/playback/DvbCsaDescrambler.hpp
			src/playback/OscamDvbApiClient.cpp
			src/playback/OscamDvbApiClient.hpp
			src/playback/SocketIo.cpp
			src/playback/SocketIo.hpp
	)
	target_include_directories(
		opentv-viewer
		PRIVATE
			${DVBCSA_INCLUDE_DIR}
	)
	target_compile_definitions(
		opentv-viewer
		PRIVATE
			OPENTV_HAS_FFMPEG=1
			OPENTV_HAS_GSTREAMER=1
			OPENTV_HAS_ZVBI=1
			OPENTV_HAS_GPU_VIDEO=1
	)
	target_link_libraries(
		opentv-viewer
		PRIVATE
			PkgConfig::FFMPEG
			PkgConfig::GSTREAMER
			PkgConfig::ZVBI
			${CMAKE_DL_LIBS}
			${DVBCSA_LIBRARY}
	)
	target_sources(opentv-viewer PRIVATE
		src/playback/FfmpegGpuVideoItem.cpp
		src/playback/FfmpegGpuVideoItem.hpp
		src/playback/PlaceboRenderer.cpp
		src/playback/DmaBufPlaneBridge.cpp
		src/playback/PlaceboRenderer.hpp
		src/playback/PlaceboLibav.c
		src/playback/GStreamerPostProcessing.cpp
	)
	target_link_libraries(opentv-viewer PRIVATE PkgConfig::PLACEBO PkgConfig::EGL Qt6::OpenGL)
endif()

if(BUILD_TESTING)
	find_package(Qt6 REQUIRED COMPONENTS QuickTest)
	add_executable(opentv-viewer-menu-tests tests/ViewerMenuTests.cpp)
	target_link_libraries(opentv-viewer-menu-tests PRIVATE Qt6::QuickTest)
	qt_add_qml_module(opentv-viewer-menu-tests
		URI OpenTVViewerTests
		QML_FILES
			src/app/qml/LicenseDialog.qml
			src/app/qml/UiMetrics.qml
			src/app/qml/DesktopFolderDialog.qml
			src/app/qml/DesktopScrollBar.qml
			src/app/qml/ReorderableListView.qml
			src/app/qml/ChannelProgrammeToolTip.qml
			src/app/qml/SettingsComboBox.qml
			src/app/qml/SettingsPageScrollView.qml
			src/app/qml/PlaybackSettingsPage.qml
			src/app/qml/AudioPreferencesSettingsPage.qml
			src/app/qml/SettingsDraft.qml
			src/app/qml/TunerSettingsPage.qml
			src/viewer/qml/BouquetEditorWindow.qml
			src/viewer/qml/BouquetIcon.qml
			src/viewer/qml/BouquetSymbolPicker.qml
			src/viewer/qml/StreamImportPage.qml
			src/viewer/qml/PinIcon.qml
			src/viewer/qml/ViewerFavouritesPane.qml
			src/viewer/qml/ViewerOverlayLayer.qml
			src/viewer/qml/ProgrammeOverlay.qml
			src/viewer/qml/ProgrammeDetailsOverlay.qml
			src/viewer/qml/ProgrammeCurrentCard.qml
			src/viewer/qml/ProgrammeSchedule.qml
			src/viewer/qml/MediaInfoOverlay.qml
			src/viewer/qml/TimeshiftOverlay.qml
			src/viewer/qml/TransportIcon.qml
			src/viewer/qml/KeyboardShortcutsOverlay.qml
			src/viewer/qml/PlaybackDiagnosticsOverlay.qml
			src/viewer/qml/CopyIcon.qml
	)
	target_compile_definitions(opentv-viewer-menu-tests PRIVATE
		QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests"
	)
	add_test(NAME opentv-viewer-menu-tests COMMAND opentv-viewer-menu-tests)
	set_tests_properties(opentv-viewer-menu-tests PROPERTIES
		ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_CONTROLS_STYLE=Fusion"
	)

	add_executable(opentv-core-tests tests/TsInspectorTests.cpp)
	target_link_libraries(opentv-core-tests PRIVATE opentv-core)
	add_test(NAME opentv-core-tests COMMAND opentv-core-tests)

	add_executable(opentv-satellite-cable-tests tests/SatelliteCableTests.cpp)
	target_link_libraries(opentv-satellite-cable-tests PRIVATE opentv-core)
	add_test(NAME opentv-satellite-cable-tests COMMAND opentv-satellite-cable-tests)

	add_executable(opentv-tuner-settings-tests
		tests/TunerSettingsTests.cpp
		src/app/TunerSettings.cpp
		src/app/TunerSettings.hpp
	)
	target_include_directories(opentv-tuner-settings-tests PRIVATE src/app)
	target_link_libraries(opentv-tuner-settings-tests PRIVATE opentv-core Qt6::Core)
	add_test(NAME opentv-tuner-settings-tests COMMAND opentv-tuner-settings-tests)

	add_executable(opentv-stream-channels-tests
		tests/StreamChannelsTests.cpp
		src/app/Channel.cpp
		src/app/HttpTransportStream.cpp
		src/app/StreamChannels.cpp
	)
	target_include_directories(opentv-stream-channels-tests PRIVATE src/app)
	target_link_libraries(opentv-stream-channels-tests PRIVATE opentv-core Qt6::Core Qt6::Network)
	add_test(NAME opentv-stream-channels-tests COMMAND opentv-stream-channels-tests)

	add_executable(opentv-pid-model-tests
		tests/PidTableModelTests.cpp
		src/app/PidTableModel.cpp
	)
	target_include_directories(opentv-pid-model-tests PRIVATE src/app)
	target_link_libraries(opentv-pid-model-tests PRIVATE Qt6::Core opentv-core)
	add_test(NAME opentv-pid-model-tests COMMAND opentv-pid-model-tests)

	add_executable(
		opentv-satellite-database-parser-tests
		tests/SatelliteDatabaseParserTests.cpp
	)
	target_include_directories(
		opentv-satellite-database-parser-tests
		PRIVATE
			src/app
	)
	target_link_libraries(
		opentv-satellite-database-parser-tests
		PRIVATE
			opentv-app
	)
	add_test(
		NAME opentv-satellite-database-parser-tests
		COMMAND opentv-satellite-database-parser-tests
	)

	add_executable(opentv-analyzer-tree-model-tests
		tests/AnalyzerTreeModelTests.cpp
	)
	target_include_directories(
		opentv-analyzer-tree-model-tests
		PRIVATE
			src/app
	)
	target_link_libraries(
		opentv-analyzer-tree-model-tests
		PRIVATE
			opentv-app
	)
	add_test(
		NAME opentv-analyzer-tree-model-tests
		COMMAND opentv-analyzer-tree-model-tests
	)

	add_executable(opentv-channel-model-tests
		tests/ChannelListModelTests.cpp
		src/app/Channel.cpp
		src/app/ChannelListModel.cpp
		src/app/AudioTrackSelection.cpp
	)
	target_include_directories(opentv-channel-model-tests PRIVATE src/app)
	target_link_libraries(opentv-channel-model-tests PRIVATE opentv-core Qt6::Core)
	add_test(NAME opentv-channel-model-tests COMMAND opentv-channel-model-tests)

	add_executable(opentv-picon-store-tests tests/PiconStoreTests.cpp)
	target_include_directories(opentv-picon-store-tests PRIVATE src/app)
	target_link_libraries(opentv-picon-store-tests PRIVATE opentv-app)
	add_test(NAME opentv-picon-store-tests COMMAND opentv-picon-store-tests)

	add_executable(opentv-audio-selection-tests
		tests/AudioTrackSelectionTests.cpp
		src/app/AudioTrackSelection.cpp
	)
	target_include_directories(opentv-audio-selection-tests PRIVATE src/app)
	target_link_libraries(opentv-audio-selection-tests PRIVATE Qt6::Core)
	add_test(NAME opentv-audio-selection-tests COMMAND opentv-audio-selection-tests)

	add_executable(opentv-subtitle-selection-tests
		tests/SubtitleTrackSelectionTests.cpp
		src/app/SubtitleTrackSelection.cpp
	)
	target_include_directories(opentv-subtitle-selection-tests PRIVATE src/app)
	target_link_libraries(opentv-subtitle-selection-tests PRIVATE Qt6::Core)
	add_test(
		NAME opentv-subtitle-selection-tests
		COMMAND opentv-subtitle-selection-tests
	)

	add_executable(opentv-app-controller-channel-tests
		tests/AppControllerChannelTests.cpp
	)
	target_include_directories(opentv-app-controller-channel-tests PRIVATE src/app)
	target_link_libraries(opentv-app-controller-channel-tests PRIVATE opentv-app)
	add_test(NAME opentv-app-controller-channel-tests COMMAND opentv-app-controller-channel-tests)
	add_executable(opentv-channel-responsiveness-tests tests/ChannelResponsivenessTests.cpp)
	target_include_directories(opentv-channel-responsiveness-tests PRIVATE src/app)
	target_link_libraries(opentv-channel-responsiveness-tests PRIVATE opentv-app)
	add_test(NAME opentv-channel-responsiveness-tests COMMAND opentv-channel-responsiveness-tests)
	set_tests_properties(opentv-channel-responsiveness-tests PROPERTIES TIMEOUT 15)
	add_executable(opentv-channel-session-data-tests tests/ChannelSessionDataTests.cpp)
	target_link_libraries(opentv-channel-session-data-tests PRIVATE opentv-app)
	add_test(NAME opentv-channel-session-data-tests COMMAND opentv-channel-session-data-tests)
	set_tests_properties(opentv-channel-session-data-tests PROPERTIES TIMEOUT 15)

	add_executable(opentv-channel-scanner-tests
		tests/ChannelScannerTests.cpp
	)
	target_include_directories(opentv-channel-scanner-tests PRIVATE src/app)
	target_link_libraries(opentv-channel-scanner-tests PRIVATE opentv-app)
	add_test(NAME opentv-channel-scanner-tests COMMAND opentv-channel-scanner-tests)

	add_executable(opentv-qt-platform-selection-tests
		tests/QtPlatformSelectionTests.cpp
	)
	target_include_directories(opentv-qt-platform-selection-tests PRIVATE src/app)
	target_link_libraries(opentv-qt-platform-selection-tests PRIVATE opentv-app)
	add_test(
		NAME opentv-qt-platform-selection-tests
		COMMAND opentv-qt-platform-selection-tests
	)

	add_executable(opentv-hardware-decoder-device-tests tests/HardwareDecoderDeviceTests.cpp)
	target_link_libraries(opentv-hardware-decoder-device-tests PRIVATE opentv-app Qt6::Quick Qt6::Test)
	add_test(NAME opentv-hardware-decoder-device-tests COMMAND opentv-hardware-decoder-device-tests)
	set_tests_properties(opentv-hardware-decoder-device-tests PROPERTIES
		ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)

	add_executable(opentv-logging-tests
		tests/LoggingTests.cpp
		src/app/Logging.cpp
	)
	target_include_directories(opentv-logging-tests PRIVATE src/app)
	target_link_libraries(opentv-logging-tests PRIVATE Qt6::Core)
	add_test(NAME opentv-logging-tests COMMAND opentv-logging-tests)

	add_executable(opentv-epg-cache-tests
		tests/EpgCacheTests.cpp
	)
	target_include_directories(opentv-epg-cache-tests PRIVATE src/app)
	target_link_libraries(opentv-epg-cache-tests PRIVATE opentv-app)
	add_test(NAME opentv-epg-cache-tests COMMAND opentv-epg-cache-tests)

	add_executable(opentv-oscam-manager-tests
		tests/OscamManagerTests.cpp
		src/playback/OscamManager.cpp
		src/playback/OscamManager.hpp
	)
	target_include_directories(
		opentv-oscam-manager-tests
		PRIVATE
			src/app
			src/playback
	)
	target_link_libraries(
		opentv-oscam-manager-tests
		PRIVATE
			Qt6::Core
			opentv-app
	)
	add_test(NAME opentv-oscam-manager-tests COMMAND opentv-oscam-manager-tests)

	add_executable(opentv-ts-pid-filter-tests
		tests/TransportStreamPidFilterTests.cpp
		src/playback/TransportStreamPidFilter.cpp
		src/playback/TransportStreamSubtitleExtractor.cpp
	)
	target_include_directories(opentv-ts-pid-filter-tests PRIVATE src/playback)
	target_link_libraries(opentv-ts-pid-filter-tests PRIVATE opentv-core)
	add_test(
		NAME opentv-ts-pid-filter-tests
		COMMAND opentv-ts-pid-filter-tests
	)

	add_executable(opentv-subtitle-item-tests
		tests/SubtitleItemTests.cpp
		src/playback/SubtitleItem.cpp
		src/playback/SubtitleItem.hpp
	)
	target_include_directories(opentv-subtitle-item-tests PRIVATE src/playback)
	target_link_libraries(opentv-subtitle-item-tests PRIVATE Qt6::Quick)
	add_test(
		NAME opentv-subtitle-item-tests
		COMMAND opentv-subtitle-item-tests
	)
	set_tests_properties(
		opentv-subtitle-item-tests
		PROPERTIES
			ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
	)

	if(UNIX AND NOT APPLE)
		add_executable(opentv-teletext-subtitle-decoder-tests
			tests/TeletextSubtitleDecoderTests.cpp
			src/playback/DvbSubtitleDecoder.cpp
			src/playback/DvbSubtitleDecoder.hpp
			src/playback/SubtitleStreamEngine.cpp
			src/playback/SubtitleStreamEngine.hpp
			src/playback/TeletextSubtitleDecoder.cpp
			src/playback/TeletextSubtitleDecoder.hpp
			src/playback/TeletextPageCache.cpp
			src/playback/TeletextPageCache.hpp
			src/playback/TeletextSlicer.hpp
			src/playback/TransportStreamSubtitleExtractor.cpp
			src/playback/TransportStreamSubtitleExtractor.hpp
		)
		target_include_directories(
			opentv-teletext-subtitle-decoder-tests
			PRIVATE
				src/playback
		)
		target_compile_definitions(
			opentv-teletext-subtitle-decoder-tests
			PRIVATE
				OPENTV_HAS_FFMPEG=1
				OPENTV_HAS_ZVBI=1
		)
		target_link_libraries(
			opentv-teletext-subtitle-decoder-tests
			PRIVATE
				opentv-core
				Qt6::Core
				Qt6::Gui
				PkgConfig::FFMPEG
				PkgConfig::ZVBI
		)
		add_test(
			NAME opentv-teletext-subtitle-decoder-tests
			COMMAND opentv-teletext-subtitle-decoder-tests
		)
	endif()

	add_executable(opentv-timeshift-buffer-tests
		tests/TimeshiftBufferTests.cpp
		src/app/SystemMemoryInfo.cpp
		src/app/SystemMemoryInfo.hpp
		src/playback/TimeshiftBuffer.cpp
		src/playback/TimeshiftBuffer.hpp
	)
	target_include_directories(
		opentv-timeshift-buffer-tests
		PRIVATE
			src/app
			src/playback
	)
	target_link_libraries(opentv-timeshift-buffer-tests PRIVATE Qt6::Core)
	add_test(
		NAME opentv-timeshift-buffer-tests
		COMMAND opentv-timeshift-buffer-tests
	)

	add_executable(opentv-ts-file-writer-tests
		tests/TransportStreamFileWriterTests.cpp
		src/playback/TransportStreamFileWriter.cpp
		src/playback/TransportStreamFileWriter.hpp
	)
	target_include_directories(
		opentv-ts-file-writer-tests
		PRIVATE
			src/playback
	)
	target_link_libraries(opentv-ts-file-writer-tests PRIVATE Qt6::Core)
	add_test(
		NAME opentv-ts-file-writer-tests
		COMMAND opentv-ts-file-writer-tests
	)

	if(UNIX AND NOT APPLE)
		add_test(NAME opentv-viewer-last-channel-tests
			COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/ViewerLastChannelTests.sh"
				$<TARGET_FILE:opentv-viewer>)
		set_tests_properties(opentv-viewer-last-channel-tests PROPERTIES
			SKIP_RETURN_CODE 77 TIMEOUT 30)

		add_executable(opentv-dvbcsa-tests
			tests/DvbCsaDescramblerTests.cpp
			src/playback/DvbCsaDescrambler.cpp
			src/playback/DvbCsaDescrambler.hpp
		)
		target_include_directories(
			opentv-dvbcsa-tests
			PRIVATE
				src/playback
				${DVBCSA_INCLUDE_DIR}
		)
		target_link_libraries(
			opentv-dvbcsa-tests
			PRIVATE
				${CMAKE_DL_LIBS}
				${DVBCSA_LIBRARY}
		)
		add_test(NAME opentv-dvbcsa-tests COMMAND opentv-dvbcsa-tests)
		add_executable(opentv-linux-dvb-session-tests tests/LinuxDvbSessionTests.cpp)
		target_link_libraries(opentv-linux-dvb-session-tests PRIVATE opentv-core)
		target_link_options(opentv-linux-dvb-session-tests PRIVATE
			-Wl,--wrap=open,--wrap=close,--wrap=ioctl,--wrap=poll,--wrap=read
		)
		add_test(NAME opentv-linux-dvb-session-tests COMMAND opentv-linux-dvb-session-tests)
		set_tests_properties(opentv-linux-dvb-session-tests PROPERTIES TIMEOUT 10)

		add_executable(opentv-oscam-dvbapi-tests
			tests/OscamDvbApiClientTests.cpp
			src/playback/DvbCsaDescrambler.cpp
			src/playback/DvbCsaDescrambler.hpp
			src/playback/OscamDvbApiClient.cpp
			src/playback/OscamDvbApiClient.hpp
			src/playback/SocketIo.cpp
		)
		target_include_directories(
			opentv-oscam-dvbapi-tests
			PRIVATE
				src/playback
				${DVBCSA_INCLUDE_DIR}
		)
		target_link_libraries(
			opentv-oscam-dvbapi-tests
			PRIVATE
				Qt6::Core
				${CMAKE_DL_LIBS}
				${DVBCSA_LIBRARY}
		)
		add_test(
			NAME opentv-oscam-dvbapi-tests
			COMMAND opentv-oscam-dvbapi-tests
		)
		add_executable(opentv-service-stream-tests
			tests/ServiceStreamTests.cpp
			src/playback/ServiceStream.cpp
			src/playback/TransportStreamPidFilter.cpp
			src/playback/DvbCsaDescrambler.cpp
			src/playback/OscamDvbApiClient.cpp
			src/playback/SocketIo.cpp
		)
		target_include_directories(opentv-service-stream-tests
			PRIVATE src/playback ${DVBCSA_INCLUDE_DIR})
		target_link_libraries(opentv-service-stream-tests
			PRIVATE opentv-core Qt6::Core ${CMAKE_DL_LIBS} ${DVBCSA_LIBRARY})
		add_test(NAME opentv-service-stream-tests COMMAND opentv-service-stream-tests)
		add_executable(opentv-tuner-pool-cable-tests
			tests/TunerPoolCableTests.cpp
			src/playback/TunerPool.cpp
			src/playback/ServiceStream.cpp
			src/playback/TransportStreamPidFilter.cpp
			src/playback/DvbCsaDescrambler.cpp
			src/playback/OscamDvbApiClient.cpp
			src/playback/SocketIo.cpp
		)
		target_include_directories(opentv-tuner-pool-cable-tests
			PRIVATE src/playback ${DVBCSA_INCLUDE_DIR})
		target_link_libraries(opentv-tuner-pool-cable-tests
			PRIVATE opentv-core Qt6::Core ${CMAKE_DL_LIBS} ${DVBCSA_LIBRARY})
		target_link_options(opentv-tuner-pool-cable-tests PRIVATE
			-Wl,--wrap=open,--wrap=close,--wrap=ioctl,--wrap=poll,--wrap=read
		)
		add_test(NAME opentv-tuner-pool-cable-tests COMMAND opentv-tuner-pool-cable-tests)
		set_tests_properties(opentv-tuner-pool-cable-tests PROPERTIES TIMEOUT 30)
		set_tests_properties(opentv-service-stream-tests PROPERTIES TIMEOUT 20)
		set_tests_properties(
			opentv-oscam-dvbapi-tests
			PROPERTIES
				SKIP_RETURN_CODE 77
		)
		add_executable(opentv-socket-io-tests
			tests/SocketIoTests.cpp
			src/playback/SocketIo.cpp
		)
		target_include_directories(opentv-socket-io-tests PRIVATE src/playback)
		target_link_options(opentv-socket-io-tests PRIVATE
			-Wl,--wrap=connect,--wrap=fcntl,--wrap=poll,--wrap=getsockopt
			-Wl,--wrap=send,--wrap=shutdown
		)
		add_test(NAME opentv-socket-io-tests COMMAND opentv-socket-io-tests)
		set_tests_properties(opentv-socket-io-tests PROPERTIES TIMEOUT 10)
	endif()

	add_executable(opentv-playback-queue-tests tests/PlaybackQueueTests.cpp)
	target_include_directories(opentv-playback-queue-tests PRIVATE src/playback)
	target_link_libraries(opentv-playback-queue-tests PRIVATE Qt6::Gui)
	add_test(NAME opentv-playback-queue-tests COMMAND opentv-playback-queue-tests)
	add_executable(opentv-playback-timeline-tests tests/PlaybackTimelineTests.cpp)
	target_include_directories(opentv-playback-timeline-tests PRIVATE src/playback)
	add_test(NAME opentv-playback-timeline-tests COMMAND opentv-playback-timeline-tests)
	add_executable(opentv-playback-diagnostics-report-tests
		tests/PlaybackDiagnosticsReportTests.cpp
		src/playback/PlaybackDiagnosticsReport.cpp)
	target_include_directories(opentv-playback-diagnostics-report-tests PRIVATE src/playback src/app)
	target_link_libraries(opentv-playback-diagnostics-report-tests PRIVATE Qt6::Core)
	add_test(NAME opentv-playback-diagnostics-report-tests COMMAND opentv-playback-diagnostics-report-tests)
	add_executable(opentv-live-recovery-policy-tests tests/LiveRecoveryPolicyTests.cpp)
	target_include_directories(opentv-live-recovery-policy-tests PRIVATE src/playback)
	add_test(NAME opentv-live-recovery-policy-tests COMMAND opentv-live-recovery-policy-tests)
	add_executable(opentv-video-random-access-tests tests/VideoRandomAccessTests.cpp)
	target_include_directories(opentv-video-random-access-tests PRIVATE src/playback)
	add_test(NAME opentv-video-random-access-tests COMMAND opentv-video-random-access-tests)
	add_executable(opentv-playback-audio-state-tests tests/PlaybackAudioStateTests.cpp)
	target_include_directories(opentv-playback-audio-state-tests PRIVATE src/playback)
	target_link_libraries(opentv-playback-audio-state-tests PRIVATE Qt6::Core)
	add_test(NAME opentv-playback-audio-state-tests COMMAND opentv-playback-audio-state-tests)
	set_tests_properties(opentv-playback-audio-state-tests PROPERTIES TIMEOUT 10)
	add_executable(opentv-seek-preview-tests tests/SeekPreviewTests.cpp
		src/playback/PlaybackVideoOutput.cpp src/playback/PlaybackVideoOutput.hpp
		src/playback/FfmpegVideoItem.cpp src/playback/FfmpegVideoItem.hpp
		src/playback/SubtitleItem.cpp src/playback/SubtitleItem.hpp)
	target_include_directories(opentv-seek-preview-tests PRIVATE src/playback)
	target_link_libraries(opentv-seek-preview-tests PRIVATE opentv-app Qt6::Quick Qt6::Test)
	target_compile_definitions(opentv-seek-preview-tests PRIVATE OPENTV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
	add_test(NAME opentv-seek-preview-tests COMMAND opentv-seek-preview-tests)
	set_tests_properties(opentv-seek-preview-tests PROPERTIES
		ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
	add_executable(opentv-ffmpeg-video-item-tests
		tests/FfmpegVideoItemTests.cpp
		src/playback/FfmpegVideoItem.cpp
		src/playback/FfmpegVideoItem.hpp
	)
	target_include_directories(opentv-ffmpeg-video-item-tests PRIVATE src/playback)
	target_link_libraries(opentv-ffmpeg-video-item-tests PRIVATE Qt6::Quick Qt6::Test)
	if(TARGET PkgConfig::PLACEBO)
		target_sources(opentv-ffmpeg-video-item-tests PRIVATE
			src/playback/FfmpegGpuVideoItem.cpp src/playback/FfmpegGpuVideoItem.hpp
			src/playback/PlaceboRenderer.cpp src/playback/DmaBufPlaneBridge.cpp src/playback/PlaceboLibav.c)
		target_compile_definitions(opentv-ffmpeg-video-item-tests PRIVATE OPENTV_HAS_GPU_VIDEO=1)
		target_link_libraries(opentv-ffmpeg-video-item-tests PRIVATE
			PkgConfig::PLACEBO PkgConfig::EGL PkgConfig::FFMPEG Qt6::OpenGL)
	endif()
	add_test(NAME opentv-ffmpeg-video-item-tests COMMAND opentv-ffmpeg-video-item-tests)
	set_tests_properties(opentv-ffmpeg-video-item-tests PROPERTIES
		ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
	)
	if(TARGET PkgConfig::FFMPEG)
		add_executable(opentv-gpu-renderer-tests
			tests/GpuRendererTests.cpp
			src/playback/PlaceboRenderer.cpp
			src/playback/DmaBufPlaneBridge.cpp
			src/playback/PlaceboLibav.c
		)
		target_include_directories(opentv-gpu-renderer-tests PRIVATE src/playback)
		target_link_libraries(opentv-gpu-renderer-tests PRIVATE
			PkgConfig::FFMPEG PkgConfig::PLACEBO PkgConfig::EGL Qt6::OpenGL)
		add_test(NAME opentv-gpu-renderer-tests COMMAND opentv-gpu-renderer-tests)
		set_tests_properties(opentv-gpu-renderer-tests PROPERTIES SKIP_RETURN_CODE 77)
		add_executable(opentv-dmabuf-plane-bridge-tests tests/DmaBufPlaneBridgeTests.cpp
			src/playback/DmaBufPlaneBridge.cpp src/playback/PlaceboRenderer.cpp src/playback/PlaceboLibav.c)
		target_include_directories(opentv-dmabuf-plane-bridge-tests PRIVATE src/playback)
		target_link_libraries(opentv-dmabuf-plane-bridge-tests PRIVATE
			PkgConfig::FFMPEG PkgConfig::PLACEBO PkgConfig::EGL Qt6::OpenGL)
		add_test(NAME opentv-dmabuf-plane-bridge-tests COMMAND opentv-dmabuf-plane-bridge-tests)
		set_tests_properties(opentv-dmabuf-plane-bridge-tests PROPERTIES
			SKIP_RETURN_CODE 77 ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
		add_executable(opentv-ffmpeg-resampler-tests tests/FFmpegAudioResamplerTests.cpp)
		add_executable(opentv-ffmpeg-video-filter-tests tests/FFmpegVideoFilterTests.cpp)
		target_include_directories(opentv-ffmpeg-video-filter-tests PRIVATE src/playback)
		target_link_libraries(opentv-ffmpeg-video-filter-tests PRIVATE PkgConfig::FFMPEG Qt6::Core)
		add_test(NAME opentv-ffmpeg-video-filter-tests COMMAND opentv-ffmpeg-video-filter-tests)
		add_executable(opentv-gstreamer-deinterlace-tests tests/GStreamerDeinterlaceTests.cpp)
		target_include_directories(opentv-gstreamer-deinterlace-tests PRIVATE src/playback)
		target_link_libraries(opentv-gstreamer-deinterlace-tests PRIVATE PkgConfig::GSTREAMER)
		add_test(NAME opentv-gstreamer-deinterlace-tests COMMAND opentv-gstreamer-deinterlace-tests)
		set_tests_properties(opentv-gstreamer-deinterlace-tests PROPERTIES TIMEOUT 20)
		add_executable(opentv-gstreamer-post-processing-tests
			tests/GStreamerPostProcessingTests.cpp
			src/playback/GStreamerPostProcessing.cpp
			src/playback/PlaceboRenderer.cpp src/playback/DmaBufPlaneBridge.cpp src/playback/PlaceboLibav.c)
		target_include_directories(opentv-gstreamer-post-processing-tests PRIVATE src/playback)
		target_link_libraries(opentv-gstreamer-post-processing-tests PRIVATE
			PkgConfig::GSTREAMER PkgConfig::FFMPEG PkgConfig::PLACEBO PkgConfig::EGL Qt6::OpenGL)
		add_test(NAME opentv-gstreamer-post-processing-tests COMMAND opentv-gstreamer-post-processing-tests)
		set_tests_properties(opentv-gstreamer-post-processing-tests PROPERTIES
			ENVIRONMENT "GST_GL_API=opengl3;GST_GL_PLATFORM=egl;GST_GL_WINDOW=surfaceless;OPENTV_GPU_ALLOW_SOFTWARE=1"
			TIMEOUT 45)
		add_test(NAME opentv-gstreamer-post-processing-gles-tests COMMAND opentv-gstreamer-post-processing-tests)
		set_tests_properties(opentv-gstreamer-post-processing-gles-tests PROPERTIES
			ENVIRONMENT "GST_GL_API=gles2;GST_GL_PLATFORM=egl;GST_GL_WINDOW=surfaceless;OPENTV_GPU_ALLOW_SOFTWARE=1"
			TIMEOUT 45)
		add_executable(opentv-gstreamer-qt-sink-tests
			tests/GStreamerQtSinkTests.cpp src/playback/GStreamerPostProcessing.cpp
			src/playback/PlaceboRenderer.cpp src/playback/DmaBufPlaneBridge.cpp src/playback/PlaceboLibav.c)
		target_include_directories(opentv-gstreamer-qt-sink-tests PRIVATE src/playback)
		target_link_libraries(opentv-gstreamer-qt-sink-tests PRIVATE
			PkgConfig::GSTREAMER PkgConfig::FFMPEG PkgConfig::PLACEBO PkgConfig::EGL
			Qt6::OpenGL Qt6::Quick Qt6::Test)
		add_test(NAME opentv-gstreamer-qt-sink-tests COMMAND opentv-gstreamer-qt-sink-tests)
		set_tests_properties(opentv-gstreamer-qt-sink-tests PROPERTIES
			SKIP_RETURN_CODE 77 TIMEOUT 60)
		target_include_directories(opentv-ffmpeg-resampler-tests PRIVATE src/playback)
		target_link_libraries(opentv-ffmpeg-resampler-tests PRIVATE PkgConfig::FFMPEG)
		add_test(NAME opentv-ffmpeg-resampler-tests COMMAND opentv-ffmpeg-resampler-tests)
		add_executable(opentv-matroska-recording-tests
			tests/MatroskaRecordingWriterTests.cpp
			src/playback/MatroskaRecordingWriter.cpp
			src/playback/MatroskaRecordingWriter.hpp)
		target_include_directories(opentv-matroska-recording-tests PRIVATE src/playback)
		target_link_libraries(opentv-matroska-recording-tests PRIVATE Qt6::Core PkgConfig::FFMPEG)
		add_test(NAME opentv-matroska-recording-tests COMMAND opentv-matroska-recording-tests)
		set_tests_properties(opentv-matroska-recording-tests PROPERTIES TIMEOUT 30)
	endif()

	# Test expressions include setup operations and must run in release builds.
	get_property(testTargets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
	foreach(testTarget IN LISTS testTargets)
		if(testTarget MATCHES "^opentv-.*-tests$")
			target_compile_options(${testTarget} PRIVATE
				$<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-UNDEBUG>
				$<$<CXX_COMPILER_ID:MSVC>:/UNDEBUG>
			)
		endif()
	endforeach()
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	foreach(applicationTarget IN ITEMS opentv-app opentv-inspector opentv-viewer)
		# Designated initializers rely on default member initializers.
		target_compile_options(${applicationTarget} PRIVATE
			-Wall -Wextra -Wno-missing-field-initializers)
	endforeach()
endif()

set(translationTargets opentv-inspector opentv-viewer)
if(BUILD_TESTING)
	list(APPEND translationTargets opentv-app-controller-channel-tests)
endif()

qt_add_translations(
	TARGETS
		${translationTargets}
	SOURCE_TARGETS
		opentv-app
		opentv-inspector
		opentv-viewer
	TS_FILES
		translations/opentvviewer_nl.ts
		translations/opentvviewer_fr.ts
		translations/opentvviewer_de.ts
		translations/opentvviewer_es.ts
	RESOURCE_PREFIX
		"/i18n"
	LUPDATE_OPTIONS
		-no-obsolete
)

qt_add_resources(opentv-app "licenseDocuments"
	PREFIX "/notices"
	FILES
		LICENSE
		THIRD_PARTY_NOTICES.md
		licenses/libplacebo/copyright
		licenses/libplacebo/LGPL-2.1.txt
)

install(TARGETS opentv-inspector opentv-viewer
	RUNTIME DESTINATION bin
)
install(
	FILES
		assets/icons/opentvviewer.png
	DESTINATION
		share/icons/hicolor/512x512/apps
)
foreach(icon_size 16 24 32 48 64 128 256)
	install(
		FILES
			assets/icons/hicolor/${icon_size}x${icon_size}/opentvviewer.png
		DESTINATION
			share/icons/hicolor/${icon_size}x${icon_size}/apps
	)
endforeach()
install(
	FILES
		assets/icons/opentvviewer.svg
	DESTINATION
		share/icons/hicolor/scalable/apps
)
install(
	FILES
		debian/opentvviewer.desktop
	DESTINATION
		share/applications
)
install(
	FILES
		LICENSE
		THIRD_PARTY_NOTICES.md
	DESTINATION
		share/doc/opentvviewer
)

include(cmake/Packaging.cmake)
install(DIRECTORY licenses/libplacebo DESTINATION share/doc/opentvviewer/licenses)
install(FILES debian/copyright DESTINATION share/doc/opentvviewer)
if(UNIX AND NOT APPLE)
	# PL_LIBAV_IMPLEMENTATION compiles these headers into the viewer.
	install(FILES
		"${PLACEBO_INCLUDEDIR}/libplacebo/utils/libav.h"
		"${PLACEBO_INCLUDEDIR}/libplacebo/utils/libav_internal.h"
		DESTINATION share/doc/opentvviewer/licenses/libplacebo
	)
endif()
