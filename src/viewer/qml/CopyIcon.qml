import QtQuick

Item
{
	id: copyIcon
	property color iconColor: "white"
	implicitWidth: 18
	implicitHeight: 18

	Rectangle
	{
		x: 3
		y: 2
		width: 10
		height: 12
		color: "transparent"
		border.width: 1
		border.color: copyIcon.iconColor
		radius: 1
	}

	Rectangle
	{
		x: 6
		y: 5
		width: 10
		height: 12
		color: "#e0141414"
		border.width: 1
		border.color: copyIcon.iconColor
		radius: 1
	}
}
