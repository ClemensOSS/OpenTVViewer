import QtQuick
import QtQuick.Controls
import QtTest
import "../src/viewer/qml" as Viewer

TestCase
{
	id: testCase
	name: "SaveTimeshiftDialog"
	width: 800
	height: 600
	visible: true
	when: windowShown

	QtObject
	{
		id: controller
		property string activeChannelIdentity: "channel"
		property string recordingDirectory: "/tmp/recordings"
		property var requested: []
		function programmesBetween(identity, from, until)
		{
			requested = [identity, from, until]
			// The programme runs from 40 to 100 seconds of stream time.
			const live = new Date(dialog.openedAtMilliseconds)
			return [{
				title: "News",
				startTime: new Date(live.getTime() - 80000),
				endTime: new Date(live.getTime() - 20000)
			}]
		}
	}

	QtObject
	{
		id: model
		property real timeshiftEarliestMilliseconds: 10000
		property real timeshiftLiveMilliseconds: 120000
		property real timeshiftPositionMilliseconds: 60000
		property bool timeshiftSaveActive: false
		property var saved: []
		function suggestedRecordingName(start) { return "Channel - News" }
		function saveTimeshiftRange(start, end, name)
		{
			saved = [start, end, name]
			return true
		}
	}

	Item
	{
		id: host
		anchors.fill: parent

		Viewer.SaveTimeshiftDialog
		{
			id: dialog
			anchors.centerIn: parent
			controller: controller
			playbackModel: model
		}
	}

	function test_selectsWatchedProgrammeAndSaves()
	{
		dialog.openForCurrentCache()
		tryCompare(dialog, "opened", true)
		compare(controller.requested[0], "channel")
		const range = findChild(dialog.contentItem, "timeshiftSaveRange")
		verify(range)
		compare(range.from, 10000)
		compare(range.to, 120000)
		compare(Math.round(range.first.value), 40000)
		compare(Math.round(range.second.value), 100000)
		dialog.selectRange(0, 200000)
		compare(range.first.value, 10000)
		compare(range.second.value, 120000)
		dialog.selectRange(50000, 70000)
		const buttons = dialog.footer.contentChildren
		let saveButton = null
		for (const button of buttons)
		{
			if (button.text === "Save")
			{
				saveButton = button
			}
		}
		verify(saveButton)
		saveButton.clicked()
		compare(model.saved[0], 50000)
		compare(model.saved[1], 70000)
		compare(model.saved[2], "Channel - News")
		tryCompare(dialog, "visible", false)
	}
}
