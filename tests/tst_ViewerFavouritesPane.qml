import QtQuick
import QtTest
import OpenTVViewerTests

TestCase
{
	id: test
	name: "ViewerFavouritesPane"
	when: windowShown
	visible: true
	width: 640
	height: 480
	property int volumeWheelEvents: 0

	ListModel
	{
		id: channels
	}

	ListModel
	{
		id: newsChannels
	}

	ListModel
	{
		id: sportChannels
	}

	QtObject
	{
		id: controller
		property bool favouritesPanePinned: true
		property string favouritesSearchMode: "hidden"
		property string activeChannelIdentity: ""
		property bool uiAlternatingRows: false
		property int programmeOverlayNumberBase: 1
		property var favouritesListModel: channels
		property var viewerChannelListModel: channels
		property var bouquets: []
		property bool channelPaneFavouritesTab: true
		property bool channelPaneAllChannelsTab: true
		property string channelPaneStartTab: "favourites"
		property string channelPaneLastTab: "favourites"
		property var bouquetFilters: ({})
		property var bouquetEditor: QtObject
		{
			property int revision: 0
			function bouquetContains(index, identity) { return false }
			function setChannelInBouquet(index, identity, member) { return false }
		}
		property var programmes: ({})
		property string selectedIdentity: ""
		signal programmeGuideChanged()
		function setFavouritesFilter(text) {}
		function setViewerChannelFilter(text) {}
		function setBouquetFilter(index, text)
		{
			const filters = Object.assign({}, bouquetFilters)
			filters[index] = text
			bouquetFilters = filters
		}
		function selectChannel(identity) { selectedIdentity = identity }
		function adjacentFavourite(identity, offset)
		{
			return programmes[identity] || ({})
		}
	}

	QtObject
	{
		id: session
		property string activeChannelIdentity: "a"
		property int availabilityRevision: 0
		property var unavailable: ["b"]
		property string selectedIdentity: ""
		property string stepBouquetId: ""
		function channelAvailable(identity)
		{
			return unavailable.indexOf(identity) < 0
		}
		function selectChannel(identity) { selectedIdentity = identity }
	}

	MouseArea
	{
		anchors.fill: parent
		onWheel: wheel =>
		{
			++test.volumeWheelEvents
			wheel.accepted = true
		}
	}

	ViewerFavouritesPane
	{
		id: pane
		anchors.fill: parent
		controller: controller
		paneEnabled: true
		panelTopInset: 0
		edgeTopInset: 0
		bottomRevealInset: 0
		transientRevealBlocked: false
	}

	function init()
	{
		mouseMove(test, 1, 1)
		channels.clear()
		wait(100)
		controller.programmes = ({})
		controller.selectedIdentity = ""
		controller.favouritesPanePinned = true
		volumeWheelEvents = 0
		pane.session = null
		controller.bouquets = []
		controller.channelPaneFavouritesTab = true
		controller.channelPaneAllChannelsTab = true
		pane.selectTab("favourites")
	}

	function test_programmeTooltip_data()
	{
		return [
			{ tag: "favourites", allChannels: false, pinned: true },
			{ tag: "all channels", allChannels: true, pinned: true },
			{ tag: "transient favourites", allChannels: false, pinned: false },
			{ tag: "transient all channels", allChannels: true, pinned: false }
		]
	}

	function test_programmeTooltip(data)
	{
		pane.selectTab(data.allChannels ? "channels" : "favourites")
		controller.favouritesPanePinned = data.pinned
		if (!data.pinned)
		{
			mouseMove(test, test.width - 1, 100)
			tryCompare(pane, "shown", true)
		}
		channels.append({
			name: "Channel", channelType: "TV", channelIdentity: "channel",
			nameDetail: "", picon: "", favouriteNumber: 0
		})
		const list = findChild(pane, "favouritesChannelList")
		tryVerify(() => list.itemAtIndex(0) !== null)
		const icon = findChild(list.itemAtIndex(0), "channelIcon")
		const tip = findChild(list.itemAtIndex(0), "channelProgrammeToolTip")
		verify(tip !== null)
		mouseMove(icon, icon.width / 2, icon.height / 2)
		tryCompare(tip, "hovered", true)
		wait(tip.delay + 50)
		compare(tip.opened, false)
		compare(controller.selectedIdentity, "")

		const startTime = new Date(2026, 9, 4, 18, 30)
		controller.programmes = {
			channel: {
				currentProgramme: { available: true, startTime: startTime,
					title: "News <live>\n" + "long title ".repeat(60) },
				nextProgramme: { available: true,
					startTime: new Date(2026, 9, 4, 19, 0), title: "Film" }
			}
		}
		controller.programmeGuideChanged()
		compare(tip.channelIdentity, "channel")
		verify(tip.currentProgramme.available === true)
		compare(tip.hovered, true)
		tryCompare(tip, "opened", true)
		verify(tip.text.startsWith("Now: 18:30  News <live> long title"))
		verify(tip.text.endsWith("\nNext: 19:00  Film"))
		compare(tip.text.split("\n").length, 2)
		verify(tip.width <= 420)
		compare(tip.contentItem.children[0].lineCount, 1)
		compare(tip.contentItem.children[1].lineCount, 1)
		compare(controller.selectedIdentity, "")

		controller.programmes = {
			channel: { currentProgramme: { available: true,
				startTime: startTime, title: "Current only" } }
		}
		controller.programmeGuideChanged()
		compare(tip.currentLine, "Now: 18:30  Current only")
		compare(tip.nextLine, "Next: Unavailable")

		controller.programmes = {
			channel: { nextProgramme: { available: true,
				startTime: startTime, title: "Next only" } }
		}
		controller.programmeGuideChanged()
		compare(tip.currentLine, "Now: Unavailable")
		compare(tip.nextLine, "Next: 18:30  Next only")

		channels.setProperty(0, "channelIdentity", "unknown")
		tryCompare(tip, "opened", false)
		channels.setProperty(0, "channelIdentity", "channel")
		tryCompare(tip, "opened", true)
		mouseMove(list, list.width - 30, icon.height / 2)
		compare(tip.opened, true)
		mouseMove(test, 1, 1)
		tryCompare(tip, "opened", false)
		if (!data.pinned)
		{
			mouseMove(test, test.width - 1, 100)
			tryCompare(pane, "shown", true)
		}
		mouseClick(icon, icon.width / 2, icon.height / 2)
		compare(controller.selectedIdentity, "channel")
	}

	function test_wheelStaysInsidePane()
	{
		for (let index = 0; index < 100; ++index)
		{
			channels.append({
				name: "Channel " + index,
				channelType: "TV",
				channelIdentity: "channel-" + index,
				nameDetail: "", picon: "",
				favouriteNumber: index
			})
		}
		const list = findChild(pane, "favouritesChannelList")
		verify(list !== null)
		tryCompare(list, "count", 100)
		list.positionViewAtBeginning()
		wait(100)
		mouseWheel(list, 80, 80, 0, 120)
		compare(volumeWheelEvents, 0)
		mouseWheel(list, 80, 80, 0, -120)
		tryVerify(() => list.contentY > list.originY)
		compare(volumeWheelEvents, 0)
		list.cancelFlick()
		list.positionViewAtEnd()
		wait(100)
		mouseWheel(list, 80, 80, 0, -120)
		compare(volumeWheelEvents, 0)
		const bottom = list.contentY
		mouseWheel(list, 80, 80, 0, 120)
		tryVerify(() => list.contentY < bottom)
		compare(volumeWheelEvents, 0)
		channels.clear()
		wait(100)
		mouseWheel(list, 80, 80, 0, -120)
		mouseWheel(list, 80, 80, 0, 120)
		compare(volumeWheelEvents, 0)
		mouseWheel(test, 50, 200, 0, 120)
		compare(volumeWheelEvents, 1)
	}

	function test_sessionMarksUnavailableChannels()
	{
		pane.session = session
		for (const identity of ["a", "b"])
		{
			channels.append({
				name: identity, channelType: "TV", channelIdentity: identity,
				nameDetail: "", picon: "", favouriteNumber: channels.count
			})
		}
		const list = findChild(pane, "favouritesChannelList")
		tryVerify(() => list.itemAtIndex(1) !== null)
		const first = list.itemAtIndex(0)
		const second = list.itemAtIndex(1)
		verify(first.active)
		verify(!second.active)
		compare(findChild(first, "channelRowContent").opacity, 1)
		verify(findChild(second, "channelRowContent").opacity < 1)
		// A tuner becoming free makes the channel available again.
		session.unavailable = []
		session.availabilityRevision += 1
		tryCompare(findChild(second, "channelRowContent"), "opacity", 1)
		const icon = findChild(second, "channelIcon")
		mouseClick(icon, icon.width / 2, icon.height / 2)
		compare(session.selectedIdentity, "b")
		compare(controller.selectedIdentity, "")
		pane.session = null
	}

	function test_bouquetTabs()
	{
		pane.session = session
		const tabBar = findChild(pane, "channelPaneTabs")
		verify(tabBar !== null)
		compare(tabBar.count, 2)
		compare(pane.currentTab.key, "favourites")

		newsChannels.append({
			name: "News", channelType: "TV", channelIdentity: "news",
			nameDetail: "", picon: "", favouriteNumber: 4
		})
		controller.bouquets = [
			{ id: "b1", displayName: "News", icon: "", count: 1, model: newsChannels },
			{ id: "b2", displayName: "Sport", icon: "", symbol: "⚑", count: 0, model: sportChannels }
		]
		compare(tabBar.count, 4)
		compare(pane.tabs.map(tab => tab.key), ["favourites", "b1", "b2", "channels"])
		compare(pane.tabs[1].label, "1")
		// A bouquet's symbol stands in for its number.
		compare(pane.tabs[2].symbol, "⚑")
		tryVerify(() => tabBar.itemAtIndex(2) !== null)
		compare(tabBar.itemAtIndex(2).text, "")
		compare(tabBar.itemAtIndex(1).text, "1")

		pane.selectTab("b1")
		compare(pane.currentTab.title, "News")
		compare(controller.channelPaneLastTab, "b1")
		compare(session.stepBouquetId, "b1")
		const list = findChild(pane, "favouritesChannelList")
		compare(list.model, newsChannels)
		tryVerify(() => list.itemAtIndex(0) !== null)
		// Channels keep their Favourites number in every bouquet.
		compare(list.itemAtIndex(0).channelNumber, 5)

		// Hidden tabs fall back to the first tab shown.
		controller.channelPaneFavouritesTab = false
		controller.channelPaneAllChannelsTab = false
		compare(pane.tabs.map(tab => tab.key), ["b1", "b2"])
		compare(pane.currentTab.key, "b1")
		pane.selectTab("channels")
		compare(pane.currentTab.key, "b1")

		// One bouquet is a tab of its own, numbered 1.
		controller.bouquets = [controller.bouquets[0]]
		compare(pane.tabs.map(tab => tab.key), ["b1"])
		compare(pane.tabs[0].label, "1")
		compare(session.stepBouquetId, "b1")

		// Without bouquets, Favourites is always shown.
		controller.bouquets = []
		compare(pane.tabs.map(tab => tab.key), ["favourites"])
		compare(session.stepBouquetId, "")
		pane.session = null
		newsChannels.clear()
	}
}
