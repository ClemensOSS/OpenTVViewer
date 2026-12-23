import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle
{
	id: volumeOverlay
	required property var playbackModel
	required property color accentColor
	required property color backgroundColor
	required property int backgroundOpacity
	property bool suppressed: false

	implicitWidth: 230
	implicitHeight: 42
	visible: hideTimer.running && !suppressed
	color: Qt.rgba(
		backgroundColor.r,
		backgroundColor.g,
		backgroundColor.b,
		backgroundOpacity / 100)
	border.color: accentColor
	radius: 3

	function show()
	{
		hideTimer.restart()
	}

	Timer
	{
		id: hideTimer
		interval: 1200
	}

	RowLayout
	{
		anchors.fill: parent
		anchors.leftMargin: UiMetrics.contentMargin
		anchors.rightMargin: UiMetrics.contentMargin
		spacing: UiMetrics.sectionSpacing

		ProgressBar
		{
			Layout.fillWidth: true
			from: 0
			to: 100
			value: volumeOverlay.playbackModel.volume
			palette.highlight: volumeOverlay.accentColor
		}

		Label
		{
			Layout.preferredWidth: 42
			horizontalAlignment: Text.AlignRight
			text: qsTr("%1%").arg(volumeOverlay.playbackModel.volume)
			color: "white"
		}
	}
}
