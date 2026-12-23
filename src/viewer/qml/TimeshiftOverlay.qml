import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Pane
{
	id: timeshiftOverlay
	required property var playbackModel
	required property bool timeshiftEnabled
	required property bool revealed
	readonly property bool pointerActive:
		overlayHoverHandler.hovered || seekSlider.pressed
	readonly property real displayedPosition: seekSlider.pressed
		? seekSlider.value
		: playbackModel.timeshiftPositionMilliseconds
	property bool previewPending: false
	property bool previewInFlight: false
	property real dragEarliestMilliseconds: 0
	property real dragLiveMilliseconds: 1
	signal saveRequested()
	readonly property bool mediaFile: playbackModel.mediaFileMode === true
	// Reserve the end of the track for Live outside the slider's time range.
	readonly property real liveSnapPixels: mediaFile ? 0 : 10
	readonly property bool liveSnapped: seekSlider.pressed && seekSlider.atLiveStop

	component TransportButton: ToolButton
	{
		id: transportButton
		property string iconKind
		property color iconColor: transportButton.palette.buttonText
		property string toolTipText
		Layout.preferredWidth: 32
		Layout.preferredHeight: 28
		focusPolicy: Qt.NoFocus
		contentItem: TransportIcon
		{
			kind: transportButton.iconKind
			iconColor: transportButton.iconColor
			opacity: transportButton.enabled ? 1 : 0.4
		}
		ToolTip.visible: hovered && toolTipText.length > 0
		ToolTip.delay: 600
		ToolTip.text: toolTipText
	}

	Binding
	{
		target: timeshiftOverlay
		property: "dragEarliestMilliseconds"
		value: timeshiftOverlay.playbackModel.timeshiftEarliestMilliseconds
		when: !seekSlider.pressed
		restoreMode: Binding.RestoreNone
	}

	Binding
	{
		target: timeshiftOverlay
		property: "dragLiveMilliseconds"
		value: timeshiftOverlay.playbackModel.timeshiftLiveMilliseconds
		when: !seekSlider.pressed
		restoreMode: Binding.RestoreNone
	}

	Timer
	{
		interval: 200
		repeat: true
		running: seekSlider.pressed
		onTriggered:
		{
			if (timeshiftOverlay.previewPending && !timeshiftOverlay.previewInFlight
				&& !timeshiftOverlay.liveSnapped)
			{
				timeshiftOverlay.previewPending = false
				timeshiftOverlay.previewInFlight = true
				timeshiftOverlay.playbackModel.previewTimeshift(Math.round(seekSlider.value))
			}
		}
	}

	Connections
	{
		target: timeshiftOverlay.playbackModel
		function onVideoReadyChanged()
		{
			if (timeshiftOverlay.playbackModel.videoReady)
			{
				timeshiftOverlay.previewInFlight = false
			}
		}
	}

	function durationText(milliseconds)
	{
		const totalSeconds = Math.max(0, Math.round(milliseconds / 1000))
		const hours = Math.floor(totalSeconds / 3600)
		const minutes = Math.floor((totalSeconds % 3600) / 60)
		const seconds = totalSeconds % 60
		const paddedMinutes = minutes.toString().padStart(2, "0")
		const paddedSeconds = seconds.toString().padStart(2, "0")
		return hours > 0
			? hours.toString() + ":" + paddedMinutes + ":" + paddedSeconds
			: paddedMinutes + ":" + paddedSeconds
	}

	function seekBy(milliseconds)
	{
		playbackModel.seekTimeshift(Math.max(
			playbackModel.timeshiftEarliestMilliseconds,
			Math.min(
				playbackModel.timeshiftLiveMilliseconds,
				playbackModel.timeshiftPositionMilliseconds + milliseconds)))
	}

	visible: playbackModel.active && revealed
	implicitHeight: 40
	leftPadding: 0
	rightPadding: 0
	topPadding: 4
	bottomPadding: 4
	background: Rectangle
	{
		color: timeshiftOverlay.palette.window

		Rectangle
		{
			anchors.top: parent.top
			anchors.left: parent.left
			anchors.right: parent.right
			height: 1
			color: timeshiftOverlay.palette.mid
		}
	}

	HoverHandler
	{
		id: overlayHoverHandler
		cursorShape: Qt.ArrowCursor
	}

	MouseArea
	{
		anchors.fill: parent
		acceptedButtons: Qt.AllButtons
	}

	RowLayout
	{
		anchors.fill: parent
		anchors.leftMargin: 2
		anchors.rightMargin: 2
		spacing: 4

		TransportButton
		{
			objectName: "timeshiftPauseButton"
			visible: timeshiftOverlay.timeshiftEnabled
			iconKind: timeshiftOverlay.playbackModel.timeshiftPaused
				? "play" : "pause"
			toolTipText: timeshiftOverlay.playbackModel.timeshiftPaused
				? qsTr("Resume (Space)") : qsTr("Pause (Space)")
			enabled: timeshiftOverlay.playbackModel.timeshiftAvailable
			onClicked: timeshiftOverlay.playbackModel.toggleTimeshiftPause()
		}

		Label
		{
			visible: timeshiftOverlay.timeshiftEnabled
			Layout.preferredWidth: 58
			text: !timeshiftOverlay.playbackModel.timeshiftAvailable
				? qsTr("Buffering…")
				: timeshiftOverlay.mediaFile
				? timeshiftOverlay.durationText(
					timeshiftOverlay.displayedPosition
						- timeshiftOverlay.playbackModel.timeshiftEarliestMilliseconds)
				: timeshiftOverlay.liveSnapped
					|| (timeshiftOverlay.playbackModel.timeshiftAtLiveEdge
						&& !timeshiftOverlay.playbackModel.timeshiftPaused
						&& !seekSlider.pressed)
					? qsTr("LIVE")
					: "−" + timeshiftOverlay.durationText(
						timeshiftOverlay.playbackModel.timeshiftLiveMilliseconds
							- timeshiftOverlay.displayedPosition)
			font.bold: true
			font.pixelSize: 12
			color: timeshiftOverlay.playbackModel.timeshiftAtLiveEdge
				? timeshiftOverlay.palette.highlight
				: timeshiftOverlay.palette.text
			horizontalAlignment: Text.AlignRight
		}

		Slider
		{
			id: seekSlider
			objectName: "timeshiftSeekSlider"
			readonly property bool atLiveStop: !timeshiftOverlay.mediaFile && position >= 1
			readonly property bool showLive: pressed ? atLiveStop
				: !timeshiftOverlay.mediaFile && timeshiftOverlay.playbackModel.timeshiftAtLiveEdge
			rightPadding: leftPadding + timeshiftOverlay.liveSnapPixels
			Layout.fillWidth: true
			Layout.fillHeight: true
			visible: timeshiftOverlay.timeshiftEnabled
			enabled: timeshiftOverlay.playbackModel.timeshiftAvailable
			from: timeshiftOverlay.dragEarliestMilliseconds
			to: Math.max(
				from + 1,
				timeshiftOverlay.dragLiveMilliseconds)
			snapMode: Slider.NoSnap
			background: Rectangle
			{
				x: seekSlider.leftPadding
				y: seekSlider.topPadding
					+ seekSlider.availableHeight / 2 - height / 2
				width: seekSlider.availableWidth + timeshiftOverlay.liveSnapPixels
				height: 5
				radius: 2
				color: Qt.rgba(
					timeshiftOverlay.palette.buttonText.r,
					timeshiftOverlay.palette.buttonText.g,
					timeshiftOverlay.palette.buttonText.b,
					0.32)
				border.width: 1
				border.color: Qt.rgba(
					timeshiftOverlay.palette.buttonText.r,
					timeshiftOverlay.palette.buttonText.g,
					timeshiftOverlay.palette.buttonText.b,
					0.48)

				Rectangle
				{
					width: Math.max(
						0,
						Math.min(
							parent.width,
							seekHandle.x - seekSlider.leftPadding))
					height: parent.height
					radius: parent.radius
					color: timeshiftOverlay.palette.highlight
				}
			}
			handle: Rectangle
			{
				id: seekHandle
				x: seekSlider.leftPadding + (seekSlider.showLive
					? seekSlider.availableWidth - width + timeshiftOverlay.liveSnapPixels
					: seekSlider.visualPosition * (seekSlider.availableWidth - width))
				y: seekSlider.topPadding
					+ seekSlider.availableHeight / 2 - height / 2
				implicitWidth: 12
				implicitHeight: 12
				radius: 6
				color: seekSlider.pressed
					? timeshiftOverlay.palette.highlight
					: timeshiftOverlay.palette.button
				border.width: 1
				border.color: timeshiftOverlay.palette.highlight

				Behavior on x
				{
					enabled: !seekSlider.pressed
					&& !timeshiftOverlay.playbackModel.timeshiftAtLiveEdge
					NumberAnimation
					{
						duration: 160
						easing.type: Easing.OutCubic
					}
				}
			}
			onPressedChanged:
			{
				if (!pressed)
				{
					timeshiftOverlay.previewPending = false
					timeshiftOverlay.previewInFlight = false
					if (atLiveStop)
					{
						timeshiftOverlay.playbackModel.jumpToLive()
					}
					else
					{
						timeshiftOverlay.playbackModel.seekTimeshift(Math.round(value))
					}
				}
			}
			onMoved:
			{
				if (pressed)
				{
					timeshiftOverlay.previewPending = true
				}
				else
				{
					timeshiftOverlay.playbackModel.seekTimeshift(Math.round(value))
				}
			}

			Binding
			{
				target: seekSlider
				property: "value"
				value: timeshiftOverlay.playbackModel
					.timeshiftPositionMilliseconds
				when: !seekSlider.pressed
				restoreMode: Binding.RestoreBindingOrValue
			}

			WheelHandler
			{
				onWheel: event =>
				{
					let delta = event.angleDelta.y
					if (delta === 0)
					{
						delta = event.pixelDelta.y
					}
					if (delta !== 0)
					{
						timeshiftOverlay.seekBy(delta > 0 ? 30000 : -30000)
						event.accepted = true
					}
				}
			}
		}

		Label
		{
			Layout.preferredWidth: 54
			text: timeshiftOverlay.durationText(
				timeshiftOverlay.playbackModel.timeshiftLiveMilliseconds
					- timeshiftOverlay.playbackModel.timeshiftEarliestMilliseconds)
			color: timeshiftOverlay.palette.text
			opacity: 0.75
			font.pixelSize: 12
			visible: timeshiftOverlay.timeshiftEnabled
				&& timeshiftOverlay.playbackModel.timeshiftAvailable
		}

		Button
		{
			Layout.preferredWidth: 52
			Layout.preferredHeight: 28
			text: qsTr("Live")
			visible: timeshiftOverlay.timeshiftEnabled
				&& !timeshiftOverlay.mediaFile
			enabled: timeshiftOverlay.playbackModel.timeshiftAvailable
				&& !timeshiftOverlay.playbackModel.timeshiftAtLiveEdge
			onClicked: timeshiftOverlay.playbackModel.jumpToLive()
		}

		Item
		{
			Layout.fillWidth: true
			visible: !timeshiftOverlay.timeshiftEnabled
		}

		TransportButton
		{
			objectName: "timeshiftSaveButton"
			visible: timeshiftOverlay.timeshiftEnabled
				&& !timeshiftOverlay.mediaFile
				&& !timeshiftOverlay.playbackModel.timeshiftSaveActive
			iconKind: "save"
			toolTipText: qsTr("Save part of the timeshift buffer…")
			enabled: timeshiftOverlay.playbackModel.timeshiftAvailable
			onClicked: timeshiftOverlay.saveRequested()
		}

		Label
		{
			Layout.preferredWidth: 32
			horizontalAlignment: Text.AlignHCenter
			visible: timeshiftOverlay.playbackModel.timeshiftSaveActive
			text: Math.round(
				timeshiftOverlay.playbackModel.timeshiftSaveProgress * 100) + "%"
			font.pixelSize: 11
			color: timeshiftOverlay.palette.text

			ToolTip.visible: saveProgressHover.hovered
			ToolTip.text: qsTr("Saving timeshift range…")

			HoverHandler
			{
				id: saveProgressHover
			}
		}

		Button
		{
			objectName: "returnToLiveButton"
			Layout.preferredHeight: 28
			visible: timeshiftOverlay.mediaFile
			text: qsTr("Live TV")
			focusPolicy: Qt.NoFocus
			onClicked: timeshiftOverlay.playbackModel.restart()
		}

		TransportButton
		{
			objectName: "recordButton"
			visible: !timeshiftOverlay.mediaFile
			Layout.preferredWidth: timeshiftOverlay.playbackModel.recording
				? implicitWidth : 32
			contentItem: RowLayout
			{
				spacing: 4

				TransportIcon
				{
					Layout.preferredWidth: 16
					Layout.preferredHeight: 16
					kind: "record"
					iconColor: timeshiftOverlay.playbackModel.recording
						? "#e53935" : timeshiftOverlay.palette.buttonText
				}

				Label
				{
					visible: timeshiftOverlay.playbackModel.recording
					text: timeshiftOverlay.durationText(
						timeshiftOverlay.playbackModel.recordingElapsedMilliseconds)
					font.pixelSize: 12
					color: timeshiftOverlay.palette.buttonText
				}
			}
			toolTipText: timeshiftOverlay.playbackModel.recording
				? qsTr("Stop recording (R)") : qsTr("Record (R)")
			onClicked: timeshiftOverlay.playbackModel.toggleRecording()
		}
	}
}
