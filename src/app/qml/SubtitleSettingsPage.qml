pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft
	readonly property var fontOptions:
	{
		const options = [
			{ label: qsTr("System default"), value: "" }
		]
		for (const family of controller.subtitleFontFamilies)
		{
			options.push({ label: family, value: family })
		}
		return options
	}
	ColorDialog
	{
		id: textColorDialog
		title: qsTr("Select subtitle text color")
		onAccepted:
			page.draft.subtitleTextColor = selectedColor.toString()
	}

	ColorDialog
	{
		id: backgroundColorDialog
		title: qsTr("Select subtitle background color")
		onAccepted:
			page.draft.subtitleBackgroundColor = selectedColor.toString()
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
				text: qsTr("Subtitles")
				font.pixelSize: 18
				font.bold: true
			}

			Button
			{
				text: qsTr("Reset to defaults")
				onClicked: page.draft.resetTextSubtitleDefaults()
				ToolTip.delay: 450
				ToolTip.visible: hovered
				ToolTip.text: qsTr("Stage the default text and teletext subtitle settings; use Apply to save them")
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Global")
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Height is shared by text and teletext subtitles. DVB subtitles use it only when their position override is enabled.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Height")
			}

			Slider
			{
				Layout.preferredWidth: 280
				Layout.maximumWidth: 280
				from: 0
				to: 100
				stepSize: 1
				value: page.draft.subtitleHeight
				onMoved: page.draft.subtitleHeight = Math.round(value)
				ToolTip.delay: 450
				ToolTip.visible: hovered
				ToolTip.text: qsTr("0% is bottom; 100% is top")
			}

			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(page.draft.subtitleHeight)
				horizontalAlignment: Text.AlignRight
			}

			Rectangle
			{
				id: heightPreview
				property color subtitleBackgroundColor:
					page.draft.subtitleBackgroundColor
				Layout.preferredWidth: 160
				Layout.preferredHeight: 90
				color: "#24272c"
				border.color: page.palette.mid
				radius: 3
				clip: true

				Rectangle
				{
					id: heightPreviewSubtitle
					readonly property real previewScale:
						heightPreview.width / 1920
					readonly property real previewPadding:
						page.draft.subtitleBackgroundPadding === 0
							? 0
							: Math.max(
								1,
								Math.round(
									page.draft.subtitleBackgroundPadding
										* previewScale))
					width: Math.min(
						parent.width,
						heightPreviewText.width + 2 * previewPadding)
					height: heightPreviewText.height + 2 * previewPadding
					x: (parent.width - width) / 2
					y: heightPreview.border.width
					+ (parent.height - 2 * heightPreview.border.width - height)
						* (1 - page.draft.subtitleHeight / 100)
					color: Qt.rgba(
						heightPreview.subtitleBackgroundColor.r,
						heightPreview.subtitleBackgroundColor.g,
						heightPreview.subtitleBackgroundColor.b,
						page.draft.subtitleBackgroundOpacity / 100)
					radius: Math.min(2, previewPadding)

					Rectangle
					{
						id: heightPreviewText
						anchors.centerIn: parent
						width: 650 * heightPreviewSubtitle.previewScale
							* page.draft.subtitleTextSize / 24
						height: Math.max(
							1,
							page.draft.subtitleTextSize
								* heightPreviewSubtitle.previewScale)
						color: page.draft.subtitleTextColor
						opacity: page.draft.subtitleTextOpacity / 100
					}
				}
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.topMargin: 6
			text: qsTr("Teletext subtitles")
			font.bold: true
		}

		Rectangle
		{
			id: subtitlePreview
			Layout.fillWidth: true
			Layout.preferredHeight: subtitlePreviewLines.implicitHeight
				+ 2 * page.draft.subtitleBackgroundPadding + 32
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			color: "#24272c"
			border.color: page.palette.mid
			radius: 4

			Canvas
			{
				id: subtitlePreviewBackground
				anchors.fill: parent
				property color backgroundColor:
					page.draft.subtitleBackgroundColor
				property real backgroundOpacity:
					page.draft.subtitleBackgroundOpacity
				property real backgroundPadding:
					page.draft.subtitleBackgroundPadding
				property bool separateLineBackgrounds:
					page.draft.subtitleSeparateLineBackgrounds
				property real lineSpacing: page.draft.subtitleLineSpacing
				property real textSize: page.draft.subtitleTextSize
				property string fontFamily: page.draft.subtitleFontFamily

				function addRoundedRectangle(context, x, y, width, height, radius)
				{
					const boundedRadius = Math.max(
						0,
						Math.min(radius, width / 2, height / 2))
					context.moveTo(x + boundedRadius, y)
					context.lineTo(x + width - boundedRadius, y)
					context.arcTo(
						x + width,
						y,
						x + width,
						y + boundedRadius,
						boundedRadius)
					context.lineTo(x + width, y + height - boundedRadius)
					context.arcTo(
						x + width,
						y + height,
						x + width - boundedRadius,
						y + height,
						boundedRadius)
					context.lineTo(x + boundedRadius, y + height)
					context.arcTo(
						x,
						y + height,
						x,
						y + height - boundedRadius,
						boundedRadius)
					context.lineTo(x, y + boundedRadius)
					context.arcTo(
						x,
						y,
						x + boundedRadius,
						y,
						boundedRadius)
					context.closePath()
				}

				onPaint:
				{
					const context = getContext("2d")
					context.reset()
					context.clearRect(0, 0, width, height)
					context.globalAlpha = backgroundOpacity / 100
					context.fillStyle = backgroundColor
					context.beginPath()
					const padding = backgroundPadding
					const radius = Math.min(6, padding)
					if (separateLineBackgrounds)
					{
						for (let index = 0;
							index < subtitlePreviewRepeater.count;
							++index)
						{
							const line = subtitlePreviewRepeater.itemAt(index)
							addRoundedRectangle(
								context,
								subtitlePreviewLines.x + line.x - padding,
								subtitlePreviewLines.y + line.y - padding,
								line.width + 2 * padding,
								line.height + 2 * padding,
								radius)
						}
					}
					else
					{
						addRoundedRectangle(
							context,
							subtitlePreviewLines.x - padding,
							subtitlePreviewLines.y - padding,
							subtitlePreviewLines.width + 2 * padding,
							subtitlePreviewLines.height + 2 * padding,
							radius)
					}
					context.fill()
				}

				onBackgroundColorChanged: requestPaint()
				onBackgroundOpacityChanged: requestPaint()
				onBackgroundPaddingChanged: requestPaint()
				onSeparateLineBackgroundsChanged: requestPaint()
				onLineSpacingChanged: requestPaint()
				onTextSizeChanged: requestPaint()
				onFontFamilyChanged: requestPaint()
				onWidthChanged: requestPaint()
				onHeightChanged: requestPaint()
				Component.onCompleted: requestPaint()
			}

			Column
			{
				id: subtitlePreviewLines
				anchors.centerIn: parent
				spacing: page.draft.subtitleLineSpacing

				Repeater
				{
					id: subtitlePreviewRepeater
					model:
					[
						qsTr("Lorem ipsum dolor sit amet,"),
						qsTr("consectetur adipiscing elit.")
					]

					delegate: Item
					{
						required property string modelData
						width: subtitlePreviewLine.width
						height: subtitlePreviewLine.height
						x: (subtitlePreviewLines.width - width) / 2

						Text
						{
							id: subtitlePreviewLine
							text: parent.modelData
							color: page.draft.subtitleTextColor
							opacity: page.draft.subtitleTextOpacity / 100
							font.family: page.draft.subtitleFontFamily
							font.pixelSize: page.draft.subtitleTextSize
							font.weight: Font.DemiBold
						}
					}
				}
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 166
			Layout.rightMargin: 16
			text: qsTr("These controls style text and teletext subtitles. DVB color override also uses the selected text color, background, opacity, padding, and background layout.")
			wrapMode: Text.WordWrap
			opacity: 0.7
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Font")
			}
			SettingsComboBox
			{
				id: fontComboBox
				Layout.preferredWidth: 320
				textRole: "label"
				valueRole: "value"
				model: page.fontOptions
				contentItem: Label
				{
					text: fontComboBox.displayText
					font.family: fontComboBox.currentValue.length > 0
						? fontComboBox.currentValue
						: fontComboBox.font.family
					color: fontComboBox.palette.buttonText
					leftPadding: 8
					verticalAlignment: Text.AlignVCenter
					elide: Text.ElideRight
					clip: false
				}
				delegate: ItemDelegate
				{
					id: fontDelegate
					required property int index

					width: fontComboBox.width
					topPadding: 7
					bottomPadding: 7
					implicitHeight: Math.max(
						38,
						implicitContentHeight + topPadding + bottomPadding)
					text: fontComboBox.textAt(index)
					highlighted: fontComboBox.highlightedIndex === index

					contentItem: Label
					{
						text: fontDelegate.text
						font.family: fontComboBox.model[fontDelegate.index].value
							|| fontComboBox.font.family
						color: fontDelegate.highlighted
							? fontComboBox.palette.highlightedText
							: fontComboBox.palette.text
						leftPadding: 8
						verticalAlignment: Text.AlignVCenter
						elide: Text.ElideRight
						clip: false
					}
				}
				currentIndex:
				{
					for (let index = 0; index < model.length; ++index)
					{
						if (model[index].value === page.draft.subtitleFontFamily)
							return index
					}
					return 0
				}
				onActivated: page.draft.subtitleFontFamily = currentValue
			}
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Scale text subtitles with the video size")
			checked: page.draft.subtitleScaleWithVideo
			onClicked: page.draft.subtitleScaleWithVideo = checked
			ToolTip.delay: 450
			ToolTip.visible: hovered
			ToolTip.text: qsTr("Treat the selected pixel size as the size for a 1080-high video viewport")
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Text size")
			}
			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: 12
				to: 128
				stepSize: 1
				value: page.draft.subtitleTextSize
				onMoved: page.draft.subtitleTextSize = Math.round(value)
			}
			Label
			{
				Layout.preferredWidth: 56
				text: qsTr("%1 px").arg(page.draft.subtitleTextSize)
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
				text: qsTr("Text color")
			}
			SettingsColorButton
			{
				Layout.preferredWidth: 220
				selectedColor: page.draft.subtitleTextColor
				onClicked:
				{
					textColorDialog.selectedColor =
						page.draft.subtitleTextColor
					textColorDialog.open()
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
				text: qsTr("Background")
			}
			SettingsColorButton
			{
				Layout.preferredWidth: 220
				selectedColor: page.draft.subtitleBackgroundColor
				onClicked:
				{
					backgroundColorDialog.selectedColor =
						page.draft.subtitleBackgroundColor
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
				stepSize: 5
				value: page.draft.subtitleTextOpacity
				onMoved:
					page.draft.subtitleTextOpacity = Math.round(value)
			}
			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(page.draft.subtitleTextOpacity)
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
				to: 100
				stepSize: 5
				value: page.draft.subtitleBackgroundOpacity
				onMoved:
					page.draft.subtitleBackgroundOpacity = Math.round(value)
			}
			Label
			{
				Layout.preferredWidth: 48
				text: qsTr("%1%").arg(
					page.draft.subtitleBackgroundOpacity)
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
				text: qsTr("Background padding")
			}
			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: 0
				to: 24
				stepSize: 1
				value: page.draft.subtitleBackgroundPadding
				onMoved:
					page.draft.subtitleBackgroundPadding = Math.round(value)
			}
			Label
			{
				Layout.preferredWidth: 56
				text: qsTr("%1 px").arg(
					page.draft.subtitleBackgroundPadding)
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
				text: qsTr("Line spacing")
			}
			Slider
			{
				Layout.preferredWidth: 320
				Layout.maximumWidth: 320
				from: -10
				to: 24
				stepSize: 1
				value: page.draft.subtitleLineSpacing
				onMoved:
					page.draft.subtitleLineSpacing = Math.round(value)
			}
			Label
			{
				Layout.preferredWidth: 56
				text: qsTr("%1 px").arg(page.draft.subtitleLineSpacing)
				horizontalAlignment: Text.AlignRight
			}
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Draw a separate background behind each subtitle line")
			checked: page.draft.subtitleSeparateLineBackgrounds
			onClicked:
				page.draft.subtitleSeparateLineBackgrounds = checked
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
