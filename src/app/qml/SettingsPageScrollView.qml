import QtQuick
import QtQuick.Controls

ScrollView
{
	id: settingsPageScrollView
	clip: true
	contentWidth: availableWidth

	ScrollBar.vertical: DesktopScrollBar
	{
		parent: settingsPageScrollView
		implicitWidth: 12
		padding: 3
		handleThickness: 6
		handleRadius: 2
		idleHandleColor: Qt.alpha(palette.highlight, 0.72)
		anchors.top: parent.top
		anchors.right: parent.right
		anchors.bottom: parent.bottom
		policy: ScrollBar.AsNeeded
	}

	ScrollBar.horizontal: DesktopScrollBar
	{
		policy: ScrollBar.AlwaysOff
	}
}
