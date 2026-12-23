pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ToolTip
{
	id: programmeTip
	required property var controller
	required property string channelIdentity
	property bool hovered: false
	property var channelInfo: ({})
	readonly property var currentProgramme: channelInfo.currentProgramme || ({})
	readonly property var nextProgramme: channelInfo.nextProgramme || ({})
	readonly property string currentLine:
		qsTr("Now: %1").arg(programmeSummary(currentProgramme))
	readonly property string nextLine:
		qsTr("Next: %1").arg(programmeSummary(nextProgramme))

	visible: hovered
		&& (currentProgramme.available === true || nextProgramme.available === true)
	delay: 400
	text: currentLine + "\n" + nextLine
	implicitWidth: Math.min(420,
		Math.max(currentLabel.implicitWidth, nextLabel.implicitWidth)
			+ leftPadding + rightPadding)

	function programmeSummary(programme)
	{
		if (programme.available !== true)
		{
			return qsTr("Unavailable")
		}
		return Qt.formatTime(new Date(programme.startTime), "hh:mm")
			+ "  " + String(programme.title || "").replace(/\s+/g, " ").trim()
	}

	function refreshProgramme()
	{
		channelInfo = hovered
			? controller.adjacentFavourite(channelIdentity, 0) : ({})
	}

	onHoveredChanged: refreshProgramme()
	onChannelIdentityChanged: refreshProgramme()

	Connections
	{
		target: programmeTip.controller
		enabled: programmeTip.hovered
		function onProgrammeGuideChanged()
		{
			programmeTip.refreshProgramme()
		}
	}

	contentItem: ColumnLayout
	{
		spacing: 2

		Label
		{
			id: currentLabel
			Layout.fillWidth: true
			text: programmeTip.currentLine
			textFormat: Text.PlainText
			elide: Text.ElideRight
			font: programmeTip.font
		}

		Label
		{
			id: nextLabel
			Layout.fillWidth: true
			text: programmeTip.nextLine
			textFormat: Text.PlainText
			elide: Text.ElideRight
			font: programmeTip.font
		}
	}
}
