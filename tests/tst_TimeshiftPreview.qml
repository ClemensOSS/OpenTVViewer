import QtQuick
import QtTest
import "../src/viewer/qml" as Viewer

TestCase
{
	id: testCase
	name: "TimeshiftPreview"
	width: 1280
	height: 80
	visible: true
	when: windowShown

	QtObject
	{
		id: model
		property bool active: true
		property bool videoReady: true
		property bool timeshiftAvailable: true
		property bool timeshiftAtLiveEdge: false
		property real timeshiftEarliestMilliseconds: 0
		property real timeshiftLiveMilliseconds: 100000
		property real timeshiftPositionMilliseconds: 50000
		property bool timeshiftPaused: false
		property bool timeshiftSaveActive: false
		property real timeshiftSaveProgress: 0
		property bool recording: false
		property real recordingElapsedMilliseconds: 0
		property var previews: []
		property real committed: -1
		function previewTimeshift(position)
		{
			previews.push(position)
			videoReady = false
		}
		property bool mediaFileMode: false
		property int liveJumps: 0
		function seekTimeshift(position) { committed = position }
		function jumpToLive() { ++liveJumps }
	}

	Viewer.TimeshiftOverlay
	{
		id: overlay
		width: testCase.width
		playbackModel: model
		timeshiftEnabled: true
		revealed: true
	}

	function init()
	{
		model.mediaFileMode = false
		model.timeshiftEarliestMilliseconds = 0
		model.timeshiftLiveMilliseconds = 100000
		model.timeshiftPositionMilliseconds = 50000
		model.timeshiftAtLiveEdge = false
		model.videoReady = true
		model.previews = []
		model.committed = -1
		model.liveJumps = 0
	}

	function test_linearRangeExcludesLiveSnap()
	{
		const slider = findChild(overlay, "timeshiftSeekSlider")
		const left = slider.leftPadding + slider.handle.width / 2
		const right = slider.width - left
		const boundary = right - 10
		const y = slider.height / 2
		// Choose a multi-hour buffer spanning exactly ten seconds per pixel.
		const span = boundary - left
		verify(span >= 720)
		model.timeshiftEarliestMilliseconds = 3600000
		model.timeshiftLiveMilliseconds = model.timeshiftEarliestMilliseconds + span * 10000
		model.timeshiftPositionMilliseconds = model.timeshiftLiveMilliseconds
		model.timeshiftAtLiveEdge = true
		mousePress(slider, right, y)
		mouseMove(slider, left + 50, y)
		compare(Math.round(overlay.displayedPosition), model.timeshiftEarliestMilliseconds + 500000)
		mouseMove(slider, boundary - 1, y)
		verify(!overlay.liveSnapped)
		const target = model.timeshiftLiveMilliseconds - 10000
		compare(Math.round(overlay.displayedPosition), target)
		tryCompare(overlay, "previewInFlight", true)
		compare(model.previews[0], target)
		mouseRelease(slider, boundary - 1, y)
		compare(model.committed, target)
		compare(model.liveJumps, 0)

		model.timeshiftAtLiveEdge = false
		model.timeshiftPositionMilliseconds = target
		tryCompare(slider.handle, "x", boundary - 1 - slider.handle.width / 2)
	}

	function test_dragPreviewAndStablePosition()
	{
		const slider = findChild(overlay, "timeshiftSeekSlider")
		verify(slider)
		mousePress(slider, slider.width * 0.5, slider.height / 2)
		verify(slider.pressed)
		mouseMove(slider, slider.width * 0.3, slider.height / 2)
		tryCompare(overlay, "previewInFlight", true)
		compare(model.previews.length, 1)
		const position = slider.value
		model.timeshiftLiveMilliseconds = 120000
		model.timeshiftEarliestMilliseconds = 10000
		wait(250)
		compare(slider.value, position)
		compare(slider.from, 0)
		compare(slider.to, 100000)
		compare(model.previews.length, 1)
		mouseMove(slider, slider.width * 0.4, slider.height / 2)
		wait(250)
		compare(model.previews.length, 1)
		model.videoReady = true
		tryVerify(() => model.previews.length === 2)
		const finalPosition = Math.round(slider.value)
		mouseRelease(slider, slider.width * 0.4, slider.height / 2)
		compare(model.committed, finalPosition)
		wait(250)
		compare(model.previews.length, 2)
	}

	function test_dragToTheRightEndReturnsToLive()
	{
		const slider = findChild(overlay, "timeshiftSeekSlider")
		const right = slider.width - slider.leftPadding - slider.handle.width / 2
		mousePress(slider, slider.width * 0.5, slider.height / 2)
		mouseMove(slider, right - 10, slider.height / 2)
		verify(overlay.liveSnapped)
		compare(slider.handle.x + slider.handle.width / 2, right)
		wait(250)
		compare(model.previews.length, 0)
		mouseRelease(slider, right - 10, slider.height / 2)
		compare(model.liveJumps, 1)
		compare(model.committed, -1)

		// Just outside the zone a drag seeks as usual.
		mousePress(slider, slider.width * 0.5, slider.height / 2)
		mouseMove(slider, slider.width - 60, slider.height / 2)
		verify(!overlay.liveSnapped)
		mouseRelease(slider, slider.width - 60, slider.height / 2)
		compare(model.liveJumps, 1)
		verify(model.committed > 0)
	}

	function test_fileHasNoLiveSnap()
	{
		const slider = findChild(overlay, "timeshiftSeekSlider")
		model.mediaFileMode = true
		compare(slider.rightPadding, slider.leftPadding)
		mousePress(slider, slider.width * 0.5, slider.height / 2)
		mouseMove(slider, slider.width - 4, slider.height / 2)
		verify(!overlay.liveSnapped)
		mouseRelease(slider, slider.width - 4, slider.height / 2)
		compare(model.liveJumps, 0)
		verify(model.committed > 0)
	}
}
