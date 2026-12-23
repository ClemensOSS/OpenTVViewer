pragma ComponentBehavior: Bound

import QtQuick

// Uniform rows expose a dragPreviewData snapshot so the delegate can be
// recycled while the pointer scrolls the list.
ListView
{
	id: list
	required property real rowHeight
	required property Component dragPreview
	property real handleWidth: 30
	property real scrollBarGutter: UiMetrics.scrollBarWidth
	readonly property int dragSourceIndex: grip.sourceIndex
	readonly property bool dragging: dragSourceIndex >= 0
	readonly property var previewData: grip.previewData
	readonly property real pointerY: handler.centroid.position.y
	readonly property real offset: contentY - originY
	readonly property int dragInsertionIndex: dragging
		? Math.max(0, Math.min(count, Math.round(
			(offset + Math.max(0, Math.min(height, pointerY))) / rowHeight)))
		: -1
	signal moveRequested(int sourceIndex, int targetIndex)

	clip: true
	boundsBehavior: Flickable.StopAtBounds
	interactive: !dragging

	Item
	{
		id: grip
		parent: list
		width: list.handleWidth
		height: list.height
		z: 19
		property int sourceIndex: -1
		property var previewData: null

		HoverHandler
		{
			cursorShape: list.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
		}

		DragHandler
		{
			id: handler
			target: null
			xAxis.enabled: false
			grabPermissions: PointerHandler.CanTakeOverFromAnything
			onActiveChanged:
			{
				if (active)
				{
					const point = grip.mapToItem(list.contentItem, centroid.pressPosition)
					const row = list.itemAt(point.x, point.y)
					if (row !== null)
					{
						grip.previewData = row.dragPreviewData
						grip.sourceIndex = row.index
					}
					return
				}
				const source = grip.sourceIndex
				const insertion = list.dragInsertionIndex
				const target = insertion > source ? insertion - 1 : insertion
				grip.sourceIndex = -1
				grip.previewData = null
				if (source >= 0 && source < list.count && target >= 0 && target !== source)
				{
					list.moveRequested(source, target)
				}
			}
		}
	}

	Timer
	{
		readonly property real edge: Math.min(list.rowHeight * 1.5, list.height / 3)
		readonly property real distance: list.pointerY < edge ? list.pointerY - edge
			: Math.max(0, list.pointerY - (list.height - edge))
		interval: 16
		repeat: true
		running: list.dragging && (distance < 0 && !list.atYBeginning
			|| distance > 0 && !list.atYEnd)
		onTriggered:
		{
			const start = list.originY
			const end = start + Math.max(0, list.contentHeight - list.height)
			const step = Math.sign(distance) * Math.max(1, Math.min(12, Math.abs(distance) / 4))
			list.contentY = Math.max(start, Math.min(end, list.contentY + step))
		}
	}

	Rectangle
	{
		parent: list
		width: list.width - list.scrollBarGutter
		height: 3
		y: Math.max(0, Math.min(list.height - height,
			list.dragInsertionIndex * list.rowHeight - list.offset))
		z: 20
		visible: list.dragging
		color: list.palette.highlight
	}

	Rectangle
	{
		parent: list
		x: 4
		y: Math.max(2, Math.min(list.height - height - 2, list.pointerY - height / 2))
		width: list.width - list.scrollBarGutter - 8
		height: list.rowHeight
		z: 21
		visible: list.dragging
		radius: 2
		color: list.palette.highlight
		border.color: list.palette.light
		opacity: 0.82

		Loader
		{
			anchors.fill: parent
			active: list.dragging
			sourceComponent: list.dragPreview
		}
	}
}
