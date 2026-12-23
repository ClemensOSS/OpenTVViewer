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

		RowLayout
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0

			Label
			{
				Layout.fillWidth: true
				text: qsTr("DVB subtitles")
				font.pixelSize: 18
				font.bold: true
			}

			Button
			{
				text: qsTr("Reset to defaults")
				onClicked: page.draft.resetDvbSubtitleDefaults()
				ToolTip.delay: 450
				ToolTip.visible: hovered
				ToolTip.text: qsTr("Stage the default DVB subtitle settings; use Apply to save them")
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("DVB subtitles are bitmap graphics supplied by the broadcaster. Their original position and colors are preserved unless an override is enabled.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Bitmap size")
			}

			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: 50
				to: 400
				stepSize: 5
				value: page.draft.subtitleDvbSize
				onMoved: page.draft.subtitleDvbSize = Math.round(value)
			}

			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(page.draft.subtitleDvbSize)
				horizontalAlignment: Text.AlignRight
			}
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Override broadcaster position with the selected height")
			checked: page.draft.subtitleOverrideDvbPosition
			onClicked: page.draft.subtitleOverrideDvbPosition = checked
			ToolTip.delay: 450
			ToolTip.visible: hovered
			ToolTip.text: qsTr("Uses the height selected on the main Subtitles page")
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Replace broadcaster colors with the selected subtitle colors")
			checked: page.draft.subtitleOverrideDvbColors
			onClicked: page.draft.subtitleOverrideDvbColors = checked
			ToolTip.delay: 450
			ToolTip.visible: hovered
			ToolTip.text: qsTr("Uses the colors and background selected on the main Subtitles page")
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
