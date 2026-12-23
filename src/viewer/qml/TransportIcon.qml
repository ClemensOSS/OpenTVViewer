import QtQuick

// Media transport glyphs drawn locally, so they do not depend on the icon
// theme or on font coverage. kind: play, pause, record, save, stop or eject.
Canvas
{
	id: transportIcon
	property string kind: "play"
	property color iconColor: "white"
	implicitWidth: 16
	implicitHeight: 16
	onKindChanged: requestPaint()
	onIconColorChanged: requestPaint()
	onWidthChanged: requestPaint()
	onHeightChanged: requestPaint()

	onPaint:
	{
		const context = getContext("2d")
		context.reset()
		const size = Math.min(width, height)
		const left = (width - size) / 2
		const top = (height - size) / 2
		context.fillStyle = iconColor
		context.strokeStyle = iconColor
		context.lineWidth = Math.max(1.5, size / 10)
		context.lineJoin = "round"
		context.lineCap = "round"
		context.beginPath()
		if (kind === "play")
		{
			context.moveTo(left + size * 0.25, top + size * 0.15)
			context.lineTo(left + size * 0.85, top + size * 0.5)
			context.lineTo(left + size * 0.25, top + size * 0.85)
			context.closePath()
			context.fill()
		}
		else if (kind === "pause")
		{
			context.fillRect(left + size * 0.22, top + size * 0.15,
				size * 0.2, size * 0.7)
			context.fillRect(left + size * 0.58, top + size * 0.15,
				size * 0.2, size * 0.7)
		}
		else if (kind === "record")
		{
			context.arc(left + size / 2, top + size / 2, size * 0.34,
				0, 2 * Math.PI)
			context.fill()
		}
		else if (kind === "stop")
		{
			context.fillRect(left + size * 0.2, top + size * 0.2,
				size * 0.6, size * 0.6)
		}
		else if (kind === "eject")
		{
			context.moveTo(left + size * 0.5, top + size * 0.15)
			context.lineTo(left + size * 0.88, top + size * 0.6)
			context.lineTo(left + size * 0.12, top + size * 0.6)
			context.closePath()
			context.fill()
			context.fillRect(left + size * 0.12, top + size * 0.7,
				size * 0.76, size * 0.14)
		}
		else if (kind === "save")
		{
			// Arrow into a tray.
			context.moveTo(left + size * 0.5, top + size * 0.1)
			context.lineTo(left + size * 0.5, top + size * 0.6)
			context.moveTo(left + size * 0.28, top + size * 0.4)
			context.lineTo(left + size * 0.5, top + size * 0.62)
			context.lineTo(left + size * 0.72, top + size * 0.4)
			context.moveTo(left + size * 0.14, top + size * 0.62)
			context.lineTo(left + size * 0.14, top + size * 0.88)
			context.lineTo(left + size * 0.86, top + size * 0.88)
			context.lineTo(left + size * 0.86, top + size * 0.62)
			context.stroke()
		}
	}
}
