import QtQuick
import QtQuick.Controls

QtObject
{
	id: factory
	required property var actions
	property bool showFileExit: true
	signal interactionEnded()
	signal aboutRequested()

	function menuComponent(section)
	{
		switch (section)
		{
			case "file": return fileMenuComponent
			case "favourites": return favouritesMenuComponent
			case "view": return viewMenuComponent
			case "settings": return settingsMenuComponent
			case "playback": return playbackMenuComponent
			case "help": return helpMenuComponent
		}
		return null
	}

	property Component fileMenuComponent: Component
	{

		ViewerFileMenu
		{
			channelSearchAction: factory.actions.channelSearchAction
			channelListAction: factory.actions.channelListAction
			favouritesEditorAction: factory.actions.favouritesEditorAction
			exitAction: factory.actions.exitAction
			mediaActions: factory.actions.mediaActions ?? null
			showExit: factory.showFileExit
			onInteractionEnded:
				factory.interactionEnded()
		}
	}

	property Component favouritesMenuComponent: Component
	{

		ViewerFavouritesMenu
		{
			controller: factory.actions.controller
			session: factory.actions.session ?? null
			onInteractionEnded:
				factory.interactionEnded()
		}
	}

	property Component viewMenuComponent: Component
	{

		ViewerViewMenu
		{
			minimalViewAction: factory.actions.minimalViewAction
			fullScreenAction: factory.actions.fullScreenAction
			alwaysOnTopAction: factory.actions.alwaysOnTopAction
			favouritesPanelAction: factory.actions.favouritesPanelAction
			programmeDetailsAction: factory.actions.programmeDetailsAction
			playbackDiagnosticsAction: factory.actions.playbackDiagnosticsAction
			onInteractionEnded:
				factory.interactionEnded()
		}
	}

	property Component settingsMenuComponent: Component
	{

		ViewerSettingsMenu
		{
			settingsAction: factory.actions.settingsAction
			onInteractionEnded:
				factory.interactionEnded()
		}
	}

	property Component playbackMenuComponent: Component
	{

		ViewerPlaybackMenu
		{
			playbackModel: factory.actions.playbackModel
			startStopPlaybackAction: factory.actions.startStopPlaybackAction
			restartPlaybackAction: factory.actions.restartPlaybackAction
			videotextAction: factory.actions.videotextAction
			mediaActions: factory.actions.mediaActions ?? null
			onInteractionEnded:
				factory.interactionEnded()
		}
	}

	property Component helpMenuComponent: Component
	{

		ViewerHelpMenu
		{
			keyboardShortcutsAction: factory.actions.keyboardShortcutsAction
			onInteractionEnded:
				factory.interactionEnded()
			onAboutRequested: factory.aboutRequested()
		}
	}

}
