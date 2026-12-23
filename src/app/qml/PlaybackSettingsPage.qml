import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var draft
	readonly property var recommendedDecoder: page.draft.controller.hardwareDecoderDevices
		.find(device => device.recommended) || null

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Playback")
			font.pixelSize: 18
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Multimedia backend")
			font.bold: true
		}

		SettingsComboBox
		{
			Layout.preferredWidth: 360
			Layout.minimumWidth: 300
			Layout.leftMargin: 16
			textRole: "label"
			valueRole: "value"
			model:
			[
				{ label: qsTr("GStreamer"), value: "gstreamer" },
				{ label: qsTr("FFmpeg"), value: "ffmpeg" }
			]
			currentIndex: page.draft.playbackBackend === "gstreamer" ? 0 : 1
			onActivated:
			{
				page.draft.playbackBackend = currentValue
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Applying a different backend restarts the active channel. GStreamer provides the preferred hardware-decoding path; FFmpeg remains the stable comparison and fallback backend.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Video decoding")
			font.bold: true
		}

		SettingsComboBox
		{
			Layout.preferredWidth: 360
			Layout.minimumWidth: 300
			Layout.leftMargin: 16
			textRole: "label"
			valueRole: "value"
			model:
			[
				{
					label: qsTr("Automatic (hardware preferred)"),
					value: "automatic"
				},
				{ label: qsTr("Software only"), value: "software" }
			]
			currentIndex: page.draft.hardwareDecodingMode === "software"
				? 1
				: 0
			onActivated:
			{
				page.draft.hardwareDecodingMode = currentValue
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Hardware decoder")
			font.bold: true
		}

		SettingsComboBox
		{
			Layout.preferredWidth: 520
			objectName: "hardwareDecoderSelector"
			Layout.minimumWidth: 300
			Layout.leftMargin: 16
			enabled: page.draft.hardwareDecodingMode !== "software"
			textRole: "label"
			valueRole: "value"
			model: [{
				label: qsTr("Automatic (prefer rendering GPU)"),
				value: "automatic",
				available: true,
				api: ""
			}].concat(page.draft.controller.hardwareDecoderDevices.map(device => ({
				label: device.recommended ? qsTr("%1 — recommended").arg(device.label) : device.label,
				value: device.value,
				available: device.available,
				api: device.api
			})))
			currentIndex:
			{
				for (let index = 0; index < model.length; ++index)
				{
					if (model[index].value
						=== page.draft.hardwareDecoderDevice)
					{
						return index
					}
				}
				return 0
			}
			onActivated:
			{
				page.draft.hardwareDecoderDevice = currentValue
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: page.recommendedDecoder
				? qsTr("Recommended: %1. This is the GPU currently rendering the application.").arg(page.recommendedDecoder.label)
				: qsTr("The rendering GPU could not be matched to a hardware decoder. Automatic selection will use the backend's default.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Automatic selection uses the rendering GPU when identified, avoiding transfers between GPUs. Manual selections are preserved. If the selected GPU cannot decode a stream, playback falls back to software. These settings apply to both backends.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Remember the last selected channel")
			checked: page.draft.rememberLastChannel
			onClicked: page.draft.rememberLastChannel = checked
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
