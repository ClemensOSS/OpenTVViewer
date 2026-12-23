import QtQuick
import QtQuick.Controls

Menu
{
	id: contextMenu
	required property var controller
	required property var playbackModel
	required property Action channelSearchAction
	required property Action channelListAction
	required property Action favouritesEditorAction
	required property Action favouritesPanelAction
	required property Action settingsAction
	required property Action minimalViewAction
	required property Action fullScreenAction
	required property Action programmeDetailsAction
	required property Action keyboardShortcutsAction
	required property Action playbackDiagnosticsAction
	required property Action alwaysOnTopAction
	required property Action startStopPlaybackAction
	required property Action restartPlaybackAction
	required property Action videotextAction
	required property Action exitAction
	property QtObject mediaActions: null
	property var session: null
	property var configuredMenus: []
	property string configuredSectionsKey: ""
	signal aboutRequested()

	function rebuildMenus()
	{
		const sectionsKey =
			controller.viewerContextMenuSections.join("\u001f")
		if (sectionsKey === configuredSectionsKey)
		{
			return
		}
		for (const menu of configuredMenus)
		{
			contextMenu.removeMenu(menu)
			menu.destroy()
		}
		const menus = []
		for (const section of controller.viewerContextMenuSections)
		{
			const component = menuFactory.menuComponent(section)
			if (component === null)
			{
				continue
			}
			const menu = component.createObject(contextMenu)
			contextMenu.insertMenu(menus.length, menu)
			menus.push(menu)
		}
		configuredMenus = menus
		configuredSectionsKey = sectionsKey
	}

	ViewerMenuFactory
	{
		id: menuFactory
		actions: contextMenu
		showFileExit: false
		onAboutRequested: contextMenu.aboutRequested()
	}

	Connections
	{
		target: contextMenu.controller
		function onSettingsChanged()
		{
			contextMenu.rebuildMenus()
		}
	}

	Component.onCompleted: rebuildMenus()

	MenuSeparator
	{
		visible: contextMenu.controller.viewerContextMenuSections.length > 0
	}

	MenuItem
	{
		action: contextMenu.exitAction
	}

}
