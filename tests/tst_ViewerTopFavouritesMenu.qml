import QtQuick
import QtQuick.Controls
import QtTest
import "../src/viewer/qml" as Viewer

TestCase
{
	id: test
	name: "ViewerTopFavouritesMenu"
	when: windowShown
	visible: true
	width: 640
	height: 480

	QtObject
	{
		id: controller
		property var favouriteMenuEntries: []
		signal programmeGuideChanged()
		function adjacentFavourite(identity, offset) { return ({}) }
		function selectChannel(identity) {}
	}

	MenuBar
	{
		id: bar
		width: parent.width
		Viewer.ViewerFavouritesMenu
		{
			id: favourites
			controller: controller
		}
	}

	function test_menuLeavesButtonVisible_data()
	{
		return [
			{tag: "short", entryCount: 4, barY: 0},
			{tag: "long", entryCount: 100, barY: 0},
			{tag: "inset", entryCount: 100, barY: 32}
		]
	}

	function test_menuLeavesButtonVisible(data)
	{
		bar.y = data.barY
		const entries = []
		for (let index = 0; index < data.entryCount; ++index)
		{
			entries.push({
				channelIdentity: "channel-" + index,
				name: "Channel " + index,
				picon: "",
				active: index === 0
			})
		}
		controller.favouriteMenuEntries = entries
		const button = bar.itemAt(0)
		mouseClick(button)
		tryCompare(favourites, "opened", true)
		const popupTop = favourites.background.mapToItem(bar, 0, 0).y
		verify(popupTop >= bar.height,
			"Popup top " + popupTop + " covers menu bar height " + bar.height)
		verify(button.visible)
		verify(favourites.background.mapToItem(test, 0, favourites.background.height).y
			<= test.height)
		const list = favourites.contentItem
		if (data.entryCount === 100)
		{
			mouseWheel(list, 80, 80, 0, -120)
			tryVerify(() => list.contentY > list.originY)
		}
		favourites.dismiss()
		tryCompare(favourites, "visible", false)
	}
}
