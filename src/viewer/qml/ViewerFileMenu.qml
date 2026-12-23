import QtQuick
import QtQuick.Controls

Menu
{
	id: menu
	required property Action channelSearchAction
	required property Action channelListAction
	required property Action favouritesEditorAction
	required property Action exitAction
	property QtObject mediaActions: null
	property bool showExit: true
	signal interactionEnded()

	title: qsTr("&File")
	onClosed: interactionEnded()

	MenuItem
	{
		action: mediaActions ? mediaActions.newWindow : null
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuItem
	{
		action: mediaActions ? mediaActions.openMedia : null
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuItem
	{
		action: mediaActions ? mediaActions.returnToLive : null
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuSeparator
	{
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuItem
	{
		action: channelListAction
	}

	MenuItem
	{
		action: favouritesEditorAction
	}

	MenuItem
	{
		action: channelSearchAction
	}

	MenuSeparator
	{
		id: exitSeparator
	}

	MenuItem
	{
		id: exitMenuItem
		action: exitAction
	}

	Component.onCompleted:
	{
		if (!showExit)
		{
			menu.removeItem(exitSeparator)
			menu.removeItem(exitMenuItem)
		}
	}
}
