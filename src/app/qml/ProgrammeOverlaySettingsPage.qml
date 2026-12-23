pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var draft
	ColorDialog
	{
		id: accentColorDialog
		title: qsTr("Select OSD accent color")
		onAccepted:
			page.draft.programmeOverlayColor = selectedColor.toString()
	}

	ColorDialog
	{
		id: backgroundColorDialog
		title: qsTr("Select OSD background color")
		onAccepted:
			page.draft.programmeOverlayBackgroundColor = selectedColor.toString()
	}

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		RowLayout
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0

			Label
			{
				Layout.fillWidth: true
				text: qsTr("On-screen display")
				font.pixelSize: 18
				font.bold: true
			}

			Button
			{
				text: qsTr("Reset to defaults")
				onClicked: page.draft.resetProgrammeOverlayDefaults()
				ToolTip.delay: 450
				ToolTip.visible: hovered
				ToolTip.text: qsTr("Stage the default OSD settings; use Apply to save them")
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Programme information overlay")
			font.bold: true
		}

		Rectangle
		{
			Layout.fillWidth: true
			Layout.preferredHeight: Math.max(
				150,
				overlayPreview.implicitHeight + 32)
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			color: "#24272c"
			border.color: page.palette.mid
			radius: 4
			clip: true

			Grid
			{
				id: checkerboard
				anchors.fill: parent
				columns: 12
				rows: 4

				Repeater
				{
					model: checkerboard.columns * checkerboard.rows

					delegate: Rectangle
					{
						required property int index
						width: checkerboard.width / checkerboard.columns
						height: checkerboard.height / checkerboard.rows
						color: ((index % checkerboard.columns)
							+ Math.floor(index / checkerboard.columns)) % 2
							? "#39424d"
							: "#66717e"
					}
				}
			}

			ProgrammeOverlayPanel
			{
				id: overlayPreview
				anchors.centerIn: parent
				width: Math.max(
					280,
					(parent.width - 32)
						* page.draft.programmeOverlayWidth / 100)
				height: implicitHeight
				sizeScale: page.draft.programmeOverlaySize / 100 * 1.75
				accentColor: page.draft.programmeOverlayColor
				backgroundColor:
					page.draft.programmeOverlayBackgroundColor
				textOpacity: page.draft.programmeOverlayTextOpacity
				backgroundOpacity: page.draft.programmeOverlayOpacity
				channelNumberText:
					page.draft.programmeOverlayNumberBase === 0 ? "0" : "1"
				channelName: qsTr("Example Channel")
				clockText: "20:15"
				currentTimeRange: "20:00–20:45"
				currentTitle: qsTr("Current programme")
				currentRemainingText: qsTr("30 min left")
				currentProgrammeAvailable: true
				programmeProgress: 0.34
				nextTimeRange: "20:45–21:30"
				nextTitle: qsTr("Following programme")
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Accent color")
			}

			SettingsColorButton
			{
				Layout.preferredWidth: 220
				selectedColor: page.draft.programmeOverlayColor
				onClicked:
				{
					accentColorDialog.selectedColor =
						page.draft.programmeOverlayColor
					accentColorDialog.open()
				}
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Background color")
			}

			SettingsColorButton
			{
				Layout.preferredWidth: 220
				selectedColor: page.draft.programmeOverlayBackgroundColor
				onClicked:
				{
					backgroundColorDialog.selectedColor =
						page.draft.programmeOverlayBackgroundColor
					backgroundColorDialog.open()
				}
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Text opacity")
			}

			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: 0
				to: 100
				stepSize: 1
				value: page.draft.programmeOverlayTextOpacity
				onMoved:
					page.draft.programmeOverlayTextOpacity = Math.round(value)
			}

			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(
					page.draft.programmeOverlayTextOpacity)
				horizontalAlignment: Text.AlignRight
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Background opacity")
			}

			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: 0
				to: 95
				stepSize: 1
				value: page.draft.programmeOverlayOpacity
				onMoved:
					page.draft.programmeOverlayOpacity = Math.round(value)
			}

			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(page.draft.programmeOverlayOpacity)
				horizontalAlignment: Text.AlignRight
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Width")
			}

			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: 50
				to: 100
				stepSize: 1
				value: page.draft.programmeOverlayWidth
				onMoved:
					page.draft.programmeOverlayWidth = Math.round(value)
			}

			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(page.draft.programmeOverlayWidth)
				horizontalAlignment: Text.AlignRight
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Size")
			}

			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: 75
				to: 200
				stepSize: 1
				value: page.draft.programmeOverlaySize
				onMoved:
					page.draft.programmeOverlaySize = Math.round(value)
			}

			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(page.draft.programmeOverlaySize)
				horizontalAlignment: Text.AlignRight
			}
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Scale OSD with the video size")
			checked: page.draft.programmeOverlayScaleWithVideo
			onClicked:
				page.draft.programmeOverlayScaleWithVideo = checked
			ToolTip.delay: 450
			ToolTip.visible: hovered
			ToolTip.text: qsTr("Treat the selected size as the size for a 1080-high video viewport")
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
