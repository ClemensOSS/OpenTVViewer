import QtQuick
import QtTest
import OpenTVViewerTests as App

TestCase
{
	name: "StreamImportPage"
	when: windowShown
	width: 760
	height: 660
	visible: true

	QtObject
	{
		id: streamImport
		property bool active: false
		property int progress: 0
		property int total: 0
		property string status: ""
		property var results: []
		property var sources: [{ id: "p1", name: "List", kind: "playlist", host: "", webPort: 80, streamPort: 8001,
			bouquets: [], playlistPath: "/tmp/list.m3u8", createsBouquets: false, channelCount: 3 }]
		property var receiverBouquets: []
		property string receiverName: ""
		property bool loadingBouquets: false
		property string receiverError: ""
		property var calls: []
		function loadReceiverBouquets(host, port)
		{
			calls = calls.concat(["load " + host + ":" + port])
			receiverName = "Box"
			receiverBouquets = [
				{ reference: "tv", name: "Favourites (TV)", radio: false },
				{ reference: "radio", name: "Favourites (Radio)", radio: true }
			]
		}
		function importReceiver(sourceId, name, host, webPort, streamPort, bouquets, createBouquets)
		{
			calls = calls.concat(["receiver " + sourceId + " " + name + " " + host + " " + webPort + " "
				+ streamPort + " " + bouquets.map(bouquet => bouquet.reference).join(",") + " " + createBouquets])
			return true
		}
		function importPlaylist(sourceId, name, file, createBouquet)
		{
			calls = calls.concat(["playlist " + sourceId + " " + name + " " + file + " " + createBouquet])
			return true
		}
	}

	QtObject
	{
		id: controller
		property var streamImport: streamImport
	}

	Component
	{
		id: pageComponent
		App.StreamImportPage {}
	}

	function test_importReceiverAndPlaylist()
	{
		const page = createTemporaryObject(pageComponent, this, { controller: controller, width: 760, height: 660 })
		verify(page !== null)
		const button = findChild(page, "streamImportButton")
		const host = findChild(page, "streamHostField")
		verify(page.receiverMode)
		verify(!button.enabled)

		// Loading the bouquets names the receiver and picks its first bouquet.
		host.text = "192.168.1.102"
		streamImport.loadReceiverBouquets(host.text, 80)
		compare(findChild(page, "streamSourceNameField").text, "Box")
		compare(page.chosenBouquetCount, 1)
		verify(button.enabled)
		page.setBouquetChosen("radio", true)
		button.clicked()
		compare(streamImport.calls[streamImport.calls.length - 1],
			"receiver  Box 192.168.1.102 80 8001 tv,radio true")

		// An existing playlist source imports its file again.
		page.sourceChoice = "p1"
		page.showSource()
		verify(!page.receiverMode)
		compare(findChild(page, "streamPlaylistField").text, "/tmp/list.m3u8")
		verify(button.enabled)
		button.clicked()
		compare(streamImport.calls[streamImport.calls.length - 1],
			"playlist p1 List /tmp/list.m3u8 false")
	}
}
