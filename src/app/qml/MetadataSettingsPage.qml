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
			text: qsTr("Metadata")
			font.pixelSize: 18
			font.bold: true
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Automatically update channel metadata while watching")
			checked: page.draft.automaticallyUpdateChannelMetadata
			onClicked:
			{
				page.draft.automaticallyUpdateChannelMetadata = checked
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("When enabled, complete live service information updates names, providers, stream details, and encryption metadata. Favourites and channel-specific preferences are never changed. When disabled, only explicit channel searches persist metadata.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
