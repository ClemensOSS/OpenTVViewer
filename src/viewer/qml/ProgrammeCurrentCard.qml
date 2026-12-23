import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle
{
	id: currentCard
	required property var programme
	required property bool isCurrent
	required property double nowMilliseconds
	required property real sizeScale
	required property color accentColor
	readonly property real progress:
	{
		if (!programme.available)
		{
			return 0
		}
		const start = new Date(programme.startTime).getTime()
		const end = new Date(programme.endTime).getTime()
		return end > start
			? Math.max(
				0,
				Math.min(1, (nowMilliseconds - start) / (end - start)))
			: 0
	}
	readonly property int remainingMinutes:
	{
		if (!programme.available)
		{
			return 0
		}
		const end = new Date(programme.endTime).getTime()
		return Math.max(0, Math.ceil((end - nowMilliseconds) / 60000))
	}
	readonly property int minutesUntilStart:
	{
		if (!programme.available)
		{
			return 0
		}
		const start = new Date(programme.startTime).getTime()
		return Math.max(0, Math.ceil((start - nowMilliseconds) / 60000))
	}
	readonly property string timeRange: programme.available
		? Qt.formatTime(programme.startTime, "HH:mm")
			+ "–"
			+ Qt.formatTime(programme.endTime, "HH:mm")
		: ""
	readonly property string description: programme.available
		? (programme.description || programme.subtitle || "")
		: ""

	color: "#281f2b35"
	border.color: "#35ffffff"
	border.width: 1
	radius: Math.round(5 * sizeScale)

	ColumnLayout
	{
		anchors.fill: parent
		anchors.margins: Math.round(14 * currentCard.sizeScale)
		spacing: Math.round(7 * currentCard.sizeScale)

		RowLayout
		{
			Layout.fillWidth: true

			Label
			{
				text: currentCard.isCurrent
					? qsTr("ON NOW")
					: qsTr("PROGRAMME DETAILS")
				color: currentCard.accentColor
				font.pixelSize: Math.round(12 * currentCard.sizeScale)
				font.bold: true
			}

			Item
			{
				Layout.fillWidth: true
			}

			Label
			{
				text: currentCard.timeRange
				color: "#c4d0d9"
				font.pixelSize: Math.round(12 * currentCard.sizeScale)
			}
		}

		Label
		{
			Layout.fillWidth: true
			text: currentCard.programme.available
				? currentCard.programme.title
				: qsTr("Programme information unavailable")
			color: "white"
			font.pixelSize: Math.round(22 * currentCard.sizeScale)
			font.bold: true
			wrapMode: Text.WordWrap
			maximumLineCount: 2
			elide: Text.ElideRight
		}

		Label
		{
			Layout.fillWidth: true
			visible: text.length > 0
			text: currentCard.programme.subtitle || ""
			color: "#d1dbe2"
			font.pixelSize: Math.round(13 * currentCard.sizeScale)
			font.italic: true
			elide: Text.ElideRight
		}

		Rectangle
		{
			visible: currentCard.isCurrent
			Layout.fillWidth: true
			Layout.preferredHeight: Math.max(
				3,
				Math.round(4 * currentCard.sizeScale))
			color: "#465562"
			radius: 2

			Rectangle
			{
				width: parent.width * currentCard.progress
				height: parent.height
				color: currentCard.accentColor
				radius: 2
			}
		}

		Label
		{
			Layout.fillWidth: true
			text: !currentCard.programme.available
				? ""
				: currentCard.isCurrent
					? qsTr("%1 minutes remaining").arg(
						currentCard.remainingMinutes)
					: qsTr("Starts in %1 minutes").arg(
						currentCard.minutesUntilStart)
			color: "#9fb1bf"
			font.pixelSize: Math.round(11 * currentCard.sizeScale)
		}

		Label
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			text: currentCard.description
			color: "#c8d4dd"
			font.pixelSize: Math.round(13 * currentCard.sizeScale)
			wrapMode: Text.WordWrap
			elide: Text.ElideRight
			maximumLineCount: 7
		}
	}
}
