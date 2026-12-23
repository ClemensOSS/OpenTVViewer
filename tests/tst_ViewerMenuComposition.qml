import QtQuick
import QtQuick.Controls
import QtTest

TestCase
{
	id: test
	name: "ViewerMenuComposition"
	when: windowShown
	width: 640
	height: 480

	Action
	{
		id: testAction
		text: "Test action"
	}

	QtObject
	{
		id: controller
		property var viewerTopMenuSections: ["file", "favourites", "view", "settings", "playback", "help"]
		property var viewerContextMenuSections: ["file", "favourites", "view", "settings", "playback", "help"]
		property var favouriteMenuEntries: []
		property bool viewerAlwaysOnTopSupported: true
		property bool viewerAlwaysOnTop: false
		signal settingsChanged()
	}

	function menuProperties()
	{
		const properties = {controller: controller, playbackModel: null}
		for (const name of [
			"channelSearchAction", "channelListAction", "favouritesEditorAction",
			"favouritesPanelAction", "settingsAction", "minimalViewAction",
			"fullScreenAction", "programmeDetailsAction", "keyboardShortcutsAction",
			"playbackDiagnosticsAction", "alwaysOnTopAction", "startStopPlaybackAction",
			"restartPlaybackAction", "videotextAction", "exitAction"])
		{
			properties[name] = testAction
		}
		return properties
	}

	function test_sharedMenuSections()
	{
		const contextComponent = Qt.createComponent("../src/viewer/qml/ViewerContextMenu.qml")
		compare(contextComponent.status, Component.Ready, contextComponent.errorString())
		const context = createTemporaryObject(contextComponent, test, menuProperties())
		verify(context !== null)
		const chromeComponent = Qt.createComponent("../src/viewer/qml/ViewerMenuChrome.qml")
		compare(chromeComponent.status, Component.Ready, chromeComponent.errorString())
		const chromeProperties = menuProperties()
		chromeProperties.fullScreen = false
		chromeProperties.minimalView = false
		chromeProperties.fullScreenMenuPinned = false
		chromeProperties.backgroundColor = "black"
		const chrome = createTemporaryObject(chromeComponent, test, chromeProperties)
		verify(chrome !== null)
		compare(context.configuredMenus.length, 6)
		compare(chrome.configuredMenus.length, 6)
		for (let index = 0; index < 6; ++index)
		{
			compare(context.configuredMenus[index].title, chrome.configuredMenus[index].title)
		}
		compare(context.configuredMenus[0].showExit, false)
		compare(chrome.configuredMenus[0].showExit, true)
		compare(context.itemAt(context.count - 1).action, testAction)
		const originalContextMenu = context.configuredMenus[1]
		const originalTopMenu = chrome.configuredMenus[1]
		controller.settingsChanged()
		compare(context.configuredMenus[1], originalContextMenu)
		compare(chrome.configuredMenus[1], originalTopMenu)
		controller.viewerContextMenuSections = ["help", "favourites"]
		controller.viewerTopMenuSections = ["favourites", "help"]
		controller.settingsChanged()
		compare(context.configuredMenus.length, 2)
		compare(chrome.configuredMenus.length, 2)
		compare(context.configuredMenus[0].title, chrome.configuredMenus[1].title)
		compare(context.configuredMenus[1].title, chrome.configuredMenus[0].title)
		compare(context.itemAt(context.count - 1).action, testAction)
	}
}
