import QtQuick
import QtQuick.Controls

ComboBox
{
	id: settingsComboBox
	topPadding: 7
	bottomPadding: 7
	implicitHeight: Math.max(
		38,
		implicitContentHeight + topPadding + bottomPadding,
		implicitBackgroundHeight + topInset + bottomInset)

	contentItem: Label
	{
		text: settingsComboBox.displayText
		font: settingsComboBox.font
		color: settingsComboBox.palette.buttonText
		leftPadding: 8
		verticalAlignment: Text.AlignVCenter
		elide: Text.ElideRight
		clip: false
	}

	delegate: ItemDelegate
	{
		id: settingsComboBoxDelegate
		required property int index

		width: settingsComboBox.width
		topPadding: 7
		bottomPadding: 7
		implicitHeight: Math.max(
			38,
			implicitContentHeight + topPadding + bottomPadding)
		highlighted: settingsComboBox.highlightedIndex === index

		contentItem: Label
		{
			text: settingsComboBox.textAt(settingsComboBoxDelegate.index)
			font: settingsComboBox.font
			color: settingsComboBoxDelegate.highlighted
				? settingsComboBox.palette.highlightedText
				: settingsComboBox.palette.text
			leftPadding: 8
			verticalAlignment: Text.AlignVCenter
			elide: Text.ElideRight
			clip: false
		}
	}
}
