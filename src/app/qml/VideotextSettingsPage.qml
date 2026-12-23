import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var draft

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Videotext")
			font.pixelSize: 18
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Display mode")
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
				{ label: qsTr("In-player OSD"), value: "osd" },
				{ label: qsTr("Separate window"), value: "window" }
			]
			currentIndex: page.draft.videotextDisplayMode === "window" ? 1 : 0
			onActivated: page.draft.videotextDisplayMode = currentValue
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("All broadcast pages are cached continuously while a channel is tuned. In OSD mode, press V repeatedly to cycle transparency.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
