import QtQuick
import QtQuick.Controls

Menu
{
	required property Action settingsAction
	signal interactionEnded()

	title: qsTr("&Settings")
	onClosed: interactionEnded()

	MenuItem
	{
		action: settingsAction
	}
}
