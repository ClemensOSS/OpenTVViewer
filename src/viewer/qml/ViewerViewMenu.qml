import QtQuick
import QtQuick.Controls

Menu
{
	required property Action minimalViewAction
	required property Action fullScreenAction
	required property Action alwaysOnTopAction
	required property Action favouritesPanelAction
	required property Action programmeDetailsAction
	required property Action playbackDiagnosticsAction
	signal interactionEnded()

	title: qsTr("&View")
	onClosed: interactionEnded()

	MenuItem
	{
		action: minimalViewAction
	}

	MenuItem
	{
		action: fullScreenAction
	}

	MenuItem
	{
		action: alwaysOnTopAction
	}

	MenuSeparator
	{
	}

	MenuItem
	{
		action: favouritesPanelAction
	}

	MenuItem
	{
		action: programmeDetailsAction
	}

	MenuItem
	{
		action: playbackDiagnosticsAction
	}
}
