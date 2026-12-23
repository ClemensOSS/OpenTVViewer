import QtQuick
import QtQuick.Controls

ScrollBar
{
	id: scrollBar
	property int handleThickness: UiMetrics.scrollBarHandleWidth
	property real handleRadius: 3
	property color idleHandleColor: palette.mid
	implicitWidth: orientation === Qt.Vertical
		? UiMetrics.scrollBarWidth
		: 80
	implicitHeight: orientation === Qt.Horizontal
		? UiMetrics.scrollBarWidth
		: 80
	padding: UiMetrics.scrollBarPadding
	visible: parent !== null
		&& parent.visible
		&& (policy === ScrollBar.AlwaysOn
			|| (policy === ScrollBar.AsNeeded && size < 0.999))

	background: Rectangle
	{
		color: scrollBar.palette.alternateBase
		border.width: UiMetrics.dividerWidth
		border.color: scrollBar.palette.mid
	}

	contentItem: Rectangle
	{
		implicitWidth: scrollBar.handleThickness
		implicitHeight: scrollBar.handleThickness
		radius: scrollBar.handleRadius
		color: scrollBar.pressed
			? scrollBar.palette.highlight
			: scrollBar.hovered
				? Qt.lighter(scrollBar.idleHandleColor, 1.2)
				: scrollBar.idleHandleColor
	}
}
