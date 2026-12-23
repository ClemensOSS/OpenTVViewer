import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Logging")
			font.pixelSize: 18
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Choose the minimum severity for each category. The selectors show the built-in levels until you override them. Apply updates the running application immediately and saves the levels for future launches; command-line options take precedence. Logs are always appended to the file below.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Also write logs to the terminal")
			checked: page.draft.terminalLoggingEnabled
			onClicked: page.draft.terminalLoggingEnabled = checked
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 8

			Label
			{
				text: qsTr("Log file")
			}

			TextField
			{
				Layout.fillWidth: true
				text: page.controller.logFilePath
				readOnly: true
				selectByMouse: true
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				Layout.fillWidth: true
				text: qsTr("Categories")
				font.bold: true
			}

			Button
			{
				text: qsTr("Restore defaults")
				enabled: Object.keys(page.draft.loggingLevels).length > 0
				ToolTip.visible: hovered
				ToolTip.text: qsTr("Reset every category to its built-in level")
				onClicked: page.draft.loggingLevels = ({})
			}
		}

		Repeater
		{
			model: page.controller.loggingCategories

			delegate: RowLayout
			{
				id: loggingCategoryRow
				required property var modelData

				Layout.fillWidth: true
				Layout.leftMargin: 16
				Layout.rightMargin: 16
				spacing: 8

				Label
				{
					Layout.preferredWidth: 155
					text: loggingCategoryRow.modelData.alias
					font.bold: true
					elide: Text.ElideRight
				}

				Label
				{
					Layout.fillWidth: true
					text: loggingCategoryRow.modelData.description
					elide: Text.ElideRight
					opacity: 0.7
				}

				SettingsComboBox
				{
					Layout.preferredWidth: 130
					textRole: "label"
					valueRole: "value"
					model:
					[
						{ label: qsTr("Debug"), value: "debug" },
						{ label: qsTr("Info"), value: "info" },
						{ label: qsTr("Warning"), value: "warning" },
						{ label: qsTr("Critical"), value: "critical" },
						{ label: qsTr("Off"), value: "off" }
					]
					currentIndex:
					{
						const configuredLevel = page.draft.loggingLevels[
							loggingCategoryRow.modelData.alias]
							|| loggingCategoryRow.modelData.defaultLevel
						return [
							"debug",
							"info",
							"warning",
							"critical",
							"off"
						].indexOf(configuredLevel)
					}
					onActivated:
					{
						page.draft.stageLoggingLevel(
							loggingCategoryRow.modelData.alias,
							currentValue,
							loggingCategoryRow.modelData.defaultLevel)
					}
				}
			}
		}

		Item
		{
			Layout.preferredHeight: 6
		}
	}
}
