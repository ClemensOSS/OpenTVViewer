pragma Singleton

import QtQml

QtObject
{
	property string density: "compact"
	property string separatorStyle: "subtle"
	readonly property bool standardDensity: density === "standard"
	readonly property int compactSpacing: standardDensity ? 6 : 4
	readonly property int controlSpacing: standardDensity ? 10 : 8
	readonly property int sectionSpacing: 10
	readonly property int contentMargin: standardDensity ? 14 : 12
	readonly property int pageMargin: standardDensity ? 18 : 16

	readonly property int listRowHeight: standardDensity ? 34 : 28
	readonly property int scrollBarWidth: standardDensity ? 16 : 14
	readonly property int scrollBarPadding: 2
	readonly property int scrollBarHandleWidth: 8
	readonly property int dividerWidth: separatorStyle === "none" ? 0 : 1

	readonly property int sidePanelWidth: standardDensity ? 320 : 300
	readonly property int edgeRevealWidth: 20
	readonly property int resizeBorderWidth: 6
	readonly property int resizeCornerSize: 10

	readonly property int overlayMaximumWidth: 520
	readonly property int overlayMargin: 16
}
