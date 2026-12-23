pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Menu
{
	id: audioMenu
	required property var controller
	title: qsTr("&Audio Track")
	enabled: controller !== null && controller.audioTracks.length > 0

	MenuItem
	{
		text: qsTr("Auto (%1)").arg(audioMenu.controller !== null
			? audioMenu.controller.automaticAudioLabel
			: qsTr("Unknown"))
		checkable: true
		checked: audioMenu.controller !== null
			&& audioMenu.controller.automaticAudioSelection
		onTriggered:
		{
			if (audioMenu.controller !== null)
			{
				audioMenu.controller.selectAudioTrack(-1)
			}
		}
	}

	MenuSeparator
	{
	}

	Repeater
	{
		model: audioMenu.controller !== null
			? audioMenu.controller.audioTracks
			: []

		delegate: MenuItem
		{
			id: audioTrackItem
			required property var modelData

			text: modelData.label
			checkable: true
			checked: audioMenu.controller !== null
				&& !audioMenu.controller.automaticAudioSelection
				&& audioMenu.controller.selectedAudioPid === modelData.pid
			onTriggered:
			{
				if (audioMenu.controller !== null)
				{
					audioMenu.controller.selectAudioTrack(modelData.pid)
				}
			}
		}
	}

	MenuSeparator
	{
	}

	MenuItem
	{
		text: qsTr("Remember Current Track for This Channel")
		enabled: audioMenu.controller !== null
			&& !audioMenu.controller.automaticAudioSelection
		onTriggered:
		{
			if (audioMenu.controller !== null)
			{
				audioMenu.controller.rememberAudioTrackForChannel()
			}
		}
	}
}
