pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item
{
	id: shortcutsOverlay
	required property var controller
	property bool shown: false
	readonly property color backgroundColor:
		controller.programmeOverlayBackgroundColor
	readonly property color accentColor: controller.programmeOverlayColor
	readonly property var shortcutGroups:
	[
		{
			title: qsTr("Viewer"),
			entries:
			[
				{ keys: qsTr("F or F11"), action: qsTr("Toggle fullscreen") },
				{ keys: qsTr("V"), action: qsTr("Open videotext; repeat to change OSD opacity") },
				{ keys: qsTr("Q"), action: qsTr("Toggle playback diagnostics") },
				{ keys: qsTr("Space"), action: qsTr("Pause or resume timeshift playback") },
				{ keys: qsTr("R"), action: qsTr("Start or stop recording") },
				{ keys: qsTr("Ctrl+N"), action: qsTr("Open another viewer window") },
				{ keys: qsTr("Ctrl+O"), action: qsTr("Open a media file; files can also be dropped on the viewer") },
				{ keys: "T", action: qsTr("Toggle HDR tone mapping") },
				{ keys: qsTr("P"), action: qsTr("Toggle this shortcut reference") },
				{ keys: qsTr("Ctrl+S"), action: qsTr("Open channel search") },
				{ keys: qsTr("Ctrl+L"), action: qsTr("Open channel editor") },
				{ keys: qsTr("Ctrl+,"), action: qsTr("Open settings") },
				{ keys: qsTr("Ctrl+Q"), action: qsTr("Quit OpenTVViewer") }
			]
		},
		{
			title: qsTr("Programme overlays"),
			entries:
			[
				{ keys: qsTr("Number keys or numpad"), action: qsTr("Enter a favourite channel number") },
				{ keys: qsTr("+ or −"), action: qsTr("Select the next or previous favourite channel") },
				{ keys: qsTr("Enter"), action: qsTr("Pin the compact OSD, confirm a channel, or close it") },
				{ keys: qsTr("Shift+Enter or E"), action: qsTr("Toggle the extended programme guide") },
				{ keys: qsTr("Up or K"), action: qsTr("Highlight the following favourite") },
				{ keys: qsTr("Down or J"), action: qsTr("Highlight the previous favourite") },
				{ keys: qsTr("Escape"), action: qsTr("Close the topmost overlay") },
				{ keys: qsTr("Left or H"), action: qsTr("Decrease volume") },
				{ keys: qsTr("Right or L"), action: qsTr("Increase volume") }
			]
		},
		{
			title: qsTr("Videotext"),
			entries:
			[
				{ keys: qsTr("Number keys or numpad"), action: qsTr("Enter a three-digit page") },
				{ keys: qsTr("Left/Right"), action: qsTr("Move backward or forward through page history") },
				{ keys: qsTr("+ or −"), action: qsTr("Increase or decrease the page number") },
				{ keys: qsTr("Backspace"), action: qsTr("Return to the previously visited page") },
				{ keys: qsTr("V"), action: qsTr("Cycle OSD opacity") },
				{ keys: qsTr("Escape"), action: qsTr("Close videotext") }
			]
		},
		{
			title: qsTr("Mouse"),
			entries:
			[
				{ keys: qsTr("Double left-click"), action: qsTr("Toggle fullscreen") },
				{ keys: qsTr("Middle-click"), action: qsTr("Toggle the extended programme guide") },
				{ keys: qsTr("Mouse wheel"), action: qsTr("Adjust volume") }
			]
		}
	]

	visible: shown
	focus: visible
	onVisibleChanged:
	{
		if (visible)
		{
			forceActiveFocus()
		}
	}
	Keys.priority: Keys.BeforeItem
	Keys.onPressed: event =>
	{
		if (event.key === Qt.Key_Escape || event.key === Qt.Key_P)
		{
			dismiss()
			event.accepted = true
		}
	}

	function show()
	{
		shown = true
	}

	function dismiss()
	{
		shown = false
	}

	function toggle()
	{
		shown = !shown
	}

	Rectangle
	{
		anchors.fill: parent
		color: Qt.rgba(
			shortcutsOverlay.backgroundColor.r,
			shortcutsOverlay.backgroundColor.g,
			shortcutsOverlay.backgroundColor.b,
			0.96)
		border.color: "#65ffffff"
		border.width: 1
		radius: 4
	}

	MouseArea
	{
		anchors.fill: parent
		acceptedButtons: Qt.AllButtons
	}

	ColumnLayout
	{
		anchors.fill: parent
		spacing: 0

		RowLayout
		{
			Layout.fillWidth: true
			Layout.margins: 12

			Label
			{
				Layout.fillWidth: true
				text: qsTr("Shortcuts")
				color: "white"
				font.pixelSize: 20
				font.bold: true
			}

			Button
			{
				text: qsTr("Close")
				onClicked: shortcutsOverlay.dismiss()
			}
		}

		Rectangle
		{
			Layout.fillWidth: true
			Layout.preferredHeight: 1
			color: "#45ffffff"
		}

		ScrollView
		{
			id: shortcutScroll
			Layout.fillWidth: true
			Layout.fillHeight: true
			clip: true

			ColumnLayout
			{
				width: shortcutScroll.availableWidth
				spacing: 4

				Repeater
				{
					model: shortcutsOverlay.shortcutGroups

					delegate: ColumnLayout
					{
						required property var modelData

						Layout.fillWidth: true
						Layout.leftMargin: 16
						Layout.rightMargin: 16
						Layout.topMargin: 10
						spacing: 3

						Label
						{
							Layout.fillWidth: true
							text: parent.modelData.title
							color: shortcutsOverlay.accentColor
							font.pixelSize: 15
							font.bold: true
						}

						Repeater
						{
							model: parent.modelData.entries

							delegate: RowLayout
							{
								required property var modelData

								Layout.fillWidth: true
								Layout.preferredHeight: 30
								spacing: 12

								Label
								{
									Layout.preferredWidth: 150
									text: parent.modelData.keys
									color: "white"
									font.family: "monospace"
									font.bold: true
								}

								Label
								{
									Layout.fillWidth: true
									text: parent.modelData.action
									color: "#d0d9e0"
									wrapMode: Text.WordWrap
								}
							}
						}
					}
				}

				Item
				{
					Layout.preferredHeight: 12
				}
			}
		}
	}
}
