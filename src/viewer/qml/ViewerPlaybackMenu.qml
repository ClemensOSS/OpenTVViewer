import QtQuick
import QtQuick.Controls

Menu
{
	required property var playbackModel
	required property Action startStopPlaybackAction
	required property Action restartPlaybackAction
	required property Action videotextAction
	property QtObject mediaActions: null
	signal interactionEnded()

	title: qsTr("&Playback")
	onClosed: interactionEnded()

	AudioTrackMenu
	{
		controller: playbackModel
	}

	SubtitleTrackMenu
	{
		controller: playbackModel
	}

	MenuItem
	{
		action: videotextAction
	}

	MenuSeparator
	{
	}

	MenuItem
	{
		action: mediaActions ? mediaActions.pause : null
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuItem
	{
		action: mediaActions ? mediaActions.record : null
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuItem
	{
		action: mediaActions ? mediaActions.saveTimeshift : null
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuSeparator
	{
		visible: mediaActions !== null
		height: visible ? implicitHeight : 0
	}

	MenuItem
	{
		action: startStopPlaybackAction
	}

	MenuItem
	{
		action: restartPlaybackAction
	}
}
