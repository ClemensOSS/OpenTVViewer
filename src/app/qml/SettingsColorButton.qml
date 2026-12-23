import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Button
{
	id: colorButton
	required property color selectedColor

	implicitWidth: 220
	text: selectedColor.toString().toUpperCase()
	contentItem: RowLayout
	{
		spacing: 8

		Rectangle
		{
			Layout.preferredWidth: 24
			Layout.preferredHeight: 18
			color: colorButton.selectedColor
			border.color: colorButton.palette.mid
			radius: 3
		}

		Label
		{
			Layout.fillWidth: true
			text: colorButton.text
			color: colorButton.palette.buttonText
			verticalAlignment: Text.AlignVCenter
		}
	}
}
