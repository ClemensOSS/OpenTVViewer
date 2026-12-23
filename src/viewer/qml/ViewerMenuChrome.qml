import QtQuick
import QtQuick.Controls

Item
{
	id: chrome
	required property var controller
	required property var playbackModel
	required property bool fullScreen
	required property bool minimalView
	required property bool fullScreenMenuPinned
	required property color backgroundColor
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
	readonly property bool interactionActive:
		menuHoverHandler.hovered
		|| configuredMenus.some(menu => menu.visible)
	signal interactionEnded()
	signal modeButtonClicked()
	signal aboutRequested()

	implicitHeight: Math.max(
		mainMenuBar.implicitHeight,
		menuModeButton.implicitHeight)

	function notifyInteractionEnded()
	{
		interactionEnded()
	}

	function rebuildMenus()
	{
		const sectionsKey = controller.viewerTopMenuSections.join("\u001f")
		if (sectionsKey === configuredSectionsKey)
		{
			return
		}
		for (const menu of configuredMenus)
		{
			mainMenuBar.removeMenu(menu)
			menu.destroy()
		}
		const menus = []
		for (const section of controller.viewerTopMenuSections)
		{
			const component = menuFactory.menuComponent(section)
			if (component === null)
			{
				continue
			}
			const menu = component.createObject(mainMenuBar)
			mainMenuBar.addMenu(menu)
			menus.push(menu)
		}
		configuredMenus = menus
		configuredSectionsKey = sectionsKey
	}

	ViewerMenuFactory
	{
		id: menuFactory
		actions: chrome
		onInteractionEnded: Qt.callLater(chrome.notifyInteractionEnded)
		onAboutRequested: chrome.aboutRequested()
	}

	Connections
	{
		target: chrome.controller
		function onSettingsChanged()
		{
			chrome.rebuildMenus()
		}
	}

	Component.onCompleted: rebuildMenus()

	component PlayerChromeIcon: Item
	{
		id: playerChromeIcon
		property color iconColor: "white"
		property bool restore: false
		implicitWidth: 18
		implicitHeight: 18

		Rectangle
		{
			anchors.centerIn: parent
			width: 16
			height: 13
			color: "transparent"
			border.width: 1
			border.color: playerChromeIcon.iconColor

			Rectangle
			{
				x: 2
				y: 2
				width: parent.width - 4
				height: 2
				color: playerChromeIcon.iconColor
				opacity: playerChromeIcon.restore ? 1.0 : 0.45
			}
		}

		Rectangle
		{
			visible: !playerChromeIcon.restore
			anchors.centerIn: parent
			width: 20
			height: 2
			rotation: -45
			color: playerChromeIcon.iconColor
		}
	}

	Rectangle
	{
		anchors.fill: parent
		color: chrome.backgroundColor
	}

	HoverHandler
	{
		id: menuHoverHandler
		onHoveredChanged:
		{
			if (!hovered)
			{
				Qt.callLater(chrome.notifyInteractionEnded)
			}
		}
	}

	MenuBar
	{
		id: mainMenuBar
		anchors.top: parent.top
		anchors.bottom: parent.bottom
		anchors.left: parent.left
		anchors.right: alwaysOnTopButton.left
	}

	ToolButton
	{
		id: alwaysOnTopButton
		anchors.top: parent.top
		anchors.bottom: parent.bottom
		anchors.right: menuModeButton.left
		width: visible ? 42 : 0
		visible: chrome.controller.viewerAlwaysOnTopSupported
		checkable: chrome.controller.viewerAlwaysOnTopSupported
		checked: chrome.controller.viewerAlwaysOnTopSupported
			&& chrome.controller.viewerAlwaysOnTop
		Accessible.name: chrome.controller.viewerAlwaysOnTopSupported
			? qsTr("Keep viewer always on top")
			: qsTr("Always on top is unavailable on native Wayland; start OpenTVViewer through XWayland to use it")
		onClicked:
		{
			if (chrome.controller.viewerAlwaysOnTopSupported)
			{
				chrome.controller.viewerAlwaysOnTop = checked
			}
		}
		ToolTip.visible: hovered
		ToolTip.text: Accessible.name

		contentItem: PinIcon
		{
			iconColor: alwaysOnTopButton.palette.buttonText
		}
	}

	ToolButton
	{
		id: menuModeButton
		anchors.top: parent.top
		anchors.bottom: parent.bottom
		anchors.right: parent.right
		width: 42
		checkable: chrome.fullScreen
		checked: chrome.fullScreen && chrome.fullScreenMenuPinned
		Accessible.name: chrome.fullScreen
			? checked
				? qsTr("Unpin menu")
				: qsTr("Pin menu")
			: chrome.minimalView
				? qsTr("Restore application controls")
				: qsTr("Show only the player")
		onClicked: chrome.modeButtonClicked()
		ToolTip.visible: hovered
		ToolTip.text: Accessible.name

		contentItem: Item
		{
			implicitWidth: 20
			implicitHeight: 20

			PinIcon
			{
				anchors.centerIn: parent
				visible: chrome.fullScreen
				iconColor: menuModeButton.palette.buttonText
			}

			PlayerChromeIcon
			{
				anchors.centerIn: parent
				visible: !chrome.fullScreen
				restore: chrome.minimalView
				iconColor: menuModeButton.palette.buttonText
			}
		}
	}
}
