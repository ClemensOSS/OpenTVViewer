pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Selects a part of the timeshift cache and saves it as a recording.
Dialog
{
	id: saveDialog
	required property var controller
	// The window's channel session; the shared controller without one.
	property var session: null
	readonly property var channelSession: session ?? controller
	required property var playbackModel
	// Snapshot of the cache when the dialog opens; the live edge keeps moving.
	property real earliestMilliseconds: 0
	property real liveMilliseconds: 1
	property real openedAtMilliseconds: 0
	property var programmes: []
	property bool nameEdited: false

	title: qsTr("Save Timeshift")
	modal: true
	implicitWidth: Math.min(560, parent ? parent.width - 32 : 560)
	closePolicy: Popup.CloseOnEscape

	function wallClock(milliseconds)
	{
		return new Date(openedAtMilliseconds - (liveMilliseconds - milliseconds))
	}

	function clockText(milliseconds)
	{
		return wallClock(milliseconds).toLocaleTimeString(
			Qt.locale(), Locale.ShortFormat)
	}

	function durationText(milliseconds)
	{
		const totalSeconds = Math.max(0, Math.round(milliseconds / 1000))
		const hours = Math.floor(totalSeconds / 3600)
		const minutes = Math.floor((totalSeconds % 3600) / 60)
		const seconds = totalSeconds % 60
		return hours > 0
			? qsTr("%1 h %2 min").arg(hours).arg(minutes)
			: minutes > 0
				? qsTr("%1 min %2 s").arg(minutes).arg(seconds)
				: qsTr("%1 s").arg(seconds)
	}

	function streamTime(date)
	{
		return liveMilliseconds - (openedAtMilliseconds - date.getTime())
	}

	function selectRange(start, end)
	{
		rangeSlider.setValues(
			Math.max(earliestMilliseconds, Math.min(liveMilliseconds, start)),
			Math.max(earliestMilliseconds, Math.min(liveMilliseconds, end)))
		refreshName()
	}

	function refreshName()
	{
		if (!nameEdited)
		{
			nameField.text = playbackModel.suggestedRecordingName(
				wallClock(rangeSlider.first.value))
		}
	}

	function openForCurrentCache()
	{
		earliestMilliseconds = playbackModel.timeshiftEarliestMilliseconds
		liveMilliseconds = Math.max(
			earliestMilliseconds + 1,
			playbackModel.timeshiftLiveMilliseconds)
		openedAtMilliseconds = Date.now()
		nameEdited = false
		const cached = controller.programmesBetween(
			channelSession.activeChannelIdentity,
			wallClock(earliestMilliseconds),
			wallClock(liveMilliseconds))
		programmes = cached
		// Default to the programme being watched, or the whole cache.
		const position = playbackModel.timeshiftPositionMilliseconds
		let start = earliestMilliseconds
		let end = liveMilliseconds
		for (const programme of cached)
		{
			const programmeStart = streamTime(programme.startTime)
			const programmeEnd = streamTime(programme.endTime)
			if (programmeStart <= position && programmeEnd > position)
			{
				start = programmeStart
				end = programmeEnd
			}
		}
		programmeBox.currentIndex = -1
		open()
		selectRange(start, end)
		nameField.forceActiveFocus()
		nameField.selectAll()
	}

	contentItem: ColumnLayout
	{
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			text: qsTr("Choose the part of the timeshift buffer to save.")
			wrapMode: Text.WordWrap
		}

		RowLayout
		{
			Layout.fillWidth: true
			visible: saveDialog.programmes.length > 0

			Label
			{
				text: qsTr("Programme")
			}

			ComboBox
			{
				id: programmeBox
				Layout.fillWidth: true
				model: saveDialog.programmes
				displayText: currentIndex < 0
					? qsTr("Select a programme…")
					: saveDialog.programmes[currentIndex].title
				delegate: ItemDelegate
				{
					required property var modelData
					required property int index
					width: ListView.view ? ListView.view.width : implicitWidth
					text: modelData.startTime.toLocaleTimeString(
						Qt.locale(), Locale.ShortFormat)
						+ "  " + modelData.title
					highlighted: programmeBox.highlightedIndex === index
				}
				onActivated: index =>
				{
					const programme = saveDialog.programmes[index]
					saveDialog.selectRange(
						saveDialog.streamTime(programme.startTime),
						saveDialog.streamTime(programme.endTime))
				}
			}
		}

		RangeSlider
		{
			id: rangeSlider
			objectName: "timeshiftSaveRange"
			Layout.fillWidth: true
			from: saveDialog.earliestMilliseconds
			to: saveDialog.liveMilliseconds
			snapMode: RangeSlider.NoSnap
			first.onMoved: saveDialog.refreshName()
		}

		RowLayout
		{
			Layout.fillWidth: true

			Label
			{
				text: saveDialog.clockText(rangeSlider.first.value)
				font.bold: true
			}

			Item
			{
				Layout.fillWidth: true
			}

			Label
			{
				text: qsTr("Duration: %1").arg(saveDialog.durationText(
					rangeSlider.second.value - rangeSlider.first.value))
				opacity: 0.8
			}

			Item
			{
				Layout.fillWidth: true
			}

			Label
			{
				text: rangeSlider.second.value >= saveDialog.liveMilliseconds
					? qsTr("Live")
					: saveDialog.clockText(rangeSlider.second.value)
				font.bold: true
			}
		}

		RowLayout
		{
			Layout.fillWidth: true

			Button
			{
				text: qsTr("Whole Buffer")
				onClicked: saveDialog.selectRange(
					saveDialog.earliestMilliseconds,
					saveDialog.liveMilliseconds)
			}

			Button
			{
				text: qsTr("Up to Current Position")
				onClicked: saveDialog.selectRange(
					rangeSlider.first.value,
					saveDialog.playbackModel.timeshiftPositionMilliseconds)
			}
		}

		Label
		{
			text: qsTr("File name")
		}

		TextField
		{
			id: nameField
			Layout.fillWidth: true
			selectByMouse: true
			onTextEdited: saveDialog.nameEdited = true
			onAccepted: saveButton.clicked()
		}

		Label
		{
			Layout.fillWidth: true
			text: (saveDialog.controller.recordingFormat === "mkv"
				? qsTr("Saved as Matroska in %1") : qsTr("Saved as MPEG-TS in %1")).arg(
				saveDialog.controller.recordingDirectory)
			elide: Text.ElideMiddle
			opacity: 0.7
		}
	}

	footer: DialogButtonBox
	{
		Button
		{
			id: saveButton
			text: qsTr("Save")
			enabled: rangeSlider.second.value - rangeSlider.first.value >= 1000
				&& !saveDialog.playbackModel.timeshiftSaveActive
			DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
			onClicked:
			{
				if (saveDialog.playbackModel.saveTimeshiftRange(
					Math.round(rangeSlider.first.value),
					Math.round(rangeSlider.second.value),
					nameField.text))
				{
					saveDialog.close()
				}
			}
		}

		Button
		{
			text: qsTr("Cancel")
			DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
			onClicked: saveDialog.close()
		}
	}
}
