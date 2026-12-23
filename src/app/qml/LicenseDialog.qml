pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog
{
	id: dialog

	required property var controller
	parent: Overlay.overlay
	anchors.centerIn: parent
	width: Math.min(780, parent.width - 24)
	height: Math.min(600, parent.height - 24)
	modal: true
	title: qsTr("Licences and third-party notices")
	standardButtons: Dialog.Close
	onAboutToShow:
	{
		documentPicker.model = controller.licenseDocuments()
		documentPicker.currentIndex = 0
	}

	contentItem: ColumnLayout
	{
		ComboBox
		{
			id: documentPicker
			objectName: "licenseDocumentPicker"
			Layout.fillWidth: true
			textRole: "title"
			valueRole: "text"
		}

		ScrollView
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			contentWidth: availableWidth

			TextArea
			{
				objectName: "licenseText"
				readOnly: true
				selectByMouse: true
				textFormat: TextEdit.PlainText
				wrapMode: TextEdit.Wrap
				text: documentPicker.currentValue ?? ""
				onTextChanged: cursorPosition = 0
			}
		}

		Button
		{
			text: qsTr("Open documentation folder")
			visible: dialog.visible && dialog.controller.licenseDirectory().toString().length > 0
			onClicked: Qt.openUrlExternally(dialog.controller.licenseDirectory())
		}
	}
}
