import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Storage")
			font.pixelSize: 18
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Settings")
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: page.controller.settingsDirectory
			wrapMode: Text.WrapAnywhere
			opacity: 0.75
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Data")
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: page.controller.dataDirectory
			wrapMode: Text.WrapAnywhere
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
