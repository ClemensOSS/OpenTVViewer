pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The on-screen information for a playing media file, in place of the live
// channel's programme guide: the file's title, the recorded programme and
// channel where a recording's metadata names them, and the play position.
Item
{
	id: overlay
	required property var controller
	required property var playbackModel
	required property real sizeScale
	required property bool presentationEnabled
	// Shows the programme description below the summary.
	property bool expanded: false
	property bool manuallyPinned: false
	readonly property var info: playbackModel.mediaInfo || ({})
	readonly property string subtitle: info.subtitle || ""
	readonly property string description: info.description || ""
	readonly property var channel: info.channelIdentity
		? controller.adjacentFavourite(info.channelIdentity, 0)
		: ({})
	readonly property string piconSource:
		channel.picon ? channel.picon.toString() : ""
	readonly property color accentColor: controller.programmeOverlayColor
	readonly property color backgroundColor:
		controller.programmeOverlayBackgroundColor
	readonly property real positionMilliseconds:
		playbackModel.timeshiftPositionMilliseconds
			- playbackModel.timeshiftEarliestMilliseconds
	readonly property real durationMilliseconds:
		playbackModel.timeshiftLiveMilliseconds
			- playbackModel.timeshiftEarliestMilliseconds
	readonly property real compactHeight: Math.round(98 * sizeScale)
	implicitHeight: compactHeight
		+ (expanded && description.length > 0
			? descriptionLabel.implicitHeight + Math.round(12 * sizeScale)
			: 0)
	visible: presentationEnabled
		&& playbackModel.mediaFileMode === true
		&& (expanded || manuallyPinned || hideTimer.running)
	onPresentationEnabledChanged:
	{
		if (!presentationEnabled)
		{
			dismiss()
		}
	}

	function show()
	{
		manuallyPinned = true
		hideTimer.stop()
	}

	function showTemporarily()
	{
		if (!manuallyPinned && !expanded)
		{
			hideTimer.restart()
		}
	}

	function toggle()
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

	function toggleExpanded()
	{
		expanded = !expanded
		if (!expanded && !manuallyPinned)
		{
			hideTimer.restart()
		}
	}

	function dismiss()
	{
		expanded = false
		manuallyPinned = false
		hideTimer.stop()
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

	function detailsLine()
	{
		const parts = []
		if (subtitle.length > 0)
		{
			parts.push(subtitle)
		}
		if (info.channelName)
		{
			parts.push(info.channelName)
		}
		if (info.recordedAt)
		{
			parts.push(qsTr("Recorded %1").arg(
				info.recordedAt.toLocaleString(Qt.locale(), Locale.ShortFormat)))
		}
		return parts.length > 0 ? parts.join(" · ") : (info.fileName || "")
	}

	Timer
	{
		id: hideTimer
		interval: 5000
	}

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

	ColumnLayout
	{
		anchors.fill: parent
		anchors.margins: Math.round(10 * overlay.sizeScale)
		spacing: Math.round(10 * overlay.sizeScale)
		opacity: overlay.controller.programmeOverlayTextOpacity / 100

		RowLayout
		{
			Layout.fillWidth: true
			Layout.preferredHeight: overlay.compactHeight
				- Math.round(20 * overlay.sizeScale)
			spacing: Math.round(10 * overlay.sizeScale)

			Item
			{
				Layout.preferredWidth: Math.round(92 * overlay.sizeScale)
				Layout.fillHeight: true

				Image
				{
					anchors.fill: parent
					anchors.margins: Math.round(4 * overlay.sizeScale)
					source: overlay.piconSource
					sourceSize.height: Math.max(1, Math.round(48 * overlay.sizeScale))
					fillMode: Image.PreserveAspectFit
					asynchronous: true
					cache: false
					visible: overlay.piconSource.length > 0
				}

				Label
				{
					anchors.centerIn: parent
					visible: overlay.piconSource.length === 0
					text: overlay.info.channelIdentity ? qsTr("REC") : qsTr("FILE")
					color: overlay.accentColor
					font.pixelSize: Math.round(18 * overlay.sizeScale)
					font.bold: true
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

				Label
				{
					Layout.fillWidth: true
					Layout.preferredHeight: Math.round(23 * overlay.sizeScale)
					text: overlay.info.programmeTitle || overlay.info.title || ""
					color: "white"
					font.pixelSize: Math.round(16 * overlay.sizeScale)
					font.bold: true
					elide: Text.ElideRight
				}

				Label
				{
					Layout.fillWidth: true
					Layout.preferredHeight: Math.round(20 * overlay.sizeScale)
					text: overlay.detailsLine()
					color: "#d5e0e8"
					font.pixelSize: Math.round(12 * overlay.sizeScale)
					elide: Text.ElideRight
				}

				Rectangle
				{
					Layout.fillWidth: true
					Layout.preferredHeight: Math.max(2, Math.round(3 * overlay.sizeScale))
					color: "#465562"
					radius: 1

					Rectangle
					{
						width: overlay.durationMilliseconds > 0
							? parent.width * Math.max(0, Math.min(1,
								overlay.positionMilliseconds / overlay.durationMilliseconds))
							: 0
						height: parent.height
						color: overlay.accentColor
						radius: 1
					}
				}

				Label
				{
					Layout.fillWidth: true
					Layout.preferredHeight: Math.round(20 * overlay.sizeScale)
					text: overlay.playbackModel.timeshiftAvailable
						? overlay.durationText(overlay.positionMilliseconds)
							+ " / "
							+ overlay.durationText(overlay.durationMilliseconds)
						: ""
					color: "#aebdca"
					font.pixelSize: Math.round(11 * overlay.sizeScale)
				}
			}
		}

		Label
		{
			id: descriptionLabel
			Layout.fillWidth: true
			visible: overlay.expanded && overlay.description.length > 0
			text: overlay.description
			color: "#e6edf2"
			font.pixelSize: Math.round(12 * overlay.sizeScale)
			wrapMode: Text.WordWrap
		}
	}
}
