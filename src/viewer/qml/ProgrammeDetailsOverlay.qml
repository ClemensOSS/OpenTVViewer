pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

Item
{
	id: detailsOverlay
	required property var controller
	// The window's channel session; the shared controller without one.
	property var session: null
	readonly property var channelSession: session ?? controller
	required property real sizeScale
	signal volumeAdjustmentRequested(int steps)
	signal channelSelectionChanged(string channelIdentity)
	property bool focusAllowed: true
	property bool shown: false
	property double nowMilliseconds: Date.now()
	property var selectedChannel: ({})
	property var upcomingProgrammes: []
	readonly property int scheduleHours: 24
	readonly property var currentProgramme:
		selectedChannel.currentProgramme || ({})
	property var displayedProgramme: ({})
	readonly property bool displayingCurrentProgramme:
		displayedProgramme.available === true
			&& currentProgramme.available === true
			&& new Date(displayedProgramme.startTime).getTime()
				=== new Date(currentProgramme.startTime).getTime()
	readonly property color accentColor: controller.programmeOverlayColor
	readonly property color backgroundColor:
		controller.programmeOverlayBackgroundColor

	implicitHeight: Math.round(300 * sizeScale)
	visible: shown && selectedChannel.channelIdentity
	focus: visible && focusAllowed
	onVisibleChanged:
	{
		if (visible && focusAllowed)
		{
			forceActiveFocus()
		}
	}
	onFocusAllowedChanged:
	{
		if (visible && focusAllowed)
		{
			forceActiveFocus()
		}
	}
	Keys.priority: Keys.BeforeItem
	Keys.onPressed: event =>
	{
		if (event.key === Qt.Key_Escape)
		{
			dismiss()
			event.accepted = true
		}
		else if (event.key === Qt.Key_Up || event.key === Qt.Key_K)
		{
			navigate(1)
			event.accepted = true
		}
		else if (event.key === Qt.Key_Down || event.key === Qt.Key_J)
		{
			navigate(-1)
			event.accepted = true
		}
		else if (event.key === Qt.Key_Left || event.key === Qt.Key_H)
		{
			volumeAdjustmentRequested(-1)
			event.accepted = true
		}
		else if (event.key === Qt.Key_Right || event.key === Qt.Key_L)
		{
			volumeAdjustmentRequested(1)
			event.accepted = true
		}
		else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
			&& !(event.modifiers & Qt.ShiftModifier))
		{
			selectChannel()
			event.accepted = true
		}
	}

	function programmeKey(programme)
	{
		return programme.available
			? programme.eventId + ":"
				+ new Date(programme.startTime).getTime()
			: ""
	}

	function setSelectedChannel(channel, preserveDisplayedProgramme)
	{
		const displayedKey = preserveDisplayedProgramme
			? programmeKey(displayedProgramme)
			: ""
		selectedChannel = channel
		const channelIdentity = channel.channelIdentity || ""
		upcomingProgrammes = channelIdentity
			? controller.upcomingProgrammes(channelIdentity, scheduleHours)
			: []
		displayedProgramme = channel.currentProgramme || ({})
		if (displayedKey && programmeKey(displayedProgramme) !== displayedKey)
		{
			for (const programme of upcomingProgrammes)
			{
				if (programmeKey(programme) === displayedKey)
				{
					displayedProgramme = programme
					break
				}
			}
		}
		nowMilliseconds = Date.now()
	}

	function show(channelIdentity)
	{
		if (!channelIdentity)
		{
			return
		}
		const channel = controller.adjacentFavourite(channelIdentity, 0)
		if (channel.channelIdentity)
		{
			setSelectedChannel(channel, false)
			shown = true
		}
	}

	function refresh()
	{
		const channelIdentity = selectedChannel.channelIdentity || ""
		const channel = controller.adjacentFavourite(channelIdentity, 0)
		if (channel.channelIdentity)
		{
			setSelectedChannel(channel, true)
		}
	}

	function toggle(channelIdentity)
	{
		if (visible)
		{
			dismiss()
		}
		else
		{
			show(channelIdentity)
		}
	}

	function dismiss()
	{
		shown = false
	}

	function navigate(offset)
	{
		const candidate = controller.adjacentFavourite(
			selectedChannel.channelIdentity || channelSession.activeChannelIdentity,
			offset)
		if (candidate.channelIdentity)
		{
			const previousIdentity = selectedChannel.channelIdentity || ""
			setSelectedChannel(candidate, false)
			if (candidate.channelIdentity !== previousIdentity)
			{
				channelSelectionChanged(candidate.channelIdentity)
			}
		}
	}

	function selectChannel()
	{
		const channelIdentity = selectedChannel.channelIdentity || ""
		if (channelIdentity
			&& channelIdentity !== channelSession.activeChannelIdentity)
		{
			channelSession.selectChannel(channelIdentity)
		}
	}

	Timer
	{
		interval: 1000
		running: detailsOverlay.visible
		repeat: true
		onTriggered: detailsOverlay.nowMilliseconds = Date.now()
	}

	Connections
	{
		target: detailsOverlay.channelSession

		function onActiveChannelChanged()
		{
			if (detailsOverlay.visible)
			{
				detailsOverlay.show(
					detailsOverlay.channelSession.activeChannelIdentity)
			}
		}
	}

	Connections
	{
		target: detailsOverlay.controller

		function onProgrammeGuideChanged()
		{
			if (detailsOverlay.visible
				&& detailsOverlay.selectedChannel.channelIdentity)
			{
				detailsOverlay.refresh()
			}
		}
	}

	Rectangle
	{
		anchors.fill: parent
		color: Qt.rgba(
			detailsOverlay.backgroundColor.r,
			detailsOverlay.backgroundColor.g,
			detailsOverlay.backgroundColor.b,
			detailsOverlay.controller.programmeOverlayOpacity / 100)
		border.color: "#65ffffff"
		border.width: 1
		radius: Math.round(7 * detailsOverlay.sizeScale)
	}

	ColumnLayout
	{
		anchors.fill: parent
		anchors.margins: Math.round(12 * detailsOverlay.sizeScale)
		opacity: detailsOverlay.controller.programmeOverlayTextOpacity / 100

		RowLayout
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			spacing: Math.round(12 * detailsOverlay.sizeScale)

			ProgrammeCurrentCard
			{
				Layout.fillWidth: true
				Layout.fillHeight: true
				Layout.preferredWidth: 3
				programme: detailsOverlay.displayedProgramme
				isCurrent: detailsOverlay.displayingCurrentProgramme
				nowMilliseconds: detailsOverlay.nowMilliseconds
				sizeScale: detailsOverlay.sizeScale
				accentColor: detailsOverlay.accentColor
			}

			ProgrammeSchedule
			{
				Layout.fillWidth: true
				Layout.fillHeight: true
				Layout.preferredWidth: 2
				programmes: detailsOverlay.upcomingProgrammes
				horizonHours: detailsOverlay.scheduleHours
				selectedStartTime:
					detailsOverlay.displayingCurrentProgramme
						? 0
						: new Date(
							detailsOverlay.displayedProgramme.startTime).getTime()
				sizeScale: detailsOverlay.sizeScale
				accentColor: detailsOverlay.accentColor
				onProgrammeSelected: programme =>
				{
					detailsOverlay.displayedProgramme = programme
				}
			}
		}
	}
}
