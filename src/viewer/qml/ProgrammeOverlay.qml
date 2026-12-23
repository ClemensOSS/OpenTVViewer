pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item
{
	id: overlay
	required property var controller
	// The window's channel session; the shared controller without one.
	property var session: null
	readonly property var channelSession: session ?? controller
	required property real sizeScale
	required property bool presentationEnabled
	signal volumeAdjustmentRequested(int steps)
	signal channelSelectionChanged(string channelIdentity)
	property bool focusAllowed: true
	property bool extensionVisible: false
	property bool manuallyPinned: false
	property double nowMilliseconds: Date.now()
	property var selectedChannel: ({})
	readonly property var currentProgramme:
		selectedChannel.currentProgramme || ({})
	readonly property var nextProgramme:
		selectedChannel.nextProgramme || ({})
	readonly property bool selectedChannelHasPicon:
		selectedChannel.picon
			&& selectedChannel.picon.toString().length > 0
	readonly property color accentColor: controller.programmeOverlayColor
	readonly property color backgroundColor:
		controller.programmeOverlayBackgroundColor
	readonly property real programmeProgress:
	{
		if (!currentProgramme.available)
		{
			return 0
		}
		const start = new Date(currentProgramme.startTime).getTime()
		const end = new Date(currentProgramme.endTime).getTime()
		return end > start
			? Math.max(0, Math.min(1, (nowMilliseconds - start) / (end - start)))
			: 0
	}
	readonly property int remainingMinutes:
	{
		if (!currentProgramme.available)
		{
			return 0
		}
		const end = new Date(currentProgramme.endTime).getTime()
		return Math.max(0, Math.ceil((end - nowMilliseconds) / 60000))
	}
	implicitHeight: Math.round(98 * sizeScale)
	visible: presentationEnabled
		&& (extensionVisible || manuallyPinned || hideTimer.running)
		&& channelSession.activeChannelIdentity.length > 0
	onPresentationEnabledChanged:
	{
		if (!presentationEnabled)
		{
			dismiss()
		}
	}
	focus: visible && focusAllowed
	onVisibleChanged:
	{
		if (visible && focusAllowed)
		{
			forceActiveFocus()
		}
	}
	onFocusAllowedChanged:
	{
		if (visible && focusAllowed)
		{
			forceActiveFocus()
		}
	}
	onExtensionVisibleChanged:
	{
		if (extensionVisible)
		{
			hideTimer.stop()
		}
	}
	Keys.priority: Keys.BeforeItem
	Keys.onPressed: event =>
	{
		if (event.key === Qt.Key_Up || event.key === Qt.Key_K)
		{
			navigate(1)
			event.accepted = true
		}
		else if (event.key === Qt.Key_Down || event.key === Qt.Key_J)
		{
			navigate(-1)
			event.accepted = true
		}
		else if (event.key === Qt.Key_Left || event.key === Qt.Key_H)
		{
			volumeAdjustmentRequested(-1)
			event.accepted = true
		}
		else if (event.key === Qt.Key_Right || event.key === Qt.Key_L)
		{
			volumeAdjustmentRequested(1)
			event.accepted = true
		}
		else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
			&& !(event.modifiers & Qt.ShiftModifier))
		{
			toggle()
			event.accepted = true
		}
		else if (event.key === Qt.Key_Escape)
		{
			dismiss()
			event.accepted = true
		}
	}

	function timeRange(programme)
	{
		return programme.available
			? Qt.formatTime(programme.startTime, "HH:mm")
				+ "–"
				+ Qt.formatTime(programme.endTime, "HH:mm")
			: ""
	}

	function restartHideTimer()
	{
		if (!extensionVisible && !manuallyPinned)
		{
			hideTimer.restart()
		}
	}

	function show()
	{
		if (!presentationEnabled)
		{
			return
		}
		manuallyPinned = true
		hideTimer.stop()
		showActiveChannel()
	}

	function showTemporarily()
	{
		if (!presentationEnabled)
		{
			return
		}
		manuallyPinned = false
		showActiveChannel()
		restartHideTimer()
	}

	function showActiveChannel()
	{
		if (channelSession.activeChannelIdentity.length > 0)
		{
			setSelectedChannel(controller.adjacentFavourite(
				channelSession.activeChannelIdentity,
				0))
			nowMilliseconds = Date.now()
		}
	}

	function setSelectedChannel(channel)
	{
		const previousIdentity = selectedChannel.channelIdentity || ""
		selectedChannel = channel
		const channelIdentity = channel.channelIdentity || ""
		if (channelIdentity && channelIdentity !== previousIdentity)
		{
			channelSelectionChanged(channelIdentity)
		}
	}

	function navigate(offset)
	{
		if (!presentationEnabled)
		{
			return
		}
		const baseIdentity = visible && selectedChannel.channelIdentity
			? selectedChannel.channelIdentity
			: channelSession.activeChannelIdentity
		// Browses the bouquet open in the channel pane, like + and −.
		const candidate = controller.adjacentFavourite(
			baseIdentity,
			offset,
			session?.stepBouquetId ?? "")
		if (candidate.channelIdentity)
		{
			setSelectedChannel(candidate)
			nowMilliseconds = Date.now()
			restartHideTimer()
		}
	}

	function showChannel(channelIdentity)
	{
		if (!presentationEnabled)
		{
			return
		}
		const channel = controller.adjacentFavourite(channelIdentity, 0)
		if (channel.channelIdentity)
		{
			setSelectedChannel(channel)
			nowMilliseconds = Date.now()
			restartHideTimer()
		}
	}

	function toggle()
	{
		if (!visible)
		{
			show()
			return
		}
		const selectedIdentity = selectedChannel.channelIdentity || ""
		if (selectedIdentity.length > 0
			&& selectedIdentity !== channelSession.activeChannelIdentity)
		{
			channelSession.selectChannel(selectedIdentity)
			return
		}
		manuallyPinned = false
		hideTimer.stop()
	}

	function dismiss()
	{
		manuallyPinned = false
		hideTimer.stop()
	}

	function toggleVisibility()
	{
		if (visible)
		{
			dismiss()
		}
		else
		{
			show()
		}
	}

	Timer
	{
		id: hideTimer
		interval: 5000
	}

	Timer
	{
		interval: 1000
		running: overlay.visible
		repeat: true
		onTriggered: overlay.nowMilliseconds = Date.now()
	}

	// Only this window's channel changes show the overlay; other windows
	// switch channels independently. QML hears these signals before the
	// window's playback does, so the overlay is shown once playback has
	// left a media file, whose information hides the programme guide.
	Connections
	{
		target: overlay.channelSession
		ignoreUnknownSignals: true
		function onActiveChannelChanged()
		{
			Qt.callLater(overlay.showTemporarily)
		}

		// Selecting the channel again, for example to return to it from a
		// media file, shows it like a channel change.
		function onActiveChannelReselected()
		{
			Qt.callLater(overlay.showTemporarily)
		}
	}

	Connections
	{
		target: overlay.controller
		function onProgrammeGuideChanged()
		{
			if (overlay.visible && overlay.selectedChannel.channelIdentity)
			{
				overlay.selectedChannel = overlay.controller.adjacentFavourite(
					overlay.selectedChannel.channelIdentity,
					0)
			}
		}

		function onPiconsChanged()
		{
			if (overlay.visible && overlay.selectedChannel.channelIdentity)
			{
				overlay.selectedChannel = overlay.controller.adjacentFavourite(
					overlay.selectedChannel.channelIdentity,
					0)
			}
		}
	}

	Component.onCompleted: showTemporarily()

	Rectangle
	{
		anchors.fill: parent
		color: Qt.rgba(
			overlay.backgroundColor.r,
			overlay.backgroundColor.g,
			overlay.backgroundColor.b,
			overlay.controller.programmeOverlayOpacity / 100)
		border.color: "#55ffffff"
		border.width: 1
		radius: 4
	}

	RowLayout
	{
		anchors.fill: parent
		anchors.margins: Math.round(10 * overlay.sizeScale)
		spacing: Math.round(10 * overlay.sizeScale)
		opacity: overlay.controller.programmeOverlayTextOpacity / 100

		ColumnLayout
		{
			Layout.preferredWidth: Math.round(92 * overlay.sizeScale)
			Layout.minimumWidth: Layout.preferredWidth
			Layout.maximumWidth: Layout.preferredWidth
			Layout.fillHeight: true
			spacing: Math.round(2 * overlay.sizeScale)

			Label
			{
				Layout.fillWidth: true
				Layout.fillHeight: true
				text: overlay.selectedChannel.channelNumber >= 0
					? overlay.selectedChannel.channelNumber
					: "—"
				color: "white"
				font.pixelSize: Math.round(
					(overlay.selectedChannelHasPicon ? 20 : 30)
						* overlay.sizeScale)
				font.bold: true
				horizontalAlignment: Text.AlignHCenter
				verticalAlignment: Text.AlignVCenter
			}

			Image
			{
				Layout.fillWidth: true
				Layout.fillHeight: true
				Layout.preferredHeight: Math.round(48 * overlay.sizeScale)
				source: overlay.selectedChannel.picon || ""
				sourceSize.height: Math.max(
					1,
					Math.round(48 * overlay.sizeScale))
				fillMode: Image.PreserveAspectFit
				asynchronous: true
				cache: false
				visible: overlay.selectedChannelHasPicon
			}
		}

		Rectangle
		{
			Layout.preferredWidth: Math.max(1, Math.round(overlay.sizeScale))
			Layout.fillHeight: true
			color: "#36ffffff"
		}

		ColumnLayout
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			spacing: Math.round(2 * overlay.sizeScale)

			RowLayout
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.round(23 * overlay.sizeScale)
				spacing: Math.round(8 * overlay.sizeScale)

				Label
				{
					Layout.fillWidth: true
					text: overlay.selectedChannel.channelName || ""
					color: "white"
					font.pixelSize: Math.round(16 * overlay.sizeScale)
					font.bold: true
					elide: Text.ElideRight
				}

				Label
				{
					text: Qt.formatTime(new Date(overlay.nowMilliseconds), "HH:mm")
					color: "white"
					font.pixelSize: Math.round(14 * overlay.sizeScale)
				}
			}

			RowLayout
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.round(20 * overlay.sizeScale)
				spacing: Math.round(8 * overlay.sizeScale)

				Label
				{
					Layout.preferredWidth: Math.round(42 * overlay.sizeScale)
					text: qsTr("NOW")
					color: overlay.accentColor
					font.pixelSize: Math.round(12 * overlay.sizeScale)
					font.bold: true
				}

				Label
				{
					Layout.preferredWidth: Math.round(92 * overlay.sizeScale)
					text: overlay.timeRange(overlay.currentProgramme)
					color: "#d5e0e8"
					font.pixelSize: Math.round(12 * overlay.sizeScale)
				}

				Label
				{
					Layout.fillWidth: true
					text: overlay.currentProgramme.available
						? overlay.currentProgramme.title
						: qsTr("Programme information unavailable")
					color: "white"
					font.pixelSize: Math.round(13 * overlay.sizeScale)
					font.bold: overlay.currentProgramme.available === true
					elide: Text.ElideRight
				}

				Label
				{
					Layout.preferredWidth: Math.round(68 * overlay.sizeScale)
					text: overlay.currentProgramme.available
						? qsTr("%1 min left").arg(overlay.remainingMinutes)
						: ""
					color: "#aebdca"
					font.pixelSize: Math.round(11 * overlay.sizeScale)
					horizontalAlignment: Text.AlignRight
				}
			}

			Rectangle
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.max(
					2,
					Math.round(3 * overlay.sizeScale))
				color: "#465562"
				radius: 1

				Rectangle
				{
					width: parent.width * overlay.programmeProgress
					height: parent.height
					color: overlay.accentColor
					radius: 1
				}
			}

			RowLayout
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.round(20 * overlay.sizeScale)
				spacing: Math.round(8 * overlay.sizeScale)

				Label
				{
					Layout.preferredWidth: Math.round(42 * overlay.sizeScale)
					text: qsTr("NEXT")
					color: "#9fb1bf"
					font.pixelSize: Math.round(12 * overlay.sizeScale)
					font.bold: true
				}

				Label
				{
					Layout.preferredWidth: Math.round(92 * overlay.sizeScale)
					text: overlay.timeRange(overlay.nextProgramme)
					color: "#aebdca"
					font.pixelSize: Math.round(12 * overlay.sizeScale)
				}

				Label
				{
					Layout.fillWidth: true
					text: overlay.nextProgramme.available
						? overlay.nextProgramme.title
						: qsTr("No following programme information")
					color: "#c2d0da"
					font.pixelSize: Math.round(12 * overlay.sizeScale)
					elide: Text.ElideRight
				}
			}
		}
	}
}
