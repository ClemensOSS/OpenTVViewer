pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Menu
{
	id: subtitleMenu
	required property var controller
	title: qsTr("&Subtitles")
	width: 320
	enabled: controller !== null

	MenuItem
	{
		text: qsTr("Use default")
		font.pixelSize: 12
		checkable: true
		checked: subtitleMenu.controller !== null
			&& subtitleMenu.controller.automaticSubtitleSelection
		font.bold: checked
		onTriggered:
		{
			if (subtitleMenu.controller !== null)
			{
				subtitleMenu.controller.selectAutomaticSubtitles()
			}
		}
	}

	MenuItem
	{
		text: qsTr("Off")
		font.pixelSize: 12
		checkable: true
		checked: subtitleMenu.controller !== null
			&& !subtitleMenu.controller.automaticSubtitleSelection
			&& subtitleMenu.controller.selectedSubtitleTrack < 0
		font.bold: subtitleMenu.controller !== null
			&& subtitleMenu.controller.selectedSubtitleTrack < 0
		onTriggered:
		{
			if (subtitleMenu.controller !== null)
			{
				subtitleMenu.controller.selectSubtitleTrack(-1)
			}
		}
	}

	MenuSeparator
	{
	}

	Repeater
	{
		model: subtitleMenu.controller !== null
			? subtitleMenu.controller.subtitleTracks
			: []

		delegate: MenuItem
		{
			required property var modelData

			text: modelData.label
			font.pixelSize: 12
			checkable: true
			checked: subtitleMenu.controller !== null
				&& !subtitleMenu.controller.automaticSubtitleSelection
				&& subtitleMenu.controller.selectedSubtitleTrack === modelData.index
			font.bold: subtitleMenu.controller !== null
				&& subtitleMenu.controller.selectedSubtitleTrack === modelData.index
			onTriggered:
			{
				if (subtitleMenu.controller !== null)
				{
					subtitleMenu.controller.selectSubtitleTrack(modelData.index)
				}
			}
		}
	}
}
