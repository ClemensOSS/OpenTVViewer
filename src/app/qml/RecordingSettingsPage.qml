import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var draft
	signal browseRequested()

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Recording")
			font.pixelSize: 18
			font.bold: true
		}

		ColumnLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Label
			{
				text: qsTr("Recordings folder")
			}

			RowLayout
			{
				Layout.fillWidth: true

				TextField
				{
					Layout.fillWidth: true
					text: page.draft.recordingDirectory
					selectByMouse: true
					onTextEdited:
					{
						page.draft.recordingDirectory = text
					}
				}

				Button
				{
					text: qsTr("Browse…")
					onClicked: page.browseRequested()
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
				text: qsTr("File format")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 360
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("MPEG transport stream (.ts)"), value: "ts" },
					{ label: qsTr("Matroska (.mkv)"), value: "mkv" }
				]
				currentIndex: page.draft.recordingFormat === "mkv" ? 1 : 0
				onActivated: page.draft.recordingFormat = currentValue
			}
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Write a metadata file next to each recording")
			checked: page.draft.recordingWriteMetadata
			onClicked: page.draft.recordingWriteMetadata = checked
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Recordings and saved timeshift ranges contain the selected service without re-encoding. MPEG-TS keeps every stream, including DVB subtitles and teletext, and plays here with subtitles. Matroska suits other players and editors but leaves out streams it cannot store, such as teletext and LATM AAC audio, and plays here without DVB subtitles. The metadata file (.json) stores the channel, the programme and the recording time.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Recording stops when the channel changes or OpenTVViewer exits.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
