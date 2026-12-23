pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow
{
	id: window
	required property var appController
	required property var playbackModel
	required property var videoOutput
	required property var windowState
	required property var session
	required property var windowManager
	visible: false
	width: 1200
	height: 760
	minimumWidth: 320
	minimumHeight: 180
	flags: Qt.Window
	title: playbackModel.mediaFileMode
		? qsTr("OpenTVViewer — %1").arg(playbackModel.mediaTitle)
		: session.activeChannelName.length > 0
		? qsTr("OpenTVViewer — %1").arg(session.activeChannelName)
		: qsTr("OpenTVViewer")
	color: "black"
	property bool fullScreenMenuVisible: true
	property bool fullScreenMenuPinned: false
	readonly property bool minimalView: windowState.minimalView
	property bool playbackDiagnosticsVisible: false
	property bool osdVideotextVisible: false
	readonly property bool compactVideoOnly: width < 480 || height < 300
	property int videotextOpacityStage: 0
	property string channelNumberEntry: ""
	property bool appliedChannelPaneEnabled: appController.channelPaneEnabled
	readonly property var videotextOpacityLevels: [100, 75, 50, 25, 0]
	readonly property bool directChannelNavigationEnabled:
		inputState.viewerShortcutsEnabled

	ViewerInputState
	{
		id: inputState
		windowActive: window.active
		videotextActive: window.osdVideotextVisible
		shortcutsOverlayActive: viewerOverlays.shortcutsVisible
		textInputActive: favouritesPane.searchActiveFocus
		menuActive: mainMenuChrome.interactionActive
			|| (viewerContextMenuLoader.item?.visible ?? false)
		programmeInputActive: viewerOverlays.programmeInputActive
	}

	Binding
	{
		target: UiMetrics
		property: "density"
		value: window.appController.uiDensity
	}

	Binding
	{
		target: UiMetrics
		property: "separatorStyle"
		value: window.appController.uiSeparatorStyle
	}
	readonly property bool menuOverlayMode:
		windowState.fullScreen || minimalView
	readonly property bool menuReservesSpace:
		!menuOverlayMode
		|| (windowState.fullScreen && fullScreenMenuPinned)
	readonly property real reservedMenuHeight:
		menuReservesSpace && mainMenuChrome.visible
			? mainMenuChrome.height
			: 0
	readonly property real viewerOverlayTopInset:
		!menuReservesSpace && mainMenuChrome.visible
			? mainMenuChrome.height
			: 0
	property bool recordingCloseConfirmed: false
	onClosing: close =>
	{
		// Recordings run independently of the windows; only closing the last
		// window ends them.
		if (playbackModel.recordingsActive && windowManager.windowCount <= 1
			&& !recordingCloseConfirmed)
		{
			close.accepted = false
			recordingCloseDialog.open()
			return
		}
		close.accepted = closeGuard.closeWindows()
		if (close.accepted)
		{
			windowManager.windowClosed(session.viewerId)
		}
	}
	WindowCloseGuard
	{
		id: closeGuard
		windows: [settingsWindowLoader.item, channelListWindowLoader.item,
			favouritesEditorWindowLoader.item, channelSearchWindowLoader.item]
	}
	onOsdVideotextVisibleChanged:
	{
		videoOutput.setSubtitlesSuppressed(osdVideotextVisible)
		synchronizeVideotextRendering()
	}

	Connections
	{
		target: window.windowState
		function onFullScreenChanged()
		{
			window.fullScreenMenuVisible = window.windowState.fullScreen
				? window.fullScreenMenuPinned
				: !window.minimalView
			if (window.windowState.fullScreen)
			{
				favouritesPane.dismissTransient()
			}
		}
	}

	Connections
	{
		target: window.appController
		function onSettingsChanged()
		{
			// Applying the setting shows or hides the pane; the View menu
			// can still toggle it until then.
			const enabled = window.appController.channelPaneEnabled
			if (enabled === window.appliedChannelPaneEnabled)
			{
				return
			}
			window.appliedChannelPaneEnabled = enabled
			favouritesPanelAction.checked = enabled
		}
	}

	// The tool windows are created when first shown, which keeps opening a
	// viewer window short; the other windows' video waits for it meanwhile.
	function toolWindow(loader)
	{
		if (!loader.active)
		{
			loader.active = true
			window.windowManager.adoptApplicationPalette(loader.item)
		}
		return loader.item
	}

	function showToolWindow(loader)
	{
		const toolWindow = window.toolWindow(loader)
		toolWindow.show()
		toolWindow.raise()
		toolWindow.requestActivate()
	}

	function openSettings()
	{
		const settingsWindow = toolWindow(settingsWindowLoader)
		settingsWindow.showMaximized()
		settingsWindow.raise()
		settingsWindow.requestActivate()
	}

	function closeVideotextOsd()
	{
		osdVideotextVisible = false
	}

	function synchronizeVideotextRendering()
	{
		playbackModel.setVideotextRenderingEnabled(
			osdVideotextVisible || (videotextWindowLoader.item?.visible ?? false))
	}

	function restoreVideotextOpacity()
	{
		const index = videotextOpacityLevels.indexOf(
			appController.videotextOpacity)
		videotextOpacityStage = index >= 0 ? index : 0
	}

	function cycleVideotextOpacity()
	{
		if (!osdVideotextVisible)
		{
			return
		}
		videotextOpacityStage = (videotextOpacityStage + 1)
			% videotextOpacityLevels.length
		appController.videotextOpacity =
			videotextOpacityLevels[videotextOpacityStage]
	}

	function activateVideotext()
	{
		if (!playbackModel.videotextAvailable)
		{
			return
		}
		if (appController.videotextDisplayMode === "window")
		{
			closeVideotextOsd()
			if (videotextWindowLoader.item?.visible ?? false)
			{
				videotextWindowLoader.item.hide()
			}
			else
			{
				showToolWindow(videotextWindowLoader)
			}
			return
		}
		videotextWindowLoader.item?.hide()
		if (osdVideotextVisible)
		{
			cycleVideotextOpacity()
			return
		}
		viewerOverlays.dismissForVideotext()
		favouritesPane.dismissTransient()
		channelNumberTimer.stop()
		channelNumberEntry = ""
		restoreVideotextOpacity()
		osdVideotextVisible = true
		Qt.callLater(videotextOsd.forceActiveFocus)
	}

	function enterChannelDigit(digit)
	{
		if (!channelNumberTimer.running || channelNumberEntry.length >= 3)
		{
			channelNumberEntry = ""
		}
		channelNumberEntry += digit.toString()
		channelNumberTimer.restart()
	}

	function selectAdjacentFavourite(offset)
	{
		channelNumberTimer.stop()
		channelNumberEntry = ""
		if (session.selectAdjacentFavourite(offset))
		{
			viewerOverlays.showProgrammeTemporarily()
		}
	}

	function commitChannelNumber()
	{
		if (channelNumberEntry.length === 0)
		{
			return
		}
		const number = Number(channelNumberEntry)
		channelNumberEntry = ""
		if (session.selectFavouriteChannelNumber(number))
		{
			viewerOverlays.showProgrammeTemporarily()
		}
	}

	Timer
	{
		id: channelNumberTimer
		interval: 1000
		onTriggered: window.commitChannelNumber()
	}

	function adjustVolume(steps)
	{
		playbackModel.adjustVolume(steps)
		volumeOverlay.show()
	}

	function toggleProgrammeDetails()
	{
		viewerOverlays.toggleProgrammeDetails()
	}

	function setFullScreen(enabled)
	{
		windowState.fullScreen = enabled
	}

	function hideFullScreenMenuIfInactive()
	{
		if (menuOverlayMode
			&& !(windowState.fullScreen && fullScreenMenuPinned)
			&& !mainMenuChrome.interactionActive)
		{
			fullScreenMenuVisible = false
		}
	}

	function toggleMenuPinOrMinimalView()
	{
		if (windowState.fullScreen)
		{
			fullScreenMenuPinned = !fullScreenMenuPinned
			fullScreenMenuVisible = true
			return
		}
		setMinimalView(!minimalView)
	}

	function setMinimalView(enabled)
	{
		if (windowState.fullScreen || minimalView === enabled)
		{
			return
		}
		windowState.minimalView = enabled
		fullScreenMenuVisible = !minimalView
		if (enabled)
		{
			Qt.callLater(matchMinimalViewAspectRatio)
		}
	}

	function matchMinimalViewAspectRatio()
	{
		const aspectRatio = playbackModel.videoAspectRatio > 0.0
			? playbackModel.videoAspectRatio
			: 16.0 / 9.0
		const sidePanelWidth = favouritesPane.reservedWidth
		let targetHeight = Math.round(
			Math.max(1, width - sidePanelWidth) / aspectRatio)
		const maximumHeight = screen !== null
			? screen.availableGeometry.height
			: targetHeight
		if (targetHeight > maximumHeight)
		{
			targetHeight = maximumHeight
			width = Math.max(
				minimumWidth,
				Math.round(targetHeight * aspectRatio) + sidePanelWidth)
		}
		if (targetHeight < minimumHeight)
		{
			targetHeight = minimumHeight
			width = Math.max(
				minimumWidth,
				Math.round(targetHeight * aspectRatio) + sidePanelWidth)
		}
		height = targetHeight
	}

	component WindowResizeHandle: MouseArea
	{
		required property int resizeEdges
		required property int resizeCursor
		visible: window.minimalView
			&& !window.windowState.fullScreen
		acceptedButtons: Qt.LeftButton
		cursorShape: resizeCursor
		onPressed: window.startSystemResize(resizeEdges)
	}

	Action
	{
		id: channelSearchAction
		objectName: "channelSearchAction"
		text: qsTr("&Channel Search…")
		shortcut: "Ctrl+S"
		onTriggered:
		{
			window.showToolWindow(channelSearchWindowLoader)
		}
	}

	Action
	{
		id: channelListAction
		objectName: "channelListAction"
		text: qsTr("&Channel Editor…")
		shortcut: "Ctrl+L"
		onTriggered:
		{
			window.showToolWindow(channelListWindowLoader)
		}
	}

	Action
	{
		id: favouritesEditorAction
		objectName: "favouritesEditorAction"
		text: qsTr("&Bouquet Editor…")
		onTriggered:
		{
			window.showToolWindow(favouritesEditorWindowLoader)
		}
	}

	Action
	{
		id: favouritesPanelAction
		text: qsTr("Show &Channel Pane")
		checkable: true
		checked: window.appliedChannelPaneEnabled
		onCheckedChanged:
		{
			if (!favouritesPanelAction.checked)
			{
				favouritesPane.dismissTransient()
			}
		}
	}

	Action
	{
		id: settingsAction
		objectName: "settingsAction"
		text: qsTr("&Settings…")
		shortcut: StandardKey.Preferences
		onTriggered: window.openSettings()
	}

	Action
	{
		id: minimalViewAction
		text: qsTr("&Minimal View")
		checkable: true
		checked: window.minimalView
		enabled: !window.windowState.fullScreen
		onTriggered: window.setMinimalView(checked)
	}

	Action
	{
		id: fullScreenAction
		text: qsTr("&Full Screen")
		shortcut: "F11"
		checkable: true
		checked: window.windowState.fullScreen
		onTriggered:
		{
			window.setFullScreen(checked)
		}
	}

	Action
	{
		id: programmeDetailsAction
		objectName: "programmeDetailsAction"
		// For a media file this shows the recorded programme's description.
		text: window.playbackModel.mediaFileMode
			? qsTr("File &Details")
			: qsTr("Detailed &EPG")
		shortcut: "E"
		checkable: true
		checked: viewerOverlays.extendedProgrammeVisible
			|| viewerOverlays.mediaInfoExpanded
		enabled: (session.activeChannelIdentity.length > 0
				|| window.playbackModel.mediaFileMode)
			&& !viewerOverlays.shortcutsVisible
			&& !favouritesPane.searchActiveFocus
		onTriggered: window.toggleProgrammeDetails()
	}

	Action
	{
		id: keyboardShortcutsAction
		text: qsTr("&Keyboard Shortcuts")
		shortcut: "P"
		checkable: true
		checked: viewerOverlays.shortcutsVisible
		enabled: !favouritesPane.searchActiveFocus
		onTriggered: viewerOverlays.toggleShortcuts()
	}

	Action
	{
		id: playbackDiagnosticsAction
		objectName: "playbackDiagnosticsAction"
		text: qsTr("Playback &Diagnostics")
		checkable: true
		checked: window.playbackDiagnosticsVisible
		onTriggered:
		{
			window.playbackDiagnosticsVisible = checked
		}
	}

	Action
	{
		id: alwaysOnTopAction
		text: appController.viewerAlwaysOnTopSupported
			? qsTr("Always on &Top")
			: qsTr("Always on Top (Unavailable on Wayland)")
		checkable: true
		enabled: appController.viewerAlwaysOnTopSupported
		checked: appController.viewerAlwaysOnTop
		onTriggered:
		{
			appController.viewerAlwaysOnTop = checked
		}
	}

	Action
	{
		id: startStopPlaybackAction
		text: playbackModel.active
			? qsTr("S&top Playback")
			: qsTr("S&tart Playback")
		enabled: playbackModel.active
			|| session.activeChannelIdentity.length > 0
		onTriggered:
		{
			if (playbackModel.active)
			{
				playbackModel.stop()
			}
			else
			{
				playbackModel.restart()
			}
		}
	}

	Action
	{
		id: restartPlaybackAction
		text: qsTr("&Restart Playback")
		enabled: session.activeChannelIdentity.length > 0
		onTriggered: playbackModel.restart()
	}

	Action
	{
		id: videotextAction
		objectName: "videotextAction"
		text: qsTr("&Videotext")
		shortcut: "V"
		enabled: window.playbackModel.videotextAvailable
		onTriggered: window.activateVideotext()
	}

	QtObject
	{
		id: mediaActions

		readonly property Action pause: Action
		{
			text: window.playbackModel.timeshiftPaused
				? qsTr("&Resume") : qsTr("&Pause")
			shortcut: "Space"
			// Not gated on open menus, so the menu entry stays usable.
			enabled: window.playbackModel.timeshiftAvailable
				&& !favouritesPane.searchActiveFocus
				&& !window.osdVideotextVisible
			onTriggered: window.playbackModel.toggleTimeshiftPause()
		}

		readonly property Action record: Action
		{
			text: window.playbackModel.recording
				? qsTr("Stop &Recording") : qsTr("&Record")
			shortcut: "R"
			enabled: ((window.playbackModel.active
					&& !window.playbackModel.mediaFileMode)
					|| window.playbackModel.recording)
				&& !favouritesPane.searchActiveFocus
				&& !window.osdVideotextVisible
			onTriggered: window.playbackModel.toggleRecording()
		}

		readonly property Action newWindow: Action
		{
			text: qsTr("&New Window")
			shortcut: StandardKey.New
			onTriggered: window.windowManager.openWindow(window.session.viewerId)
		}

		readonly property Action openMedia: Action
		{
			text: qsTr("&Open Media File…")
			shortcut: StandardKey.Open
			onTriggered: mediaFileDialog.open()
		}

		readonly property Action returnToLive: Action
		{
			text: qsTr("Return to &Live TV")
			enabled: window.playbackModel.mediaFileMode
			onTriggered: window.playbackModel.restart()
		}

		readonly property Action saveTimeshift: Action
		{
			text: qsTr("&Save Timeshift…")
			enabled: window.playbackModel.timeshiftAvailable
				&& !window.playbackModel.mediaFileMode
				&& !window.playbackModel.timeshiftSaveActive
			onTriggered: saveTimeshiftDialog.openForCurrentCache()
		}
	}

	FileDialog
	{
		id: mediaFileDialog
		title: qsTr("Open Media File")
		currentFolder: "file://" + encodeURI(window.appController.recordingDirectory)
		nameFilters:
		[
			qsTr("Media files (*.ts *.m2ts *.mts *.trp *.mkv *.mp4 *.m4v *.mov *.avi *.webm *.mpg *.mpeg *.wmv *.flv *.ogv *.mp3 *.m4a *.aac *.ac3 *.flac *.ogg *.opus *.wav *.mka)"),
			qsTr("MPEG transport streams (*.ts *.m2ts *.mts *.trp)"),
			qsTr("All files (*)")
		]
		onAccepted:
		{
			const path = window.appController.localPathFromUrl(selectedFile)
			if (path.length > 0)
			{
				window.playbackModel.openMediaFile(path)
			}
		}
	}

	SaveTimeshiftDialog
	{
		id: saveTimeshiftDialog
		anchors.centerIn: parent
		controller: window.appController
		playbackModel: window.playbackModel
		session: window.session
	}

	Dialog
	{
		id: recordingCloseDialog
		anchors.centerIn: parent
		implicitWidth: 440
		modal: true
		title: qsTr("Recording in Progress")
		closePolicy: Popup.CloseOnEscape

		contentItem: Label
		{
			text: qsTr("OpenTVViewer is recording. Stop the recording and quit?")
			wrapMode: Text.WordWrap
		}

		footer: DialogButtonBox
		{
			Button
			{
				text: qsTr("Stop Recording and Quit")
				DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
				onClicked:
				{
					recordingCloseDialog.close()
					window.recordingCloseConfirmed = true
					window.close()
				}
			}

			Button
			{
				text: qsTr("Cancel")
				DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
				onClicked: recordingCloseDialog.close()
			}
		}
	}

	Connections
	{
		target: window.playbackModel
		function onNotice(message)
		{
			playbackNotice.text = message
			playbackNoticeTimer.restart()
		}
	}

	Connections
	{
		target: window.session
		function onNotice(message)
		{
			playbackNotice.text = message
			playbackNoticeTimer.restart()
		}
	}

	Label
	{
		id: playbackNotice
		anchors.horizontalCenter: parent.horizontalCenter
		y: 110
		z: 1000
		width: Math.min(implicitWidth, window.width - 32)
		visible: playbackNoticeTimer.running
		padding: 8
		color: "white"
		elide: Text.ElideMiddle
		background: Rectangle { color: "#cc000000"; radius: 4 }
	}

	Timer
	{
		id: playbackNoticeTimer
		interval: 5000
	}

	Action
	{
		id: exitAction
		objectName: "exitAction"
		text: qsTr("E&xit")
		shortcut: StandardKey.Quit
		// Closes this window like its close button; closing the last one
		// quits, after asking while recordings run.
		onTriggered: window.close()
	}

	Shortcut
	{
		sequence: StandardKey.Cancel
		context: Qt.WindowShortcut
		enabled: window.active
			&& !window.osdVideotextVisible
			&& viewerOverlays.dismissibleOverlayVisible
		onActivated: viewerOverlays.dismissTopOverlay()
	}

	Instantiator
	{
		model: 10

		delegate: Shortcut
		{
			required property int index
			sequences: [index.toString(), "Num+" + index]
			context: Qt.WindowShortcut
			enabled: window.directChannelNavigationEnabled
			onActivated: window.enterChannelDigit(index)
		}
	}

	Shortcut
	{
		sequence: "T"
		context: Qt.WindowShortcut
		enabled: inputState.programmeShortcutsEnabled
		onActivated:
		{
			if (videoOutput.toggleToneMapping())
			{
				toneMappingNotice.text = videoOutput.toneMappingEnabled
					? qsTr("Tone mapping: on") : qsTr("Tone mapping: off (clipping)")
			}
			else
			{
				toneMappingNotice.text = qsTr("Tone mapping requires the shared GPU renderer")
			}
			toneMappingNoticeTimer.restart()
		}
	}

	Label
	{
		id: toneMappingNotice
		anchors.horizontalCenter: parent.horizontalCenter
		y: 70
		z: 1000
		visible: toneMappingNoticeTimer.running
		padding: 8
		color: "white"
		background: Rectangle { color: "#cc000000"; radius: 4 }
	}

	Timer
	{
		id: toneMappingNoticeTimer
		interval: 2000
	}

	Shortcut
	{
		sequences: ["+", "Num++"]
		context: Qt.WindowShortcut
		enabled: window.directChannelNavigationEnabled
		onActivated: window.selectAdjacentFavourite(1)
	}

	Shortcut
	{
		sequences: ["-", "Num+-"]
		context: Qt.WindowShortcut
		enabled: window.directChannelNavigationEnabled
		onActivated: window.selectAdjacentFavourite(-1)
	}

	Shortcut
	{
		sequence: "F"
		context: Qt.WindowShortcut
		enabled: inputState.viewerShortcutsEnabled
		onActivated: window.setFullScreen(
			!window.windowState.fullScreen)
	}

	Shortcut
	{
		sequence: "Q"
		context: Qt.WindowShortcut
		enabled: inputState.viewerShortcutsEnabled
		onActivated:
		{
			window.playbackDiagnosticsVisible =
				!window.playbackDiagnosticsVisible
		}
	}

	Shortcut
	{
		sequences: ["Return", "Enter"]
		context: Qt.WindowShortcut
		enabled: inputState.programmeShortcutsEnabled
		onActivated: viewerOverlays.showProgramme()
	}

	Shortcut
	{
		sequences: ["Shift+Return", "Shift+Enter"]
		context: Qt.WindowShortcut
		enabled: inputState.viewerShortcutsEnabled
		onActivated: window.toggleProgrammeDetails()
	}

	Shortcut
	{
		sequences: ["Up", "K"]
		context: Qt.WindowShortcut
		enabled: inputState.programmeShortcutsEnabled
		onActivated: viewerOverlays.navigateProgramme(1)
	}

	Shortcut
	{
		sequences: ["Down", "J"]
		context: Qt.WindowShortcut
		enabled: inputState.programmeShortcutsEnabled
		onActivated: viewerOverlays.navigateProgramme(-1)
	}

	Shortcut
	{
		sequences: ["Left", "H"]
		context: Qt.WindowShortcut
		enabled: inputState.programmeShortcutsEnabled
		onActivated: window.adjustVolume(-1)
	}

	Shortcut
	{
		sequences: ["Right", "L"]
		context: Qt.WindowShortcut
		enabled: inputState.programmeShortcutsEnabled
		onActivated: window.adjustVolume(1)
	}

	ViewerMenuChrome
	{
		id: mainMenuChrome
		parent: window.contentItem
		anchors.top: parent.top
		anchors.left: parent.left
		anchors.right: parent.right
		height: implicitHeight
		z: 300
		visible: window.menuOverlayMode
			? window.fullScreenMenuVisible
				|| (window.windowState.fullScreen
					&& window.fullScreenMenuPinned)
			: !window.compactVideoOnly
		controller: appController
		playbackModel: window.playbackModel
		fullScreen: window.windowState.fullScreen
		minimalView: window.minimalView
		fullScreenMenuPinned: window.fullScreenMenuPinned
		backgroundColor: window.palette.window
		channelSearchAction: channelSearchAction
		channelListAction: channelListAction
		favouritesEditorAction: favouritesEditorAction
		favouritesPanelAction: favouritesPanelAction
		settingsAction: settingsAction
		minimalViewAction: minimalViewAction
		fullScreenAction: fullScreenAction
		programmeDetailsAction: programmeDetailsAction
		keyboardShortcutsAction: keyboardShortcutsAction
		playbackDiagnosticsAction: playbackDiagnosticsAction
		alwaysOnTopAction: alwaysOnTopAction
		startStopPlaybackAction: startStopPlaybackAction
		restartPlaybackAction: restartPlaybackAction
		videotextAction: videotextAction
		exitAction: exitAction
		mediaActions: mediaActions
		session: window.session
		onInteractionEnded: window.hideFullScreenMenuIfInactive()
		onModeButtonClicked: window.toggleMenuPinOrMinimalView()
		onAboutRequested: aboutDialog.open()
	}

	Loader
	{
		id: settingsWindowLoader
		active: false
		sourceComponent: SettingsWindow
		{
			controller: window.appController
			playbackSettingsAvailable: true
			transientParent: null
		}
	}

	Loader
	{
		id: videotextWindowLoader
		active: false
		sourceComponent: VideotextWindow
		{
			playbackModel: window.playbackModel
			backgroundOpacity: window.appController.videotextOpacity
			transientParent: null
			onVisibleChanged: window.synchronizeVideotextRendering()
		}
	}

	LicenseDialog
	{
		id: licenseDialog
		controller: window.appController
	}

	Dialog
	{
		id: aboutDialog
		anchors.centerIn: parent
		implicitWidth: 420
		title: qsTr("About OpenTVViewer")
		modal: true
		standardButtons: Dialog.Ok

		contentItem: ColumnLayout
		{
			spacing: 8

			Label
			{
				Layout.alignment: Qt.AlignHCenter
				text: qsTr("OpenTVViewer")
				font.pixelSize: 22
				font.bold: true
			}

			Label
			{
				Layout.alignment: Qt.AlignHCenter
				text: qsTr("Linux digital television viewer")
			}

			Label
			{
				Layout.alignment: Qt.AlignHCenter
				text: qsTr("Copyright © 2026 OpenTV-Viewer Developers")
			}

			Label
			{
				Layout.alignment: Qt.AlignHCenter
				text: qsTr("Licensed under GPLv3 or later")
				opacity: 0.75
			}

			Button
			{
				Layout.alignment: Qt.AlignHCenter
				text: qsTr("Licences and third-party notices")
				onClicked: licenseDialog.open()
			}
		}
	}

	Loader
	{
		id: channelSearchWindowLoader
		active: false
		sourceComponent: ChannelSearchWindow
		{
			controller: window.appController
			transientParent: null
			onSettingsRequested:
			{
				close()
				window.openSettings()
			}
		}
	}

	Loader
	{
		id: channelListWindowLoader
		active: false
		sourceComponent: ChannelListWindow
		{
			controller: window.appController
			transientParent: null
		}
	}

	Loader
	{
		id: favouritesEditorWindowLoader
		active: false
		sourceComponent: BouquetEditorWindow
		{
			controller: window.appController
			transientParent: null
		}
	}

	Item
	{
		id: viewerArea
		parent: window.contentItem
		anchors.fill: parent
		anchors.topMargin: window.reservedMenuHeight
		z: 0

		// Media files dropped on the viewer are played at once.
		DropArea
		{
			id: mediaDropArea
			anchors.fill: parent
			z: 2000
			onEntered: drag =>
			{
				drag.accepted = drag.hasUrls && drag.urls.some(
					url => window.appController.localPathFromUrl(url).length > 0)
			}
			onDropped: drop =>
			{
				for (const url of drop.urls)
				{
					const path = window.appController.localPathFromUrl(url)
					if (path.length > 0)
					{
						drop.acceptProposedAction()
						window.playbackModel.openMediaFile(path)
						return
					}
				}
			}

			Rectangle
			{
				anchors.fill: parent
				anchors.margins: 12
				visible: mediaDropArea.containsDrag
				color: "#66000000"
				radius: 8
				border.width: 2
				border.color: window.palette.highlight

				Label
				{
					anchors.centerIn: parent
					text: qsTr("Drop to play")
					color: "white"
					font.pixelSize: 22
				}
			}
		}

		Rectangle
		{
			id: videoArea
			anchors.fill: parent
			anchors.rightMargin: favouritesPane.reservedWidth
			color: "black"

			PlaybackSurface
			{
				anchors.fill: parent
				output: videoOutput
				videoReady: playbackModel.videoReady
			}

			MouseArea
			{
				id: playbackMouseArea
				anchors.fill: parent
				acceptedButtons:
					Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
				hoverEnabled: true
				cursorShape: cursorVisible
					? Qt.ArrowCursor
					: Qt.BlankCursor
				property bool cursorVisible: true
				property point windowMoveOrigin: Qt.point(0, 0)
				property bool windowMoveStarted: false

				function registerPointerActivity()
				{
					cursorVisible = true
					cursorHideTimer.restart()
				}

				onEntered:
				{
					registerPointerActivity()
					if (window.menuOverlayMode
						&& window.fullScreenMenuVisible
						&& !(window.windowState.fullScreen
							&& window.fullScreenMenuPinned))
					{
						window.fullScreenMenuVisible = false
					}
				}
				onPressed: mouse =>
				{
					registerPointerActivity()
					windowMoveOrigin = Qt.point(mouse.x, mouse.y)
					windowMoveStarted = false
					if (window.menuOverlayMode
						&& window.fullScreenMenuVisible
						&& !(window.windowState.fullScreen
							&& window.fullScreenMenuPinned))
					{
						window.fullScreenMenuVisible = false
					}
				}
				onPositionChanged: mouse =>
				{
					registerPointerActivity()
					if (!windowMoveStarted
						&& !window.windowState.fullScreen
						&& (mouse.buttons & Qt.LeftButton))
					{
						const horizontalDistance =
							mouse.x - windowMoveOrigin.x
						const verticalDistance = mouse.y - windowMoveOrigin.y
						const threshold = Qt.styleHints.startDragDistance
						if (horizontalDistance * horizontalDistance
								+ verticalDistance * verticalDistance
							>= threshold * threshold)
						{
							windowMoveStarted = window.startSystemMove()
						}
					}
				}
				onReleased: windowMoveStarted = false
				onCanceled: windowMoveStarted = false
				onClicked: mouse =>
				{
					if (mouse.button === Qt.RightButton
						&& window.appController.viewerContextMenuEnabled)
					{
						viewerContextMenuLoader.active = true
						viewerContextMenuLoader.item.popup(playbackMouseArea, mouse.x, mouse.y)
					}
					else if (mouse.button === Qt.MiddleButton)
					{
						window.toggleProgrammeDetails()
					}
				}
				onDoubleClicked: mouse =>
				{
					if (mouse.button === Qt.LeftButton)
					{
						window.setFullScreen(
							!window.windowState.fullScreen)
					}
				}
				onWheel: function(wheel)
				{
					registerPointerActivity()
					let delta = wheel.angleDelta.y
					if (delta === 0)
					{
						delta = wheel.pixelDelta.y
					}
					if (delta === 0)
					{
						return
					}
					window.adjustVolume(delta > 0 ? 1 : -1)
					wheel.accepted = true
				}

				Timer
				{
					id: cursorHideTimer
					interval: 1000
					onTriggered: playbackMouseArea.cursorVisible = false
				}
			}

			// Created on the first right-click, like the tool windows.
			Loader
			{
				id: viewerContextMenuLoader
				active: false
				sourceComponent: ViewerContextMenu
				{
					controller: window.appController
					playbackModel: window.playbackModel
					channelSearchAction: channelSearchAction
					channelListAction: channelListAction
					favouritesEditorAction: favouritesEditorAction
					favouritesPanelAction: favouritesPanelAction
					settingsAction: settingsAction
					minimalViewAction: minimalViewAction
					fullScreenAction: fullScreenAction
					programmeDetailsAction: programmeDetailsAction
					keyboardShortcutsAction: keyboardShortcutsAction
					playbackDiagnosticsAction: playbackDiagnosticsAction
					alwaysOnTopAction: alwaysOnTopAction
					startStopPlaybackAction: startStopPlaybackAction
					restartPlaybackAction: restartPlaybackAction
					videotextAction: videotextAction
					exitAction: exitAction
					mediaActions: mediaActions
					session: window.session
					onAboutRequested: aboutDialog.open()
				}
			}

		}

	}

	Item
	{
		id: viewerUiLayer
		parent: window.contentItem
		anchors.fill: parent
		anchors.topMargin: window.reservedMenuHeight
		z: 100

		ViewerFavouritesPane
		{
			id: favouritesPane
			visible: !window.osdVideotextVisible
			anchors.fill: parent
			z: 30
			controller: appController
			session: window.session
			paneEnabled: favouritesPanelAction.checked
				&& !window.compactVideoOnly
			panelTopInset: window.viewerOverlayTopInset
			edgeTopInset: window.menuOverlayMode
				? Math.max(24, mainMenuChrome.height)
				: 0
			bottomRevealInset: viewerOverlays.timeshiftRevealHeight
			transientRevealBlocked: viewerOverlays.timeshiftBarRevealed
			onChannelEditorRequested: channelListAction.trigger()
			onFavouritesEditorRequested: favouritesEditorAction.trigger()
			onTransientUiRequested: viewerOverlays.dismissTimeshift()
		}

		ViewerOverlayLayer
		{
			id: viewerOverlays
			visible: !window.osdVideotextVisible
			anchors.fill: parent
			anchors.rightMargin: favouritesPane.reservedWidth
			z: 20
			controller: appController
			session: window.session
			playbackModel: window.playbackModel
			presentationEnabled: !window.compactVideoOnly
			topReservedHeight: volumeOverlay.y
				+ volumeOverlay.height
				+ UiMetrics.overlayMargin
			diagnosticsVisible: window.playbackDiagnosticsVisible
			onVolumeAdjustmentRequested: steps => window.adjustVolume(steps)
			onTimeshiftRevealRequested: favouritesPane.dismissTransient()
			onSaveTimeshiftRequested: saveTimeshiftDialog.openForCurrentCache()
		}

		VolumeOverlay
		{
			id: volumeOverlay
			x: Math.max(
				0,
				(viewerUiLayer.width
					- favouritesPane.reservedWidth
					- width) / 2)
			y: Math.max(
				0,
				Math.min(
					window.viewerOverlayTopInset + UiMetrics.overlayMargin,
					viewerUiLayer.height - height))
			width: Math.max(
				0,
				Math.min(
					implicitWidth,
					viewerUiLayer.width
						- favouritesPane.reservedWidth
						- 2 * UiMetrics.overlayMargin))
			height: implicitHeight
			z: 40
			playbackModel: window.playbackModel
			accentColor: window.appController.programmeOverlayColor
			backgroundColor:
				window.appController.programmeOverlayBackgroundColor
			backgroundOpacity: window.appController.programmeOverlayOpacity
			suppressed: window.osdVideotextVisible
				|| window.compactVideoOnly
		}

		VideotextView
		{
			id: videotextOsd
			anchors.fill: parent
			z: 90
			visible: window.osdVideotextVisible
			playbackModel: window.playbackModel
			active: window.osdVideotextVisible
			opacityControlVisible: true
			backgroundOpacity: window.appController.videotextOpacity
			onCloseRequested: window.closeVideotextOsd()
			onOpacityRequested: window.cycleVideotextOpacity()
			onActivationRequested: window.cycleVideotextOpacity()
			onFullScreenToggleRequested: window.setFullScreen(
				!window.windowState.fullScreen)
		}

		Rectangle
		{
			anchors.centerIn: parent
			z: 85
			visible: channelNumberTimer.running
				&& !window.osdVideotextVisible
				&& !window.compactVideoOnly
			width: channelEntryRow.implicitWidth + 28
			height: channelEntryRow.implicitHeight + 18
			color: Qt.rgba(
				window.appController.programmeOverlayBackgroundColor.r,
				window.appController.programmeOverlayBackgroundColor.g,
				window.appController.programmeOverlayBackgroundColor.b,
				window.appController.programmeOverlayOpacity / 100)
			border.color: window.appController.programmeOverlayColor
			radius: 4

			RowLayout
			{
				id: channelEntryRow
				anchors.centerIn: parent
				spacing: 12

				Label
				{
					text: window.channelNumberEntry
					color: "white"
					font.pixelSize: 24
					font.bold: true
				}

				Rectangle
				{
					Layout.preferredWidth: 1
					Layout.preferredHeight: 30
					color: "#55ffffff"
				}

				Label
				{
					Layout.maximumWidth: 420
					text: window.appController.favouriteChannelName(
						Number(window.channelNumberEntry))
					color: "white"
					font.pixelSize: 18
					font.bold: true
					elide: Text.ElideRight
				}
			}
		}

	}

	Connections
	{
		target: window.playbackModel
		function onVideotextChanged()
		{
			if (!window.playbackModel.videotextAvailable)
			{
				window.closeVideotextOsd()
				videotextWindowLoader.item?.hide()
			}
		}
	}


	Item
	{
		anchors.top: parent.top
		anchors.left: parent.left
		anchors.right: parent.right
		height: 12
		z: 350
		visible: window.menuOverlayMode
			&& !window.fullScreenMenuVisible

		HoverHandler
		{
			onHoveredChanged:
			{
				if (hovered)
				{
					window.fullScreenMenuVisible = true
				}
			}
		}
	}

	WindowResizeHandle
	{
		anchors.top: parent.top
		anchors.bottom: parent.bottom
		anchors.left: parent.left
		width: UiMetrics.resizeBorderWidth
		z: 400
		resizeEdges: Qt.LeftEdge
		resizeCursor: Qt.SizeHorCursor
	}

	WindowResizeHandle
	{
		anchors.top: parent.top
		anchors.bottom: parent.bottom
		anchors.right: parent.right
		width: UiMetrics.resizeBorderWidth
		z: 400
		resizeEdges: Qt.RightEdge
		resizeCursor: Qt.SizeHorCursor
	}

	WindowResizeHandle
	{
		anchors.top: parent.top
		anchors.left: parent.left
		anchors.right: parent.right
		height: UiMetrics.resizeBorderWidth
		z: 400
		resizeEdges: Qt.TopEdge
		resizeCursor: Qt.SizeVerCursor
	}

	WindowResizeHandle
	{
		anchors.bottom: parent.bottom
		anchors.left: parent.left
		anchors.right: parent.right
		height: UiMetrics.resizeBorderWidth
		z: 400
		resizeEdges: Qt.BottomEdge
		resizeCursor: Qt.SizeVerCursor
	}

	WindowResizeHandle
	{
		anchors.top: parent.top
		anchors.left: parent.left
		width: UiMetrics.resizeCornerSize
		height: UiMetrics.resizeCornerSize
		z: 401
		resizeEdges: Qt.LeftEdge | Qt.TopEdge
		resizeCursor: Qt.SizeFDiagCursor
	}

	WindowResizeHandle
	{
		anchors.top: parent.top
		anchors.right: parent.right
		width: UiMetrics.resizeCornerSize
		height: UiMetrics.resizeCornerSize
		z: 401
		resizeEdges: Qt.RightEdge | Qt.TopEdge
		resizeCursor: Qt.SizeBDiagCursor
	}

	WindowResizeHandle
	{
		anchors.bottom: parent.bottom
		anchors.left: parent.left
		width: UiMetrics.resizeCornerSize
		height: UiMetrics.resizeCornerSize
		z: 401
		resizeEdges: Qt.LeftEdge | Qt.BottomEdge
		resizeCursor: Qt.SizeBDiagCursor
	}

	WindowResizeHandle
	{
		anchors.bottom: parent.bottom
		anchors.right: parent.right
		width: UiMetrics.resizeCornerSize
		height: UiMetrics.resizeCornerSize
		z: 401
		resizeEdges: Qt.RightEdge | Qt.BottomEdge
		resizeCursor: Qt.SizeFDiagCursor
	}
}
