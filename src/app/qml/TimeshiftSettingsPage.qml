import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var draft
	required property int systemMemorySizeMiB
	signal browseRequested()

	function estimatedDuration(mebibytes, megabitsPerSecond)
	{
		const minutes = Math.max(
			1,
			Math.round(
				mebibytes * 8 * 1024 * 1024
					/ (megabitsPerSecond * 1000000 * 60)))
		const hours = Math.floor(minutes / 60)
		const remainingMinutes = minutes % 60
		if (hours === 0)
		{
			return qsTr("%1 min").arg(minutes)
		}
		if (remainingMinutes === 0)
		{
			return qsTr("%1 h").arg(hours)
		}
		return qsTr("%1 h %2 min").arg(hours).arg(remainingMinutes)
	}

	function videoLengthEstimate(mebibytes)
	{
		return qsTr("Approximate video length: HD %1 at 8 Mbit/s · UHD %2 at 25 Mbit/s")
			.arg(estimatedDuration(mebibytes, 8))
			.arg(estimatedDuration(mebibytes, 25))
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
			text: qsTr("Timeshift")
			font.pixelSize: 18
			font.bold: true
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Enable timeshift")
			checked: page.draft.timeshiftEnabled
			onClicked: page.draft.timeshiftEnabled = checked
		}

		SettingsComboBox
		{
			Layout.preferredWidth: 360
			Layout.minimumWidth: 300
			Layout.leftMargin: 16
			enabled: page.draft.timeshiftEnabled
			textRole: "label"
			valueRole: "value"
			model:
			[
				{ label: qsTr("System memory (RAM)"), value: "memory" },
				{ label: qsTr("Files on disk"), value: "file" }
			]
			currentIndex: page.draft.timeshiftStorageMode === "file" ? 1 : 0
			onActivated: page.draft.timeshiftStorageMode = currentValue
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.draft.timeshiftStorageMode === "memory"
			enabled: page.draft.timeshiftEnabled

			Label
			{
				Layout.fillWidth: true
				text: qsTr("Keep at least this much system memory free")
			}

			SpinBox
			{
				from: 256
				to: Math.max(256, page.systemMemorySizeMiB - 256)
				stepSize: 256
				editable: true
				value: page.draft.timeshiftMemoryReserveMiB
				onValueModified:
				{
					page.draft.timeshiftMemoryReserveMiB = value
					page.draft.timeshiftMaximumMemorySizeMiB = Math.min(
						page.draft.timeshiftMaximumMemorySizeMiB,
						page.systemMemorySizeMiB - value)
				}
			}

			Label
			{
				text: qsTr("MiB")
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.draft.timeshiftStorageMode === "memory"
			enabled: page.draft.timeshiftEnabled

			Label
			{
				Layout.fillWidth: true
				text: qsTr("Maximum cache size")
			}

			SpinBox
			{
				from: 256
				to: Math.max(
					256,
					page.systemMemorySizeMiB
						- page.draft.timeshiftMemoryReserveMiB)
				stepSize: 256
				editable: true
				value: page.draft.timeshiftMaximumMemorySizeMiB
				onValueModified:
				{
					page.draft.timeshiftMaximumMemorySizeMiB = value
				}
			}

			Label
			{
				text: qsTr("MiB")
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.draft.timeshiftStorageMode === "memory"
			enabled: page.draft.timeshiftEnabled
			text: page.videoLengthEstimate(
				page.draft.timeshiftMaximumMemorySizeMiB)
			wrapMode: Text.WordWrap
			opacity: 0.7
		}

		ColumnLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.draft.timeshiftStorageMode === "file"
			enabled: page.draft.timeshiftEnabled

			Label
			{
				text: qsTr("Cache folder")
			}

			RowLayout
			{
				Layout.fillWidth: true

				TextField
				{
					Layout.fillWidth: true
					text: page.draft.timeshiftStoragePath
					selectByMouse: true
					onTextEdited:
					{
						page.draft.timeshiftStoragePath = text
					}
				}

				Button
				{
					text: qsTr("Browse…")
					onClicked: page.browseRequested()
				}
			}

			RowLayout
			{
				Layout.fillWidth: true

				Label
				{
					Layout.fillWidth: true
					text: qsTr("Maximum cache size")
				}

				SpinBox
				{
					from: 256
					to: 1048576
					stepSize: 256
					editable: true
					value: page.draft.timeshiftMaximumFileSizeMiB
					onValueModified:
					{
						page.draft.timeshiftMaximumFileSizeMiB = value
					}
				}

				Label
				{
					text: qsTr("MiB")
				}
			}

			RowLayout
			{
				Layout.fillWidth: true

				Label
				{
					Layout.fillWidth: true
					text: qsTr("Keep at least this much disk space free")
				}

				SpinBox
				{
					from: 256
					to: 1048576
					stepSize: 256
					editable: true
					value: page.draft.timeshiftDiskReserveMiB
					onValueModified:
					{
						page.draft.timeshiftDiskReserveMiB = value
					}
				}

				Label
				{
					text: qsTr("MiB")
				}
			}

			Label
			{
				Layout.fillWidth: true
				text: page.videoLengthEstimate(
					page.draft.timeshiftMaximumFileSizeMiB)
				wrapMode: Text.WordWrap
				opacity: 0.7
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("The cache belongs only to the current channel and is removed when the channel changes or playback stops. Both storage modes obey the configured maximum size and free-space reserve.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
