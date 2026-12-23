import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item
{
	id: overlayLayer
	required property var controller
	required property var playbackModel
	// The window's channel session; the shared controller without one.
	property var session: null
	readonly property var channelSession: session ?? controller
	required property bool presentationEnabled
	required property real topReservedHeight
	required property bool diagnosticsVisible
	signal volumeAdjustmentRequested(int steps)
	signal timeshiftRevealRequested()
	signal saveTimeshiftRequested()
	// A playing media file has no programme guide; the channel behind it
	// returns with its guide when file playback ends.
	readonly property bool mediaFilePlaying: playbackModel.mediaFileMode === true
	readonly property bool programmeGuideEnabled:
		presentationEnabled && !mediaFilePlaying
	readonly property bool compactProgrammeVisible:
		programmeGuideEnabled && programmeOverlay.visible
	readonly property bool extendedProgrammeVisible:
		programmeGuideEnabled && programmeDetailsOverlay.visible
	readonly property bool mediaInfoVisible:
		presentationEnabled && mediaInfoOverlay.visible
	readonly property bool mediaInfoExpanded:
		mediaInfoVisible && mediaInfoOverlay.expanded
	readonly property bool shortcutsVisible:
		presentationEnabled && keyboardShortcutsOverlay.visible
	readonly property bool programmeInputActive:
		compactProgrammeVisible || extendedProgrammeVisible
	readonly property bool dismissibleOverlayVisible:
		programmeInputActive || mediaInfoVisible || shortcutsVisible
	readonly property real baseProgrammeScale:
		controller.programmeOverlaySize / 100 * 1.75
	readonly property real videoViewportHeight:
		Math.min(
			height,
			width / Math.max(0.01, playbackModel.videoAspectRatio))
	readonly property real videoViewportScale:
		controller.programmeOverlayScaleWithVideo
			? videoViewportHeight / 1080
			: 1
	readonly property real programmeScale:
		baseProgrammeScale * videoViewportScale
	readonly property real programmeBottomInset: 40
	readonly property real timeshiftRevealHeight:
		playbackModel.active
			? timeshiftOverlay.implicitHeight
			: 0
	property bool timeshiftBarRevealed: false
	onPresentationEnabledChanged:
	{
		if (!presentationEnabled)
		{
			keyboardShortcutsOverlay.dismiss()
			programmeDetailsOverlay.dismiss()
			programmeOverlay.dismiss()
		}
	}
	onMediaFilePlayingChanged:
	{
		if (mediaFilePlaying)
		{
			programmeDetailsOverlay.dismiss()
			programmeOverlay.dismiss()
			if (presentationEnabled)
			{
				mediaInfoOverlay.showTemporarily()
			}
		}
		else
		{
			mediaInfoOverlay.dismiss()
		}
	}

	// In file playback these show the file's information instead.
	function showProgramme()
	{
		if (programmeGuideEnabled)
		{
			programmeOverlay.show()
		}
		else if (presentationEnabled && mediaFilePlaying)
		{
			mediaInfoOverlay.toggle()
		}
	}

	function showProgrammeTemporarily()
	{
		if (programmeGuideEnabled)
		{
			programmeOverlay.showTemporarily()
		}
		else if (presentationEnabled && mediaFilePlaying)
		{
			mediaInfoOverlay.showTemporarily()
		}
	}

	function revealTimeshift()
	{
		if (!timeshiftBarRevealed)
		{
			timeshiftBarRevealed = true
			timeshiftRevealRequested()
		}
	}

	function dismissTimeshift()
	{
		timeshiftHideTimer.stop()
		timeshiftBarRevealed = false
	}

	function navigateProgramme(offset)
	{
		if (programmeGuideEnabled)
		{
			programmeOverlay.navigate(offset)
		}
	}

	function toggleProgrammeDetails()
	{
		if (presentationEnabled && mediaFilePlaying)
		{
			mediaInfoOverlay.toggleExpanded()
			return
		}
		if (!programmeGuideEnabled)
		{
			return
		}
		if (programmeDetailsOverlay.visible)
		{
			programmeDetailsOverlay.dismiss()
			return
		}
		programmeOverlay.showChannel(channelSession.activeChannelIdentity)
		programmeDetailsOverlay.show(channelSession.activeChannelIdentity)
	}

	function toggleShortcuts()
	{
		if (presentationEnabled)
		{
			keyboardShortcutsOverlay.toggle()
		}
	}

	function dismissTopOverlay()
	{
		if (keyboardShortcutsOverlay.visible)
		{
			keyboardShortcutsOverlay.dismiss()
		}
		else if (programmeDetailsOverlay.visible)
		{
			programmeDetailsOverlay.dismiss()
		}
		else if (mediaInfoOverlay.visible)
		{
			mediaInfoOverlay.dismiss()
		}
		else
		{
			programmeOverlay.dismiss()
		}
	}

	function dismissForVideotext()
	{
		keyboardShortcutsOverlay.dismiss()
		programmeDetailsOverlay.dismiss()
		programmeOverlay.dismiss()
		mediaInfoOverlay.dismiss()
		dismissTimeshift()
	}

	Timer
	{
		id: timeshiftHideTimer
		interval: 220
		onTriggered:
		{
			if (!timeshiftEdgeHover.hovered
				&& !timeshiftOverlay.pointerActive)
			{
				overlayLayer.timeshiftBarRevealed = false
			}
		}
	}

	Connections
	{
		target: overlayLayer.playbackModel
		function onActiveChanged()
		{
			if (!overlayLayer.playbackModel.active)
			{
				overlayLayer.timeshiftBarRevealed = false
			}
		}
	}

	Item
	{
		id: programmeStack
		anchors.left: parent.left
		anchors.right: parent.right
		anchors.bottom: parent.bottom
		anchors.leftMargin: UiMetrics.overlayMargin
		anchors.rightMargin: UiMetrics.overlayMargin
		anchors.bottomMargin: UiMetrics.overlayMargin
			+ overlayLayer.programmeBottomInset
		height: (mediaInfoOverlay.visible
				? mediaInfoOverlay.height
				: programmeOverlay.height)
			+ (programmeDetailsOverlay.visible
				? UiMetrics.overlayMargin + programmeDetailsOverlay.height
				: 0)
		z: 20

		ProgrammeOverlay
		{
			id: programmeOverlay
			anchors.horizontalCenter: parent.horizontalCenter
			anchors.bottom: parent.bottom
			height: implicitHeight
			width: Math.max(
				0,
				Math.min(
					parent.width,
					overlayLayer.width
						* overlayLayer.controller.programmeOverlayWidth / 100))
			controller: overlayLayer.controller
			session: overlayLayer.session
			sizeScale: overlayLayer.programmeScale
			presentationEnabled: overlayLayer.programmeGuideEnabled
			focusAllowed: !programmeDetailsOverlay.visible
				&& !keyboardShortcutsOverlay.visible
			extensionVisible: programmeDetailsOverlay.visible
			onChannelSelectionChanged: channelIdentity =>
			{
				if (programmeDetailsOverlay.visible)
				{
					programmeDetailsOverlay.show(channelIdentity)
				}
			}
			onVolumeAdjustmentRequested: steps =>
				overlayLayer.volumeAdjustmentRequested(steps)
		}

		MediaInfoOverlay
		{
			id: mediaInfoOverlay
			anchors.horizontalCenter: parent.horizontalCenter
			anchors.bottom: parent.bottom
			height: Math.min(
				implicitHeight,
				overlayLayer.height
					- overlayLayer.topReservedHeight
					- 2 * UiMetrics.overlayMargin
					- overlayLayer.programmeBottomInset)
			width: programmeOverlay.width
			controller: overlayLayer.controller
			playbackModel: overlayLayer.playbackModel
			sizeScale: overlayLayer.programmeScale
			presentationEnabled: overlayLayer.presentationEnabled
		}

		ProgrammeDetailsOverlay
		{
			id: programmeDetailsOverlay
			anchors.horizontalCenter: parent.horizontalCenter
			anchors.bottom: programmeOverlay.top
			anchors.bottomMargin: UiMetrics.overlayMargin
			width: programmeOverlay.width
			height: Math.max(
				0,
				Math.min(
					implicitHeight,
							overlayLayer.height
								- overlayLayer.topReservedHeight
								- 2 * UiMetrics.overlayMargin
								- overlayLayer.programmeBottomInset
								- programmeOverlay.height))
			controller: overlayLayer.controller
			session: overlayLayer.session
			sizeScale: overlayLayer.programmeScale
			focusAllowed: !keyboardShortcutsOverlay.visible
			onChannelSelectionChanged: channelIdentity =>
			{
				programmeOverlay.showChannel(channelIdentity)
			}
			onVolumeAdjustmentRequested: steps =>
				overlayLayer.volumeAdjustmentRequested(steps)
		}
	}

	TimeshiftOverlay
	{
		id: timeshiftOverlay
		anchors.left: parent.left
		anchors.right: parent.right
		anchors.bottom: parent.bottom
		height: implicitHeight
		z: 25
		playbackModel: overlayLayer.playbackModel
		timeshiftEnabled: overlayLayer.controller.timeshiftEnabled
			|| overlayLayer.playbackModel.mediaFileMode
		revealed: overlayLayer.timeshiftBarRevealed
			|| overlayLayer.playbackModel.timeshiftPaused
		onSaveRequested: overlayLayer.saveTimeshiftRequested()
		onPointerActiveChanged:
		{
			if (pointerActive)
			{
				timeshiftHideTimer.stop()
			}
			else
			{
				timeshiftHideTimer.restart()
			}
		}
	}

	Item
	{
		anchors.left: parent.left
		anchors.right: parent.right
		anchors.bottom: parent.bottom
		height: 8
		z: 24
		visible: overlayLayer.playbackModel.active

		HoverHandler
		{
			id: timeshiftEdgeHover
			cursorShape: Qt.ArrowCursor
			onHoveredChanged:
			{
				if (hovered)
				{
					timeshiftHideTimer.stop()
					overlayLayer.revealTimeshift()
				}
				else
				{
					timeshiftHideTimer.restart()
				}
			}
		}
	}

	Rectangle
	{
		id: recordingIndicator
		anchors.top: parent.top
		anchors.topMargin: overlayLayer.topReservedHeight + UiMetrics.overlayMargin
		anchors.right: parent.right
		anchors.rightMargin: UiMetrics.overlayMargin
		width: recordingRow.implicitWidth + 16
		height: recordingRow.implicitHeight + 8
		radius: height / 2
		color: "#b0000000"
		z: 26
		visible: overlayLayer.playbackModel.recording

		RowLayout
		{
			id: recordingRow
			anchors.centerIn: parent
			spacing: 6

			Rectangle
			{
				Layout.preferredWidth: 10
				Layout.preferredHeight: 10
				radius: 5
				color: "#e53935"

				SequentialAnimation on opacity
				{
					running: recordingIndicator.visible
					loops: Animation.Infinite
					NumberAnimation { to: 0.35; duration: 900 }
					NumberAnimation { to: 1; duration: 900 }
				}
			}

			Label
			{
				text: qsTr("REC")
				color: "white"
				font.bold: true
				font.pixelSize: 12
			}
		}

		ToolTip.visible: recordingHover.hovered
		ToolTip.text: overlayLayer.playbackModel.recordingPath

		HoverHandler
		{
			id: recordingHover
		}
	}

	PlaybackDiagnosticsOverlay
	{
		id: diagnosticsOverlay
		anchors.top: parent.top
		anchors.topMargin: overlayLayer.topReservedHeight
		anchors.left: parent.left
		anchors.leftMargin: UiMetrics.overlayMargin
		width: Math.max(
			0,
			Math.min(
				UiMetrics.overlayMaximumWidth,
				overlayLayer.width - 2 * UiMetrics.overlayMargin))
		height: Math.max(
			0,
			Math.min(
				implicitHeight,
					(programmeOverlay.visible || mediaInfoOverlay.visible
						? programmeStack.y
						: overlayLayer.height - UiMetrics.overlayMargin)
					- y - UiMetrics.overlayMargin))
		z: 30
		visible: overlayLayer.presentationEnabled
			&& overlayLayer.diagnosticsVisible
		playbackModel: overlayLayer.playbackModel
	}

	KeyboardShortcutsOverlay
	{
		id: keyboardShortcutsOverlay
		anchors.centerIn: parent
		width: Math.max(
			0,
			Math.min(
				720,
				parent.width - 2 * UiMetrics.overlayMargin))
		height: Math.max(
			0,
			Math.min(
				580,
				parent.height - 2 * UiMetrics.overlayMargin))
		z: 40
		controller: overlayLayer.controller
		onVisibleChanged:
		{
			if (!visible)
			{
				if (programmeDetailsOverlay.visible)
				{
					programmeDetailsOverlay.forceActiveFocus()
				}
				else if (programmeOverlay.visible)
				{
					programmeOverlay.forceActiveFocus()
				}
			}
		}
	}
}
