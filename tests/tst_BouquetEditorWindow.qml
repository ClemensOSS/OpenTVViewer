import QtQuick
import QtTest
import OpenTVViewerTests as App

TestCase
{
	name: "BouquetEditorWindow"
	when: windowShown

	ListModel
	{
		id: channels
	}

	QtObject
	{
		id: editor
		property var model: channels
		property var channelPickerModel: ListModel
		{
			property string filterText: ""
		}
		property bool pickerShowsAllChannels: false
		property int favouriteCount: 0
		property int revision: 0
		property bool hasPendingChanges: false
		property int currentBouquet: 1
		property var bouquets: [
			{ id: "favourites", favourites: true, name: "", displayName: "Favourites", icon: "", count: 0 },
			{ id: "b1", name: "News", displayName: "News", icon: "", count: 0 },
			{ id: "b2", name: "Sport", displayName: "Sport", icon: "", count: 0 }
		]
		property var renames: []
		property var symbols: []
		property int resetIndex: -1
		function clearBouquetIcon(index)
		{
			resetIndex = index
		}
		function setBouquetSymbol(index, symbol)
		{
			symbols = symbols.concat([index + ":" + symbol])
			const updated = bouquets.slice()
			updated[index] = Object.assign({}, updated[index], { symbol: symbol })
			bouquets = updated
			return true
		}
		function move(source, target)
		{
			channels.move(source, target, 1)
			return true
		}
		function begin() {}
		function discard() {}
		function renameBouquet(index, name)
		{
			renames = renames.concat([index + ":" + name])
			const updated = bouquets.slice()
			updated[index] = Object.assign({}, updated[index], { displayName: name })
			bouquets = updated
			return true
		}
		function bouquetContains(index, identity) { return false }
	}

	QtObject
	{
		id: controller
		property var bouquetEditor: editor
		property bool viewerAlwaysOnTop: false
		property bool viewerAlwaysOnTopSupported: false
		property bool uiAlternatingRows: false
		property int programmeOverlayNumberBase: 1
	}

	Component
	{
		id: windowComponent
		App.BouquetEditorWindow {}
	}

	function cleanup()
	{
		channels.clear()
	}

	function test_channelSelectionAndDragAfterScrolling()
	{
		for (let index = 0; index < 80; ++index)
		{
			channels.append({
				name: "Channel " + index,
				provider: "",
				channelType: "TV",
				channelIdentity: String(index),
				satelliteName: "",
				picon: "",
				favouriteNumber: index
			})
		}
		const window = createTemporaryObject(windowComponent, this,
			{ controller: controller, visible: true })
		verify(window !== null)
		const list = findChild(window.contentItem, "bouquetChannelList")
		verify(list !== null)
		tryVerify(() => list.itemAtIndex(2) !== null)
		mouseClick(list.itemAtIndex(2))
		compare(list.currentIndex, 2)

		list.positionViewAtIndex(20, ListView.Beginning)
		tryVerify(() => list.itemAtIndex(22) !== null)
		mouseClick(list.itemAtIndex(22))
		compare(list.currentIndex, 22)

		// The pointer crosses into the next row before the drag starts.
		const row = list.itemAtIndex(22)
		const start = row.mapToItem(list, 15, row.height - 3)
		mouseDrag(list, start.x, start.y, 0, 3 * row.height)
		compare(list.currentIndex, 25)
		compare(channels.get(25).name, "Channel 22")

		const dragRow = list.itemAtIndex(25)
		const y = dragRow.mapToItem(list, 15, dragRow.height / 2).y
		const initialOffset = list.contentY
		mousePress(list, 15, y)
		mouseMove(list, 15, y + 20)
		mouseMove(list, 15, list.height - 1)
		tryVerify(() => list.contentY > initialOffset + 100)
		const lowerTarget = list.dragInsertionIndex
		mouseMove(list, 15, 1)
		tryVerify(() => list.contentY < initialOffset - 100)
		verify(list.dragInsertionIndex < lowerTarget)
		mouseRelease(list, 15, 1)
		verify(list.currentIndex < 20)
		compare(channels.get(list.currentIndex).name, "Channel 22")
		compare(list.dragSourceIndex, -1)

		list.positionViewAtEnd()
		tryVerify(() => list.itemAtIndex(79) !== null)
		mouseClick(list.itemAtIndex(79))
		compare(list.currentIndex, 79)
		mouseClick(list.itemAtIndex(77))
		compare(list.currentIndex, 77)
	}

	function test_nameFollowsTheSelectedBouquet()
	{
		const window = createTemporaryObject(windowComponent, this, { controller: controller })
		verify(window !== null)
		const field = findChild(window.contentItem, "bouquetNameField")
		verify(field !== null)
		compare(field.text, "News")

		// Selecting another bouquet shows its name.
		editor.currentBouquet = 2
		compare(field.text, "Sport")
		editor.currentBouquet = 1
		compare(field.text, "News")
		compare(editor.renames.length, 0)

		// Favourites keeps its name.
		editor.currentBouquet = 0
		compare(field.text, "Favourites")
		verify(!field.enabled)
		editor.currentBouquet = 1
		verify(field.enabled)

		// An edit belongs to the bouquet it was made on, even when the
		// selection changes before the field loses focus.
		field.text = "World News"
		field.textEdited()
		editor.currentBouquet = 2
		compare(editor.renames, ["1:World News"])
		compare(field.text, "Sport")
		field.editingFinished()
		compare(editor.renames, ["1:World News"])
		editor.currentBouquet = 1
		compare(field.text, "World News")
	}

	function test_symbolPickerSetsTheBouquetSymbol()
	{
		const window = createTemporaryObject(windowComponent, this, { controller: controller })
		verify(window !== null)
		editor.currentBouquet = 1
		editor.symbols = []
		const picker = findChild(window, "bouquetSymbolPicker")
		verify(picker !== null)

		const button = findChild(window.contentItem, "bouquetIconButton")
		button.clicked()
		tryCompare(picker, "opened", true)
		verify(!findChild(picker.contentItem, "bouquetUseNumber").enabled)
		const star = findChild(picker.contentItem, "bouquetSymbol_★")
		verify(star !== null)
		star.clicked()
		compare(editor.symbols, ["1:★"])
		tryCompare(picker, "opened", false)

		// An own text longer than the limit is not used.
		picker.open()
		tryCompare(picker, "opened", true)
		const field = findChild(picker.contentItem, "bouquetSymbolText")
		field.text = "ABCD"
		field.accepted()
		compare(editor.symbols, ["1:★"])
		field.text = " HD "
		field.accepted()
		compare(editor.symbols, ["1:★", "1:HD"])
		tryCompare(picker, "opened", false)
		button.clicked()
		tryCompare(picker, "opened", true)
		const reset = findChild(picker.contentItem, "bouquetUseNumber")
		verify(reset.enabled)
		reset.clicked()
		compare(editor.resetIndex, 1)
		tryCompare(picker, "opened", false)
	}
}
