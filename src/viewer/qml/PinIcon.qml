import QtQuick

Item
{
	id: pinIcon
	property color iconColor: "white"
	implicitWidth: 18
	implicitHeight: 18

	Item
	{
		anchors.centerIn: parent
		width: 15
		height: 15
		rotation: -45

		Rectangle
		{
			anchors.horizontalCenter: parent.horizontalCenter
			y: 2
			width: 11
			height: 4
			radius: 1
			color: pinIcon.iconColor
		}

		Rectangle
		{
			anchors.horizontalCenter: parent.horizontalCenter
			y: 5
			width: 3
			height: 7
			color: pinIcon.iconColor
		}

		Rectangle
		{
			anchors.horizontalCenter: parent.horizontalCenter
			y: 11
			width: 1
			height: 4
			color: pinIcon.iconColor
		}
	}
}
