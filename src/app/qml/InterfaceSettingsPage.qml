import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft
	property bool viewerSettingsAvailable: false
	readonly property var menuSections:
	[
		{ value: "file", label: qsTr("File") },
		{ value: "favourites", label: qsTr("Favourites") },
		{ value: "view", label: qsTr("View") },
		{ value: "settings", label: qsTr("Settings") },
		{ value: "playback", label: qsTr("Playback") },
		{ value: "help", label: qsTr("Help") }
	]
	readonly property var previewPalette: controller.uiPaletteFor(
		draft.uiColorScheme,
		draft.uiAccentColor,
		draft.uiSeparatorStyle)
	readonly property var accentValues:
	[
		"system",
		"#3584e4",
		"#2e9b58",
		"#e07a1f",
		"#8f5bd7",
		"#d74747"
	]

	function accentIndex()
	{
		const index = accentValues.indexOf(draft.uiAccentColor)
		return index >= 0 ? index : 6
	}

	function valueIndex(model, value)
	{
		for (let index = 0; index < model.length; ++index)
		{
			if (model[index].value === value)
			{
				return index
			}
		}
		return 0
	}

	function sectionEnabled(sections, section)
	{
		return sections.indexOf(section) >= 0
	}

	function setSectionEnabled(propertyName, section, enabled)
	{
		const currentSections = page.draft[propertyName]
		const selectedSections = []
		for (const entry of page.menuSections)
		{
			if (entry.value === section
				? enabled
				: currentSections.indexOf(entry.value) >= 0)
			{
				selectedSections.push(entry.value)
			}
		}
		page.draft[propertyName] = selectedSections
	}

	ColorDialog
	{
		id: accentDialog
		title: qsTr("Select interface accent color")
		selectedColor: page.draft.uiAccentColor === "system"
			? "#3584e4"
			: page.draft.uiAccentColor
		onAccepted:
			page.draft.uiAccentColor = selectedColor.toString().substring(0, 7)
	}

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Language")
			font.pixelSize: 18
			font.bold: true
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 12

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Interface language")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 220
				textRole: "label"
				valueRole: "value"
				model: page.controller.uiLanguages
				currentIndex: page.valueIndex(
					model,
					page.draft.uiLanguage)
				onActivated: page.draft.uiLanguage = currentValue
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Appearance")
			font.pixelSize: 18
			font.bold: true
		}

		GridLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			columns: 2
			columnSpacing: 12
			rowSpacing: 8

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Color scheme")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 220
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("System"), value: "system" },
					{ label: qsTr("Light"), value: "light" },
					{ label: qsTr("Dark"), value: "dark" },
					{ label: qsTr("OLED Black"), value: "oled" }
				]
				currentIndex: page.draft.uiColorScheme === "light"
					? 1
					: page.draft.uiColorScheme === "dark"
						? 2
						: page.draft.uiColorScheme === "oled" ? 3 : 0
				onActivated: page.draft.uiColorScheme = currentValue
			}

			Label
			{
				text: qsTr("Accent")
			}

			RowLayout
			{
				spacing: 8

				SettingsComboBox
				{
					Layout.preferredWidth: 140
					textRole: "label"
					valueRole: "value"
					model:
					[
						{ label: qsTr("System"), value: "system" },
						{ label: qsTr("Blue"), value: "#3584e4" },
						{ label: qsTr("Green"), value: "#2e9b58" },
						{ label: qsTr("Orange"), value: "#e07a1f" },
						{ label: qsTr("Purple"), value: "#8f5bd7" },
						{ label: qsTr("Red"), value: "#d74747" },
						{ label: qsTr("Custom…"), value: "custom" }
					]
					currentIndex: page.accentIndex()
					onActivated:
					{
						if (currentValue === "custom")
						{
							accentDialog.open()
						}
						else
						{
							page.draft.uiAccentColor = currentValue
						}
					}
				}

				SettingsColorButton
				{
					Layout.preferredWidth: 120
					visible: page.draft.uiAccentColor !== "system"
					selectedColor: page.draft.uiAccentColor === "system"
						? "#3584e4"
						: page.draft.uiAccentColor
					onClicked: accentDialog.open()
				}
			}

			Label
			{
				text: qsTr("UI density")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 220
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("Compact"), value: "compact" },
					{ label: qsTr("Standard"), value: "standard" }
				]
				currentIndex: page.draft.uiDensity === "standard" ? 1 : 0
				onActivated: page.draft.uiDensity = currentValue
			}

			Label
			{
				text: qsTr("Table rows")
			}

			CheckBox
			{
				text: qsTr("Use alternating row colors")
				checked: page.draft.uiAlternatingRows
				onToggled: page.draft.uiAlternatingRows = checked
			}

			Label
			{
				text: qsTr("Separators")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 220
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("None"), value: "none" },
					{ label: qsTr("Subtle"), value: "subtle" },
					{ label: qsTr("Strong"), value: "strong" }
				]
				currentIndex: page.draft.uiSeparatorStyle === "none"
					? 0
					: page.draft.uiSeparatorStyle === "strong" ? 2 : 1
				onActivated: page.draft.uiSeparatorStyle = currentValue
			}
		}

		Rectangle
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.preferredHeight: 138
			color: page.previewPalette.window
			border.width: page.draft.uiSeparatorStyle === "none" ? 0 : 1
			border.color: page.previewPalette.mid
			radius: 4

			ColumnLayout
			{
				anchors.fill: parent
				anchors.margins: 10
				spacing: 0

				Label
				{
					Layout.fillWidth: true
					Layout.preferredHeight: 30
					text: qsTr("  Appearance preview")
					color: page.previewPalette.windowText
					font.bold: true
					verticalAlignment: Text.AlignVCenter
				}

				Repeater
				{
					model:
					[
						qsTr("News HD"),
						qsTr("Cinema"),
						qsTr("Documentary")
					]

					Rectangle
					{
						required property string modelData
						required property int index
						Layout.fillWidth: true
						Layout.preferredHeight:
							page.draft.uiDensity === "standard" ? 30 : 26
						color: index === 1
							? page.previewPalette.highlight
							: page.draft.uiAlternatingRows && index % 2
								? page.previewPalette.alternateBase
								: page.previewPalette.base
						border.width: page.draft.uiSeparatorStyle === "none" ? 0 : 1
						border.color: page.previewPalette.mid

						Label
						{
							anchors.fill: parent
							leftPadding: 8
							text: parent.modelData
							color: parent.index === 1
								? page.previewPalette.highlightedText
								: page.previewPalette.text
							verticalAlignment: Text.AlignVCenter
						}
					}
				}
			}
		}

		Button
		{
			Layout.leftMargin: 16
			text: qsTr("Use Appearance Defaults")
			onClicked:
			{
				page.draft.uiColorScheme = "system"
				page.draft.uiAccentColor = "system"
				page.draft.uiDensity = "compact"
				page.draft.uiAlternatingRows = true
				page.draft.uiSeparatorStyle = "subtle"
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.topMargin: 8
			visible: page.viewerSettingsAvailable
			text: qsTr("Viewer menus")
			font.pixelSize: 18
			font.bold: true
		}

		GridLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.viewerSettingsAvailable
			columns: 3
			columnSpacing: 12
			rowSpacing: 4

			Label
			{
				Layout.preferredWidth: 150
				text: qsTr("Menu")
				font.bold: true
			}

			Label
			{
				Layout.preferredWidth: 130
				text: qsTr("Top menu")
				font.bold: true
			}

			CheckBox
			{
				id: contextMenuEnabledCheckBox
				text: qsTr("Right-click menu")
				font.bold: true
				checked: page.draft.viewerContextMenuEnabled
				onClicked:
					page.draft.viewerContextMenuEnabled = checked
			}

			Repeater
			{
				model: page.menuSections

				RowLayout
				{
					required property var modelData
					Layout.columnSpan: 3
					Layout.fillWidth: true
					spacing: 12

					Label
					{
						Layout.preferredWidth: 150
						text: parent.modelData.label
					}

					CheckBox
					{
						Layout.preferredWidth: 130
						text: qsTr("Show")
						checked: page.sectionEnabled(
							page.draft.viewerTopMenuSections,
							parent.modelData.value)
						onClicked: page.setSectionEnabled(
							"viewerTopMenuSections",
							parent.modelData.value,
							checked)
					}

					CheckBox
					{
						text: qsTr("Show")
						enabled: contextMenuEnabledCheckBox.checked
						checked: page.sectionEnabled(
							page.draft.viewerContextMenuSections,
							parent.modelData.value)
						onClicked: page.setSectionEnabled(
							"viewerContextMenuSections",
							parent.modelData.value,
							checked)
					}
				}
			}
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
