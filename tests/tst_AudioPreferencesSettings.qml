import QtQuick
import QtTest
import OpenTVViewerTests as App

TestCase
{
	id: test
	name: "AudioPreferencesSettings"
	when: windowShown
	visible: true
	width: 800
	height: 480

	QtObject
	{
		id: settings
		property var audioPreferenceEntries: []
		property var audioPreferenceOrder: []
	}

	Component
	{
		id: pageComponent
		App.AudioPreferencesSettingsPage
		{
			anchors.fill: parent
			controller: settings
			draft: settings
		}
	}

	function test_dragThroughFilteredPreferences()
	{
		const entries = []
		for (let index = 0; index < 60; ++index)
		{
			entries.push({
				key: index === 0 ? "fallback:any" : "track-" + index,
				label: "Track " + index,
				category: "Language",
				channelCount: 2,
				favouriteChannelCount: index % 2 === 0 ? 1 : 0,
				catalogueChannelCount: 2,
				catalogueFavouriteChannelCount: 1
			})
		}
		settings.audioPreferenceEntries = entries
		settings.audioPreferenceOrder = entries.map(entry => entry.key)
		const page = createTemporaryObject(pageComponent, test)
		verify(page !== null)
		const list = findChild(page, "audioPreferenceList")
		findChild(page, "audioPreferenceScope").currentIndex = 1
		tryCompare(list, "count", 30)
		tryVerify(() => list.itemAtIndex(1) !== null)
		verify(waitForRendering(list))
		const wasInteractive = page.contentItem.interactive
		const initialOrder = settings.audioPreferenceOrder.slice()
		const y = list.rowHeight * 1.5
		mousePress(list, 15, y)
		mouseMove(list, 15, y + 20)
		mouseMove(list, 15, list.height - 1)
		tryCompare(list, "atYEnd", true)
		compare(list.dragSourceIndex, 1)
		compare(page.contentItem.interactive, false)
		compare(list.previewData.label, "Track 2")
		compare(settings.audioPreferenceOrder, initialOrder)
		mouseRelease(list, 15, list.height - 1)
		compare(list.dragging, false)
		compare(list.interactive, true)
		compare(page.contentItem.interactive, wasInteractive)
		compare(list.currentIndex, 29)
		const expected = initialOrder.slice()
		expected.splice(2, 1)
		expected.splice(58, 0, "track-2")
		compare(settings.audioPreferenceOrder, expected)
	}
}
