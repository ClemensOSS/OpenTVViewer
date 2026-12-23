import QtQuick
import QtQuick.Controls

Menu
{
	required property Action keyboardShortcutsAction
	signal interactionEnded()
	signal aboutRequested()

	title: qsTr("&Help")
	onClosed: interactionEnded()

	MenuItem
	{
		action: keyboardShortcutsAction
	}

	MenuSeparator
	{
	}

	MenuItem
	{
		text: qsTr("&About OpenTVViewer")
		onTriggered: aboutRequested()
	}
}
