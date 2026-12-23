import QtQuick
import QtQuick.Controls

// A bouquet's icon: its image, or its symbol, or else the fallback text
// (its position, or a star for Favourites), centred in the item.
Item
{
	id: bouquetIcon
	property url source: ""
	property string symbol: ""
	property string fallbackText: ""
	property color color: palette.text
	property bool bold: true
	property real pixelSize: Math.max(10, Math.min(height * 0.75, 20))
	readonly property bool hasImage: source.toString().length > 0

	implicitWidth: 40
	implicitHeight: 24

	Image
	{
		anchors.fill: parent
		source: bouquetIcon.source
		sourceSize.height: 48
		fillMode: Image.PreserveAspectFit
		asynchronous: true
		visible: bouquetIcon.hasImage
	}

	Label
	{
		anchors.fill: parent
		visible: !bouquetIcon.hasImage
		text: bouquetIcon.symbol.length > 0 ? bouquetIcon.symbol : bouquetIcon.fallbackText
		horizontalAlignment: Text.AlignHCenter
		verticalAlignment: Text.AlignVCenter
		fontSizeMode: Text.HorizontalFit
		minimumPixelSize: 8
		font.pixelSize: bouquetIcon.pixelSize
		font.bold: bouquetIcon.bold
		color: bouquetIcon.color
	}
}
