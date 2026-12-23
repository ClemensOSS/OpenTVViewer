import QtQuick
import QtTest
import OpenTVViewerTests

// Two viewer windows share one controller but have their own channel
// session and playback; their on-screen displays must stay independent.
TestCase
{
	id: test
	name: "ViewerOverlayLayer"
	when: windowShown
	visible: true
	width: 1280
	height: 480

	QtObject
	{
		id: sharedController
		property string activeChannelIdentity: "a"
		property int programmeOverlaySize: 100
		property int programmeOverlayWidth: 80
		property bool programmeOverlayScaleWithVideo: false
		property color programmeOverlayColor: "#2ea6ff"
		property color programmeOverlayBackgroundColor: "#101820"
		property int programmeOverlayOpacity: 85
		property int programmeOverlayTextOpacity: 100
		property bool timeshiftEnabled: true
		signal activeChannelChanged()
		signal programmeGuideChanged()
		signal piconsChanged()
		function adjacentFavourite(identity, offset)
		{
			return {
				channelIdentity: identity,
				channelName: "Channel " + identity,
				channelNumber: 1,
				picon: "",
				currentProgramme: { available: false },
				nextProgramme: { available: false }
			}
		}
		function upcomingProgrammes(identity, hours) { return [] }
	}

	component Session: QtObject
	{
		property string activeChannelIdentity: "a"
		signal activeChannelChanged()
		signal activeChannelReselected()
		function selectChannel(identity)
		{
			if (identity === activeChannelIdentity)
			{
				activeChannelReselected()
				return true
			}
			activeChannelIdentity = identity
			activeChannelChanged()
			return true
		}
	}

	component Playback: QtObject
	{
		property bool active: true
		property bool videoReady: true
		property bool mediaFileMode: false
		property var mediaInfo: ({})
		property real videoAspectRatio: 16 / 9
		property bool recording: false
		property string recordingPath: ""
		property real recordingElapsedMilliseconds: 0
		property bool timeshiftAvailable: true
		property bool timeshiftPaused: false
		property bool timeshiftAtLiveEdge: true
		property real timeshiftEarliestMilliseconds: 0
		property real timeshiftLiveMilliseconds: 60000
		property real timeshiftPositionMilliseconds: 60000
		property bool timeshiftSaveActive: false
		property real timeshiftSaveProgress: 0
		property var playbackDiagnostics: ({})
		function seekTimeshift(position) {}
		function previewTimeshift(position) {}
		function jumpToLive() {}
		function toggleTimeshiftPause() {}
		function toggleRecording() {}
		function restart() {}
	}

	Session { id: firstSession }
	Session { id: secondSession }
	Playback { id: firstPlayback }
	Playback { id: secondPlayback }

	component Layer: ViewerOverlayLayer
	{
		width: 640
		height: 480
		controller: sharedController
		presentationEnabled: true
		topReservedHeight: 0
		diagnosticsVisible: false
	}

	Layer
	{
		id: firstLayer
		session: firstSession
		playbackModel: firstPlayback
	}

	Layer
	{
		id: secondLayer
		x: 640
		session: secondSession
		playbackModel: secondPlayback
	}

	function init()
	{
		firstPlayback.mediaFileMode = false
		secondPlayback.mediaFileMode = false
		firstLayer.dismissTopOverlay()
		secondLayer.dismissTopOverlay()
		firstLayer.dismissTopOverlay()
		secondLayer.dismissTopOverlay()
		verify(!firstLayer.compactProgrammeVisible)
		verify(!secondLayer.compactProgrammeVisible)
	}

	function test_channelChangeShowsOnlyItsOwnWindow()
	{
		firstSession.selectChannel("b")
		tryVerify(() => firstLayer.compactProgrammeVisible)
		verify(!secondLayer.compactProgrammeVisible)

		// The shared controller's channel signal belongs to no window.
		sharedController.activeChannelChanged()
		verify(!secondLayer.compactProgrammeVisible)
	}

	function test_detailsFollowOnlyTheirOwnWindow()
	{
		firstLayer.toggleProgrammeDetails()
		secondLayer.toggleProgrammeDetails()
		verify(firstLayer.extendedProgrammeVisible)
		verify(secondLayer.extendedProgrammeVisible)
		firstSession.selectChannel("c")
		verify(firstLayer.extendedProgrammeVisible)
		verify(secondLayer.extendedProgrammeVisible)
		secondLayer.dismissTopOverlay()
		firstLayer.dismissTopOverlay()
		firstLayer.dismissTopOverlay()
		secondLayer.dismissTopOverlay()
	}

	function test_mediaFileShowsFileInformationInsteadOfProgrammeGuide()
	{
		firstPlayback.mediaInfo = {
			title: "Channel a — Film",
			programmeTitle: "Film",
			subtitle: "Feature film",
			description: "What the film is about.",
			channelName: "Channel a",
			channelIdentity: "a",
			fileName: "film.ts"
		}
		firstPlayback.mediaFileMode = true
		verify(firstLayer.mediaInfoVisible)
		verify(!firstLayer.compactProgrammeVisible)
		verify(!secondLayer.mediaInfoVisible)

		// Neither the programme bar nor the detailed guide opens for a file.
		firstLayer.showProgrammeTemporarily()
		verify(!firstLayer.compactProgrammeVisible)
		firstLayer.toggleProgrammeDetails()
		verify(!firstLayer.extendedProgrammeVisible)
		verify(firstLayer.mediaInfoExpanded)
		firstLayer.toggleProgrammeDetails()
		verify(!firstLayer.mediaInfoExpanded)

		// Enter pins the file information and hides it again.
		firstLayer.dismissTopOverlay()
		verify(!firstLayer.mediaInfoVisible)
		firstLayer.showProgramme()
		verify(firstLayer.mediaInfoVisible)
		firstLayer.showProgramme()
		verify(!firstLayer.mediaInfoVisible)
	}

	function test_returningFromFileShowsTheChannel()
	{
		firstPlayback.mediaFileMode = true
		firstLayer.dismissTopOverlay()
		// QML hears the reselection before playback leaves file mode, as
		// in the viewer, where playback reacts in C++.
		firstSession.selectChannel(firstSession.activeChannelIdentity)
		firstPlayback.mediaFileMode = false
		verify(!firstLayer.mediaInfoVisible)
		tryVerify(() => firstLayer.compactProgrammeVisible)
		verify(!secondLayer.compactProgrammeVisible)
	}
}
