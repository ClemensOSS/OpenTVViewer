pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle
{
	id: diagnosticsOverlay
	required property var playbackModel
	// Diagnostics change every second; while hidden the overlay does not
	// follow them.
	readonly property var rows:
	{
		const details = visible ? playbackModel.playbackDiagnostics : ({})
		return [
			{ label: qsTr("Backend"), value: details.backend },
			{ label: qsTr("Window system"), value: details.windowSystem },
			{ label: qsTr("Requested"), value: details.requestedDecoding },
			{ label: qsTr("Hardware decode"), value: details.hardwareDecoding },
			{ label: qsTr("Decoder"), value: details.decoder },
			{ label: qsTr("Device/API"), value: details.device },
			{ label: qsTr("Codec/profile"), value: details.codec + " · " + details.profile },
			{ label: qsTr("Video"), value: details.resolution + " · " + details.frameRate + " · " + details.scanType },
			{ label: qsTr("Pixel format"), value: details.pixelFormat },
			{ label: qsTr("Colour"), value: details.colorSpace + " · " + details.colorRange },
			{ label: qsTr("Rendering"), value: details.renderingPath },
			{ label: qsTr("Frames"), value: details.frames },
			{ label: qsTr("Audio track"), value: details.audioTrack },
			{ label: qsTr("Audio decoder"), value: details.audioCodec + " · " + details.audioDecoder },
			{ label: qsTr("Audio format"), value: details.audioFormat },
			{ label: qsTr("Audio output"), value: details.audioOutput },
			{ label: qsTr("Audio sink"), value: details.audioSinkStatistics },
			{ label: qsTr("Audio frames/buffers"), value: details.audioFrames },
			{ label: qsTr("Audio timing"), value: details.audioTiming },
			{ label: qsTr("Input queue"), value: details.inputQueueStatistics },
			{ label: qsTr("Video queue"), value: details.videoQueueStatistics },
			{ label: qsTr("Audio queue"), value: details.audioQueueStatistics },
			{ label: qsTr("Timeshift"), value: details.timeshiftState },
			{ label: qsTr("Timeshift cache"), value: details.timeshiftCache },
			{ label: qsTr("Process CPU"), value: details.processCpu },
			{ label: qsTr("GPU / video decode"), value: details.gpuUsage }
		]
	}

	implicitHeight: diagnosticsColumn.implicitHeight
		+ 2 * UiMetrics.sectionSpacing
	color: "#e0141414"
	border.color: "#70ffffff"
	radius: 4

	function copyToClipboard()
	{
		const unavailable = qsTr("Unavailable")
		const lines = []
		for (const row of rows)
		{
			lines.push(row.label + ": " + (row.value || unavailable))
		}
		diagnosticsClipboard.text = lines.join("\n")
		diagnosticsClipboard.selectAll()
		diagnosticsClipboard.copy()
		diagnosticsClipboard.deselect()
	}

	TextEdit
	{
		id: diagnosticsClipboard
		visible: false
	}

	ScrollView
	{
		id: diagnosticsScroll
		anchors.fill: parent
		anchors.margins: UiMetrics.sectionSpacing
		clip: true

		ColumnLayout
		{
			id: diagnosticsColumn
			width: diagnosticsScroll.availableWidth
			spacing: 3

			RowLayout
			{
				Layout.fillWidth: true

				Label
				{
					Layout.fillWidth: true
					text: qsTr("Playback diagnostics")
					font.bold: true
					color: "white"
				}

				Button
				{
					id: copyDiagnosticsButton
					Layout.preferredWidth: 32
					Layout.preferredHeight: 26
					Accessible.name: qsTr("Copy playback diagnostics")
					ToolTip.visible: hovered
					ToolTip.text: Accessible.name
					contentItem: CopyIcon
					{
						iconColor: "white"
					}
					background: Rectangle
					{
						color: copyDiagnosticsButton.down
							? "#70606060"
							: copyDiagnosticsButton.hovered
								? "#60505050"
								: "#50404040"
						border.color: "#a0ffffff"
						radius: 3
					}
					onClicked: diagnosticsOverlay.copyToClipboard()
				}
			}

			Rectangle
			{
				Layout.fillWidth: true
				Layout.preferredHeight: UiMetrics.dividerWidth
				color: "#45ffffff"
			}

			Repeater
			{
				// A fixed count keeps the rows when only their values change.
				model: diagnosticsOverlay.rows.length

				delegate: RowLayout
				{
					required property int index
					readonly property var modelData: diagnosticsOverlay.rows[index]
					Layout.fillWidth: true
					spacing: 8

					Label
					{
						Layout.preferredWidth: 128
						Layout.alignment: Qt.AlignTop
						text: parent.modelData.label
						color: "#b8ffffff"
						font.pixelSize: 12
					}

					Label
					{
						Layout.fillWidth: true
						text: parent.modelData.value || qsTr("Unavailable")
						color: "white"
						font.pixelSize: 12
						wrapMode: Text.Wrap
					}
				}
			}
		}
	}
}
