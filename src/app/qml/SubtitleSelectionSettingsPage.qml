pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft
	readonly property var visibleChoices:
		controller.savedSubtitleChoices.filter(
			choice => draft.removedSubtitleChoiceIds.indexOf(
				choice.channelId) < 0)

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Subtitle selection")
			font.pixelSize: 18
			font.bold: true
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.preferredWidth: 170
				text: qsTr("Default selection")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 260
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("Off"), value: "off" },
					{ label: qsTr("Prefer DVB"), value: "preferDvb" },
					{ label: qsTr("Prefer teletext"), value: "preferTeletext" }
				]
				currentIndex:
				{
					for (let index = 0; index < model.length; ++index)
					{
						if (model[index].value
							=== page.draft.subtitleDefaultMode)
						{
							return index
						}
					}
					return 0
				}
				onActivated:
					page.draft.subtitleDefaultMode = currentValue
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 202
			Layout.rightMargin: 16
			text: qsTr("The preferred format falls back to the other subtitle format when necessary.")
			wrapMode: Text.WordWrap
			opacity: 0.7
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Remember manual subtitle choices per channel")
			checked: page.draft.rememberSubtitleChoices
			onClicked: page.draft.rememberSubtitleChoices = checked
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 48
			Layout.rightMargin: 16
			text: qsTr("When disabled, saved choices are retained but ignored and new manual choices last only for the current session.")
			wrapMode: Text.WordWrap
			opacity: 0.7
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.topMargin: 8

			Label
			{
				Layout.fillWidth: true
				text: qsTr("Saved channel choices (%1)").arg(
					page.visibleChoices.length)
				font.bold: true
			}

			Button
			{
				text: qsTr("Clear all")
				enabled: page.visibleChoices.length > 0
				onClicked: page.draft.stageClearSubtitleChoices()
				ToolTip.delay: 450
				ToolTip.visible: hovered
				ToolTip.text: qsTr("Stage all saved subtitle choices for deletion")
			}
		}

		Rectangle
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.preferredHeight: Math.min(
				260,
				Math.max(36, savedChoiceList.contentHeight))
			color: page.palette.base
			border.color: page.palette.mid
			radius: 3
			clip: true

			Label
			{
				anchors.centerIn: parent
				visible: savedChoiceList.count === 0
				text: qsTr("No saved channel choices")
				opacity: 0.65
			}

			ListView
			{
				id: savedChoiceList
				anchors.fill: parent
				model: page.visibleChoices
				clip: true

				ScrollBar.vertical: DesktopScrollBar {}

				delegate: Item
				{
					id: savedChoiceDelegate
					required property var modelData
					width: ListView.view.width
					height: 34

					RowLayout
					{
						anchors.fill: parent
						anchors.leftMargin: 10
						anchors.rightMargin: 8
						spacing: 8

						Label
						{
							Layout.preferredWidth: Math.min(
								220,
								savedChoiceList.width * 0.42)
							text: savedChoiceDelegate.modelData.channelName
							elide: Text.ElideRight
							font.bold: true
						}

						Label
						{
							Layout.fillWidth: true
							text: savedChoiceDelegate.modelData.selection
							elide: Text.ElideRight
							opacity: 0.72
							font.pixelSize: 11
						}

						Button
						{
							Layout.preferredWidth: 26
							Layout.preferredHeight: 24
							text: "×"
							onClicked:
								page.draft.stageRemoveSubtitleChoice(
									savedChoiceDelegate.modelData.channelId)
							ToolTip.delay: 450
							ToolTip.visible: hovered
							ToolTip.text: qsTr("Remove saved choice")
						}
					}

					Rectangle
					{
						anchors.left: parent.left
						anchors.right: parent.right
						anchors.bottom: parent.bottom
						height: 1
						color: page.palette.mid
					}
				}
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.draft.removedSubtitleChoiceIds.length > 0
			text: qsTr("Removed choices will be deleted when Apply is pressed.")
			opacity: 0.7
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
