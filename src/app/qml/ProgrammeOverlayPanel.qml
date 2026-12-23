import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item
{
	id: panel
	required property real sizeScale
	required property color accentColor
	required property color backgroundColor
	required property int textOpacity
	required property int backgroundOpacity
	property string channelNumberText: "—"
	property string channelName: ""
	property string clockText: ""
	property string currentTimeRange: ""
	property string currentTitle: ""
	property string currentRemainingText: ""
	property bool currentProgrammeAvailable: false
	property real programmeProgress: 0
	property string nextTimeRange: ""
	property string nextTitle: ""

	implicitHeight: Math.round(98 * sizeScale)

	Rectangle
	{
		anchors.fill: parent
		color: Qt.rgba(
			panel.backgroundColor.r,
			panel.backgroundColor.g,
			panel.backgroundColor.b,
			panel.backgroundOpacity / 100)
		border.color: "#55ffffff"
		border.width: 1
		radius: 4
	}

	RowLayout
	{
		anchors.fill: parent
		anchors.margins: Math.round(10 * panel.sizeScale)
		spacing: Math.round(10 * panel.sizeScale)
		opacity: panel.textOpacity / 100

		Label
		{
			Layout.preferredWidth: Math.round(68 * panel.sizeScale)
			Layout.minimumWidth: Layout.preferredWidth
			Layout.maximumWidth: Layout.preferredWidth
			Layout.fillHeight: true
			text: panel.channelNumberText
			color: "white"
			font.pixelSize: Math.round(30 * panel.sizeScale)
			font.bold: true
			horizontalAlignment: Text.AlignHCenter
			verticalAlignment: Text.AlignVCenter
		}

		Rectangle
		{
			Layout.preferredWidth: Math.max(1, Math.round(panel.sizeScale))
			Layout.fillHeight: true
			color: "#36ffffff"
		}

		ColumnLayout
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			spacing: Math.round(2 * panel.sizeScale)

			RowLayout
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.round(23 * panel.sizeScale)
				spacing: Math.round(8 * panel.sizeScale)

				Label
				{
					Layout.fillWidth: true
					text: panel.channelName
					color: "white"
					font.pixelSize: Math.round(16 * panel.sizeScale)
					font.bold: true
					elide: Text.ElideRight
				}

				Label
				{
					text: panel.clockText
					color: "white"
					font.pixelSize: Math.round(14 * panel.sizeScale)
				}
			}

			RowLayout
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.round(20 * panel.sizeScale)
				spacing: Math.round(8 * panel.sizeScale)

				Label
				{
					Layout.preferredWidth: Math.round(42 * panel.sizeScale)
					text: qsTr("NOW")
					color: panel.accentColor
					font.pixelSize: Math.round(12 * panel.sizeScale)
					font.bold: true
				}

				Label
				{
					Layout.preferredWidth: Math.round(92 * panel.sizeScale)
					text: panel.currentTimeRange
					color: "#d5e0e8"
					font.pixelSize: Math.round(12 * panel.sizeScale)
				}

				Label
				{
					Layout.fillWidth: true
					text: panel.currentTitle
					color: "white"
					font.pixelSize: Math.round(13 * panel.sizeScale)
					font.bold: panel.currentProgrammeAvailable
					elide: Text.ElideRight
				}

				Label
				{
					Layout.preferredWidth: Math.round(68 * panel.sizeScale)
					text: panel.currentRemainingText
					color: "#aebdca"
					font.pixelSize: Math.round(11 * panel.sizeScale)
					horizontalAlignment: Text.AlignRight
				}
			}

			Rectangle
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.max(
					2,
					Math.round(3 * panel.sizeScale))
				color: "#465562"
				radius: 1

				Rectangle
				{
					width: parent.width * panel.programmeProgress
					height: parent.height
					color: panel.accentColor
					radius: 1
				}
			}

			RowLayout
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.round(20 * panel.sizeScale)
				spacing: Math.round(8 * panel.sizeScale)

				Label
				{
					Layout.preferredWidth: Math.round(42 * panel.sizeScale)
					text: qsTr("NEXT")
					color: "#9fb1bf"
					font.pixelSize: Math.round(12 * panel.sizeScale)
					font.bold: true
				}

				Label
				{
					Layout.preferredWidth: Math.round(92 * panel.sizeScale)
					text: panel.nextTimeRange
					color: "#aebdca"
					font.pixelSize: Math.round(12 * panel.sizeScale)
				}

				Label
				{
					Layout.fillWidth: true
					text: panel.nextTitle
					color: "#c2d0da"
					font.pixelSize: Math.round(12 * panel.sizeScale)
					elide: Text.ElideRight
				}
			}
		}
	}
}
