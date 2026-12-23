import QtQuick
import QtQuick.Controls
import QtTest
import "../src/viewer/qml" as Viewer

TestCase
{
	id: test
	name: "ViewerFavouritesMenu"
	when: windowShown
	visible: true
	width: 640
	height: 480
	property string selectedIdentity: ""

	QtObject
	{
		id: controller
		property var favouriteMenuEntries: []
		property var bouquetMenuEntries: []
		property bool channelPaneFavouritesTab: true
		property var programmes: ({})
		signal programmeGuideChanged()
		function adjacentFavourite(identity, offset)
		{
			return programmes[identity] || ({})
		}
		function selectChannel(identity)
		{
			test.selectedIdentity = identity
		}
	}

	Menu
	{
		id: rootMenu
		Viewer.ViewerFavouritesMenu
		{
			id: favourites
			controller: controller
		}
	}

	function cleanup()
	{
		controller.bouquetMenuEntries = []
		favourites.bouquetMenu.close()
		favourites.close()
		rootMenu.close()
		mouseMove(test, 1, 1)
		wait(100)
	}

	function test_programmeTooltip()
	{
		controller.favouriteMenuEntries = [{
			channelIdentity: "channel", name: "Channel", picon: "", active: false
		}]
		controller.programmes = {
			channel: {
				currentProgramme: { available: true,
					startTime: new Date(2026, 9, 4, 18, 30), title: "News" },
				nextProgramme: { available: true,
					startTime: new Date(2026, 9, 4, 19, 0), title: "Film" }
			}
		}
		rootMenu.popup(20, 20)
		favourites.open()
		tryCompare(favourites, "opened", true)
		const list = favourites.contentItem
		tryVerify(() => list.itemAtIndex(0) !== null)
		const row = list.itemAtIndex(0)
		const tip = findChild(row, "channelProgrammeToolTip")
		verify(tip !== null)
		mouseMove(row, row.width - 20, row.height / 2)
		tryCompare(row, "hovered", true)
		compare(tip.hovered, true)
		verify(tip.currentProgramme.available === true)
		tryCompare(tip, "opened", true)
		compare(tip.text, "Now: 18:30  News\nNext: 19:00  Film")
		compare(favourites.opened, true)
		mouseClick(row, row.width - 20, row.height / 2)
		compare(selectedIdentity, "channel")
		tryCompare(favourites, "opened", false)
		tryCompare(tip, "opened", false)
		controller.programmes = ({})
	}

	function test_scrollSurvivesUpdates()
	{
		const entries = []
		for (let index = 0; index < 100; ++index)
		{
			entries.push({
				channelIdentity: "channel-" + index,
				name: "Channel " + index,
				picon: "",
				active: index === 0
			})
		}
		controller.favouriteMenuEntries = entries
		rootMenu.popup(20, 20)
		favourites.open()
		tryCompare(favourites, "opened", true)
		const list = favourites.contentItem
		tryVerify(() => list.count >= 100)
		wait(100)
		mouseMove(list, 100, 100)
		for (let step = 0; step < 16; ++step)
		{
			const before = list.contentY
			mouseWheel(list, 100, 100, 0, -120)
			wait(100)
			mouseMove(list, 100 + step, 100)
			controller.favouriteMenuEntries = entries.map(entry => ({
				channelIdentity: entry.channelIdentity,
				name: entry.name + " updated",
				picon: entry.picon,
				active: entry.active
			}))
			wait(100)
			verify(list.contentY >= before,
				"Scroll reset from " + before + " to " + list.contentY)
		}
		verify(list.contentY > list.height)
		list.forceActiveFocus()
		keyClick(Qt.Key_Down)
		compare(list.currentIndex, 0)
		keyClick(Qt.Key_Return)
		compare(selectedIdentity, "channel-0")
		tryCompare(favourites, "visible", false)
		tryCompare(rootMenu, "visible", false)
	}

	function test_bouquetSubmenus()
	{
		const news = { channelIdentity: "news", name: "News", picon: "", active: false }
		const sport = { channelIdentity: "sport", name: "Sport", picon: "", active: false }
		controller.favouriteMenuEntries = [news, sport]
		controller.bouquetMenuEntries = [
			{ id: "b1", displayName: "German", icon: "", entries: [news] },
			{ id: "b2", displayName: "Sports", icon: "", symbol: "⚑", entries: [sport] }
		]
		rootMenu.popup(20, 20)
		favourites.open()
		tryCompare(favourites, "opened", true)
		const list = favourites.contentItem
		tryCompare(list, "count", 3)
		// The star stands in the icon slot, not in the name.
		compare(favourites.displayedEntries[0].name, "Favourites")
		compare(favourites.displayedEntries[0].label, "★")
		compare(favourites.displayedEntries[1].symbol, "")
		compare(favourites.displayedEntries[1].label, "1")
		compare(favourites.displayedEntries[2].name, "Sports")
		compare(favourites.displayedEntries[2].symbol, "⚑")
		compare(favourites.displayedEntries[2].label, "2")

		tryVerify(() => list.itemAtIndex(2) !== null)
		favourites.activate(2)
		const submenu = favourites.bouquetMenu
		tryCompare(submenu, "opened", true)
		compare(favourites.opened, true)
		compare(submenu.title, "Sports")
		const row = list.itemAtIndex(2)
		verify(row !== null)
		const rowY = row.mapToItem(null, 0, 0).y
		const menuY = submenu.contentItem.mapToItem(null, 0, 0).y
		verify(Math.abs(menuY - rowY) < 5, "Submenu y " + menuY + ", row y " + rowY)
		compare(submenu.displayedEntries.length, 1)
		submenu.activate(0)
		compare(selectedIdentity, "sport")
		tryCompare(submenu, "opened", false)
		tryCompare(favourites, "opened", false)

		// Without the Favourites tab, only the bouquets are listed; one
		// bouquet is enough for the bouquet list.
		controller.channelPaneFavouritesTab = false
		rootMenu.popup(20, 20)
		favourites.open()
		tryCompare(list, "count", 2)
		favourites.close()
		rootMenu.close()
		controller.channelPaneFavouritesTab = true
		controller.bouquetMenuEntries = [controller.bouquetMenuEntries[0]]
		rootMenu.popup(20, 20)
		favourites.open()
		tryCompare(list, "count", 2)
		compare(favourites.displayedEntries[1].label, "1")
		controller.channelPaneFavouritesTab = true
	}
}
