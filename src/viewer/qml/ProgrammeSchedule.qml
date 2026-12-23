pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle
{
	id: schedule
	required property var programmes
	required property double selectedStartTime
	required property int horizonHours
	required property real sizeScale
	required property color accentColor
	signal programmeSelected(var programme)

	color: "#2018212a"
	border.color: "#35ffffff"
	border.width: 1
	radius: Math.round(5 * sizeScale)

	ColumnLayout
	{
		anchors.fill: parent
		anchors.margins: Math.round(12 * schedule.sizeScale)
		spacing: Math.round(7 * schedule.sizeScale)

		RowLayout
		{
			Layout.fillWidth: true

			Label
			{
				text: qsTr("COMING UP")
				color: "white"
				font.pixelSize: Math.round(14 * schedule.sizeScale)
				font.bold: true
			}

			Item
			{
				Layout.fillWidth: true
			}

			Label
			{
				text: qsTr("NEXT %1 HOURS").arg(schedule.horizonHours)
				color: schedule.accentColor
				font.pixelSize: Math.round(10 * schedule.sizeScale)
				font.bold: true
			}
		}

		Item
		{
			Layout.fillWidth: true
			Layout.fillHeight: true

			ListView
			{
				id: scheduleList
				anchors.fill: parent
				clip: true
				boundsBehavior: Flickable.StopAtBounds
				spacing: Math.round(2 * schedule.sizeScale)
				model: schedule.programmes

				ScrollBar.vertical: ScrollBar
				{
					policy: ScrollBar.AsNeeded
				}

				delegate: Rectangle
				{
					id: scheduleRow
					required property var modelData
					required property int index
					readonly property bool selected:
						schedule.selectedStartTime > 0
							&& new Date(modelData.startTime).getTime()
								=== schedule.selectedStartTime
					width: ListView.view.width
					height: Math.round(58 * schedule.sizeScale)
					color: selected
						? Qt.rgba(
							schedule.accentColor.r,
							schedule.accentColor.g,
							schedule.accentColor.b,
							0.28)
						: rowHover.hovered
							? "#30495a67"
							: index % 2 ? "#182b3742" : "#102b3742"
					radius: Math.round(3 * schedule.sizeScale)

					HoverHandler
					{
						id: rowHover
						cursorShape: Qt.PointingHandCursor
					}

					TapHandler
					{
						acceptedButtons: Qt.LeftButton
						onTapped: schedule.programmeSelected(
							scheduleRow.modelData)
					}

					RowLayout
					{
						anchors.fill: parent
						anchors.margins: Math.round(7 * schedule.sizeScale)
						spacing: Math.round(8 * schedule.sizeScale)

						ColumnLayout
						{
							Layout.preferredWidth: Math.round(
								52 * schedule.sizeScale)
							spacing: 0

							Label
							{
								text: Qt.formatTime(
									scheduleRow.modelData.startTime,
									"HH:mm")
								color: schedule.accentColor
								font.pixelSize: Math.round(
									13 * schedule.sizeScale)
								font.bold: true
							}

							Label
							{
								text: Qt.formatTime(
									scheduleRow.modelData.endTime,
									"HH:mm")
								color: "#899ba9"
								font.pixelSize: Math.round(
									10 * schedule.sizeScale)
							}
						}

						ColumnLayout
						{
							Layout.fillWidth: true
							spacing: 1

							Label
							{
								Layout.fillWidth: true
								text: scheduleRow.modelData.title || ""
								color: "white"
								font.pixelSize: Math.round(
									13 * schedule.sizeScale)
								font.bold: scheduleRow.index === 0
								elide: Text.ElideRight
							}

							Label
							{
								Layout.fillWidth: true
								visible: text.length > 0
								text: scheduleRow.modelData.subtitle || ""
								color: "#9fb1bf"
								font.pixelSize: Math.round(
									10 * schedule.sizeScale)
								elide: Text.ElideRight
							}
						}
					}
				}
			}

			Label
			{
				anchors.centerIn: parent
				visible: schedule.programmes.length === 0
				text: qsTr("No upcoming programme information")
				color: "#9fb1bf"
				font.pixelSize: Math.round(12 * schedule.sizeScale)
				horizontalAlignment: Text.AlignHCenter
				wrapMode: Text.WordWrap
			}
		}
	}
}
