import QtQml

QtObject
{
	id: draft
	required property var controller
	property var tunerStates: ({})
	property var diseqcPorts: ({})
	property var scanInputs: ({})
	property var tunerOptions: ({})
	property string satelliteImportPath: ""
	property var satellites: []
	property string favouritesSearchMode: "always"
	property string uiColorScheme: "system"
	property string uiAccentColor: "system"
	property string uiDensity: "compact"
	property bool uiAlternatingRows: true
	property string uiSeparatorStyle: "subtle"
	property string uiLanguage: "en"
	property var viewerTopMenuSections:
		["file", "favourites", "view", "settings", "playback", "help"]
	property bool viewerContextMenuEnabled: true
	property var viewerContextMenuSections:
		["file", "favourites", "view", "settings", "playback", "help"]
	property bool channelPaneEnabled: true
	property string channelPaneStartTab: "last"
	property bool channelPaneFavouritesTab: true
	property bool channelPaneAllChannelsTab: true
	property string playbackBackend: "ffmpeg"
	property string hardwareDecodingMode: "automatic"
	property string hardwareDecoderDevice: "automatic"
	property string videotextDisplayMode: "osd"
	property string subtitleDefaultMode: "off"
	property bool rememberSubtitleChoices: false
	property var removedSubtitleChoiceIds: []
	property string subtitleFontFamily: ""
	property int subtitleTextSize: 24
	property bool subtitleScaleWithVideo: true
	property string subtitleTextColor: "#ffffff"
	property int subtitleTextOpacity: 100
	property string subtitleBackgroundColor: "#000000"
	property int subtitleBackgroundOpacity: 70
	property int subtitleBackgroundPadding: 6
	property int subtitleLineSpacing: 0
	property bool subtitleSeparateLineBackgrounds: false
	property int subtitleHeight: 10
	property int subtitleDvbSize: 100
	property bool subtitleOverrideDvbPosition: false
	property bool subtitleOverrideDvbColors: false
	property bool timeshiftEnabled: true
	property string timeshiftStorageMode: "memory"
	property string timeshiftStoragePath: ""
	property int timeshiftMemoryReserveMiB: 2048
	property int timeshiftMaximumMemorySizeMiB: 8192
	property int timeshiftMaximumFileSizeMiB: 8192
	property int timeshiftDiskReserveMiB: 2048
	property string recordingDirectory: ""
	property bool recordingWriteMetadata: true
	property string recordingFormat: "ts"
	property string programmeOverlayColor: "#36bde8"
	property string programmeOverlayBackgroundColor: "#091421"
	property int programmeOverlayTextOpacity: 100
	property int programmeOverlayOpacity: 82
	property int programmeOverlayWidth: 88
	property int programmeOverlaySize: 100
	property bool programmeOverlayScaleWithVideo: true
	property bool programmeOverlayLooping: true
	property int programmeOverlayNumberBase: 1
	property bool rememberLastChannel: true
	property string qtPlatformMode: "xwayland"
	property bool dvbApiEnabled: false
	property string dvbApiHost: "127.0.0.1"
	property int dvbApiPort: 17992
	property bool oscamAutoStartEnabled: false
	property bool dvbApiDisclaimerAccepted: false
	property bool oscamAutoStartDisclaimerAccepted: false
	property string oscamExecutable: "oscam"
	property var loggingLevels: ({})
	property bool terminalLoggingEnabled: false
	property bool automaticallyUpdateChannelMetadata: true
	property var audioPreferenceOrder: []
	readonly property var scalarSettingFields: [
		"favouritesSearchMode",
		"uiColorScheme",
		"uiAccentColor",
		"uiDensity",
		"uiAlternatingRows",
		"uiSeparatorStyle",
		"uiLanguage",
		"viewerContextMenuEnabled",
		"channelPaneEnabled",
		"channelPaneStartTab",
		"channelPaneFavouritesTab",
		"channelPaneAllChannelsTab",
		"playbackBackend",
		"hardwareDecodingMode",
		"hardwareDecoderDevice",
		"videotextDisplayMode",
		"subtitleDefaultMode",
		"rememberSubtitleChoices",
		"subtitleFontFamily",
		"subtitleTextSize",
		"subtitleScaleWithVideo",
		"subtitleTextColor",
		"subtitleTextOpacity",
		"subtitleBackgroundColor",
		"subtitleBackgroundOpacity",
		"subtitleBackgroundPadding",
		"subtitleLineSpacing",
		"subtitleSeparateLineBackgrounds",
		"subtitleHeight",
		"subtitleDvbSize",
		"subtitleOverrideDvbPosition",
		"subtitleOverrideDvbColors",
		"timeshiftEnabled",
		"timeshiftStorageMode",
		"timeshiftStoragePath",
		"timeshiftMemoryReserveMiB",
		"timeshiftMaximumMemorySizeMiB",
		"timeshiftMaximumFileSizeMiB",
		"timeshiftDiskReserveMiB",
		"recordingDirectory",
		"recordingWriteMetadata",
		"recordingFormat",
		"programmeOverlayColor",
		"programmeOverlayBackgroundColor",
		"programmeOverlayTextOpacity",
		"programmeOverlayOpacity",
		"programmeOverlayWidth",
		"programmeOverlaySize",
		"programmeOverlayScaleWithVideo",
		"programmeOverlayLooping",
		"programmeOverlayNumberBase",
		"rememberLastChannel",
		"qtPlatformMode",
		"dvbApiEnabled",
		"dvbApiHost",
		"dvbApiPort",
		"oscamAutoStartEnabled",
		"oscamExecutable",
		"terminalLoggingEnabled",
		"automaticallyUpdateChannelMetadata"
	]
	readonly property var arraySettingFields: [
		"viewerTopMenuSections",
		"viewerContextMenuSections",
		"audioPreferenceOrder"
	]
	readonly property var mapSettingFields: [
		"loggingLevels"
	]
	readonly property bool hasPendingChanges:
		Object.keys(tunerStates).length > 0
		|| Object.keys(diseqcPorts).length > 0
		|| Object.keys(scanInputs).length > 0
		|| Object.keys(tunerOptions).length > 0
		|| satelliteImportPath.length > 0
		|| removedSubtitleChoiceIds.length > 0
		|| managedSettingsChanged()

	function managedSettingsChanged()
	{
		for (const name of scalarSettingFields)
		{
			if (draft[name] !== controller[name])
			{
				return true
			}
		}
		for (const name of arraySettingFields)
		{
			if (!arraysEqual(draft[name], controller[name]))
			{
				return true
			}
		}
		for (const name of mapSettingFields)
		{
			if (!mapsEqual(draft[name], controller[name]))
			{
				return true
			}
		}
		return false
	}
	signal applied(bool tunerConfigurationChanged)

	function arraysEqual(left, right)
	{
		if (left.length !== right.length)
		{
			return false
		}
		for (let index = 0; index < left.length; ++index)
		{
			if (left[index] !== right[index])
			{
				return false
			}
		}
		return true
	}

	function mapsEqual(left, right)
	{
		const leftKeys = Object.keys(left)
		const rightKeys = Object.keys(right)
		if (leftKeys.length !== rightKeys.length)
		{
			return false
		}
		for (const key of leftKeys)
		{
			if (!Object.prototype.hasOwnProperty.call(right, key)
				|| left[key] !== right[key])
			{
				return false
			}
		}
		return true
	}

	function reset()
	{
		tunerStates = ({})
		diseqcPorts = ({})
		scanInputs = ({})
		tunerOptions = ({})
		satelliteImportPath = ""
		satellites = []
		removedSubtitleChoiceIds = []
		dvbApiDisclaimerAccepted = false
		oscamAutoStartDisclaimerAccepted = false
		for (const name of scalarSettingFields)
		{
			draft[name] = controller[name]
		}
		for (const name of arraySettingFields)
		{
			draft[name] = controller[name].slice()
		}
		for (const name of mapSettingFields)
		{
			draft[name] = Object.assign({}, controller[name])
		}
	}

	function resetTextSubtitleDefaults()
	{
		subtitleFontFamily = ""
		subtitleTextSize = 24
		subtitleScaleWithVideo = true
		subtitleTextColor = "#ffffff"
		subtitleTextOpacity = 100
		subtitleBackgroundColor = "#000000"
		subtitleBackgroundOpacity = 70
		subtitleBackgroundPadding = 6
		subtitleLineSpacing = 0
		subtitleSeparateLineBackgrounds = false
		subtitleHeight = 10
	}

	function resetDvbSubtitleDefaults()
	{
		subtitleDvbSize = 100
		subtitleOverrideDvbPosition = false
		subtitleOverrideDvbColors = false
	}

	function stageRemoveSubtitleChoice(channelId)
	{
		if (removedSubtitleChoiceIds.indexOf(channelId) >= 0)
			return
		const removed = removedSubtitleChoiceIds.slice()
		removed.push(channelId)
		removedSubtitleChoiceIds = removed
	}

	function stageClearSubtitleChoices()
	{
		removedSubtitleChoiceIds = controller.savedSubtitleChoices.map(
			choice => choice.channelId)
	}

	function resetProgrammeOverlayDefaults()
	{
		programmeOverlayColor = "#36bde8"
		programmeOverlayBackgroundColor = "#091421"
		programmeOverlayTextOpacity = 100
		programmeOverlayOpacity = 82
		programmeOverlayWidth = 88
		programmeOverlaySize = 100
		programmeOverlayScaleWithVideo = true
		programmeOverlayLooping = true
		programmeOverlayNumberBase = 1
	}

	function stageLoggingLevel(alias, level, defaultLevel)
	{
		const updatedLevels = Object.assign({}, loggingLevels)
		if (level === defaultLevel)
		{
			delete updatedLevels[alias]
		}
		else
		{
			updatedLevels[alias] = level
		}
		loggingLevels = updatedLevels
	}

	function tunerEnabledValue(index)
	{
		const key = index.toString()
		return Object.prototype.hasOwnProperty.call(tunerStates, key)
			? tunerStates[key]
			: controller.tunerEnabled(index)
	}

	function stageTunerEnabled(index, enabled)
	{
		const key = index.toString()
		const updatedStates = Object.assign({}, tunerStates)
		if (enabled === controller.tunerEnabled(index))
		{
			delete updatedStates[key]
		}
		else
		{
			updatedStates[key] = enabled
		}
		tunerStates = updatedStates
	}

	function diseqcPortValue(tuner, position)
	{
		const key = tuner.toString() + "/" + position.toString()
		return Object.prototype.hasOwnProperty.call(diseqcPorts, key)
			? diseqcPorts[key]
			: controller.satelliteDiseqcPort(tuner, position)
	}

	function stageDiseqcPort(tuner, position, port)
	{
		const key = tuner.toString() + "/" + position.toString()
		const updatedPorts = Object.assign({}, diseqcPorts)
		if (port === controller.satelliteDiseqcPort(tuner, position))
		{
			delete updatedPorts[key]
		}
		else
		{
			updatedPorts[key] = port
		}
		diseqcPorts = updatedPorts
	}

	function scanInputKey(tuner, position, input)
	{
		return tuner.toString()
			+ "/"
			+ position.toString()
			+ "/"
			+ input
	}

	function scanInputValue(tuner, position, input)
	{
		const key = scanInputKey(tuner, position, input)
		return Object.prototype.hasOwnProperty.call(scanInputs, key)
			? scanInputs[key]
			: controller.satelliteScanInputEnabled(tuner, position, input)
	}

	function stageScanInput(tuner, position, input, enabled)
	{
		const key = scanInputKey(tuner, position, input)
		const updatedInputs = Object.assign({}, scanInputs)
		if (enabled
			=== controller.satelliteScanInputEnabled(
				tuner,
				position,
				input))
		{
			delete updatedInputs[key]
		}
		else
		{
			updatedInputs[key] = enabled
		}
		scanInputs = updatedInputs
	}

	// A tuner's connection, distribution or user band option, by the names
	// TunerSettings uses ("connection", "connectionTuner", "distribution",
	// "userBand", "userBandFrequency", "pin").
	function tunerOptionValue(tuner, name)
	{
		const key = tuner.toString() + "/" + name
		return Object.prototype.hasOwnProperty.call(tunerOptions, key)
			? tunerOptions[key]
			: storedTunerOption(tuner, name)
	}

	function storedTunerOption(tuner, name)
	{
		// Re-read after applying, when the stored options change.
		void controller.tunerConfigurationRevision
		return controller.tunerOption(tuner, name)
	}

	function stageTunerOption(tuner, name, value)
	{
		const key = tuner.toString() + "/" + name
		const updatedOptions = Object.assign({}, tunerOptions)
		if (value === storedTunerOption(tuner, name))
		{
			delete updatedOptions[key]
		}
		else
		{
			updatedOptions[key] = value
		}
		tunerOptions = updatedOptions
	}

	function apply()
	{
		const tunerConfigurationChanged = Object.keys(tunerStates).length > 0
			|| Object.keys(diseqcPorts).length > 0
			|| Object.keys(scanInputs).length > 0
			|| Object.keys(tunerOptions).length > 0
			|| satelliteImportPath.length > 0
		if (!controller.applySatelliteImport(satelliteImportPath)
			|| !controller.applyTunerSettings(
				tunerStates,
				diseqcPorts,
				scanInputs,
				tunerOptions)
			|| !controller.applyUiAppearanceSettings(
				uiColorScheme,
				uiAccentColor,
				uiDensity,
				uiAlternatingRows,
				uiSeparatorStyle)
			|| !controller.applyLocalizationSettings(uiLanguage)
			|| !controller.applyViewerMenuSettings(
				viewerTopMenuSections,
				viewerContextMenuEnabled,
				viewerContextMenuSections)
			|| !controller.applyChannelPaneSettings(
				channelPaneEnabled,
				channelPaneStartTab,
				channelPaneFavouritesTab,
				channelPaneAllChannelsTab)
			|| !controller.applyViewerSettings(
				favouritesSearchMode,
				playbackBackend,
				hardwareDecodingMode,
				hardwareDecoderDevice,
				rememberLastChannel,
				qtPlatformMode,
				automaticallyUpdateChannelMetadata,
				audioPreferenceOrder)
			|| !controller.applyTimeshiftSettings(
				timeshiftEnabled,
				timeshiftStorageMode,
				timeshiftStoragePath,
				timeshiftMemoryReserveMiB,
				timeshiftMaximumMemorySizeMiB,
				timeshiftMaximumFileSizeMiB,
				timeshiftDiskReserveMiB)
			|| !controller.applyRecordingSettings(
				recordingDirectory,
				recordingWriteMetadata,
				recordingFormat)
			|| !controller.applyVideotextSettings(videotextDisplayMode)
			|| !controller.applySubtitleSelectionSettings(
				subtitleDefaultMode,
				rememberSubtitleChoices,
				removedSubtitleChoiceIds)
			|| !controller.applySubtitleSettings(
				subtitleFontFamily,
				subtitleTextSize,
				subtitleScaleWithVideo,
				subtitleTextColor,
				subtitleTextOpacity,
				subtitleBackgroundColor,
				subtitleBackgroundOpacity,
				subtitleBackgroundPadding,
				subtitleLineSpacing,
				subtitleSeparateLineBackgrounds,
				subtitleHeight,
				subtitleDvbSize,
				subtitleOverrideDvbPosition,
				subtitleOverrideDvbColors)
			|| !controller.applyProgrammeOverlaySettings(
				programmeOverlayColor,
				programmeOverlayBackgroundColor,
				programmeOverlayTextOpacity,
				programmeOverlayOpacity,
				programmeOverlayWidth,
				programmeOverlaySize,
				programmeOverlayScaleWithVideo,
				programmeOverlayLooping,
				programmeOverlayNumberBase)
			|| !controller.applyConditionalAccessSettings(
				dvbApiEnabled,
				dvbApiHost,
				dvbApiPort,
				oscamAutoStartEnabled,
				dvbApiDisclaimerAccepted,
				oscamAutoStartDisclaimerAccepted,
				oscamExecutable)
			|| !controller.applyLoggingSettings(
				loggingLevels,
				terminalLoggingEnabled))
		{
			return false
		}

		reset()
		applied(tunerConfigurationChanged)
		return true
	}
}
