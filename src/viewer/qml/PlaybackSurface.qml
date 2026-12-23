import QtQuick

Item
{
	id: surface
	required property var output
	required property bool videoReady

	Item
	{
		id: rendererHost
		anchors.fill: parent
	}

	Rectangle
	{
		anchors.fill: parent
		visible: !surface.videoReady
		color: "black"
	}

	Image
	{
		anchors.fill: parent
		source: surface.output.seekPreviewSource
		visible: source.toString().length > 0
		fillMode: Image.PreserveAspectFit
		cache: false
	}

	Component.onCompleted: output.attachSurface(rendererHost)
	Component.onDestruction: output.detachSurface(rendererHost)
}
