import QtQuick
import QtQuick.Window

Window
{
	id: videotextWindow
	required property var playbackModel
	required property int backgroundOpacity
	width: 760
	height: 480
	minimumWidth: 520
	minimumHeight: 360
	title: qsTr("Videotext — page %1").arg(playbackModel.videotextPage)
	color: "black"
	flags: Qt.Dialog
	modality: Qt.NonModal

	VideotextView
	{
		anchors.fill: parent
		playbackModel: videotextWindow.playbackModel
		active: videotextWindow.visible
		opacityControlVisible: false
		backgroundOpacity: videotextWindow.backgroundOpacity
		onCloseRequested: videotextWindow.hide()
		onActivationRequested: videotextWindow.hide()
	}
}
