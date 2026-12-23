import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft
	signal importRequested()

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Satellite database")
			font.pixelSize: 18
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: page.controller.satelliteDatabasePath
			wrapMode: Text.WrapAnywhere
			opacity: 0.75
		}

		Button
		{
			Layout.leftMargin: 16
			text: qsTr("Choose satellites.xml…")
			onClicked: page.importRequested()
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.draft.satelliteImportPath.length > 0
			text: qsTr("Pending import: %1").arg(
				page.draft.satelliteImportPath)
			wrapMode: Text.WrapAnywhere
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Choosing a file loads its satellite list into this settings window immediately. Apply copies it to the fixed database path and activates it; Restore discards the pending import.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
