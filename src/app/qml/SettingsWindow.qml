pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window

Window
{
	id: settingsWindow
	required property var controller
	property bool playbackSettingsAvailable: false
	property bool allowClose: false
	property int currentSettingsPage: 0
	signal tunerConfigurationChanged()

	width: 1280
	height: 900
	minimumWidth: 680
	minimumHeight: 460
	visible: false
	title: qsTr("OpenTVViewer Settings")
	color: palette.window
	flags: Qt.Dialog
	modality: Qt.NonModal
	SettingsDraft
	{
		id: settingsDraft
		controller: settingsWindow.controller
		onApplied: tunerConfigurationChanged =>
		{
			if (tunerConfigurationChanged)
			{
				settingsWindow.tunerConfigurationChanged()
			}
		}
	}

	function resetDraft()
	{
		settingsDraft.reset()
	}

	onVisibleChanged:
	{
		if (visible)
		{
			resetDraft()
		}
	}

	onClosing: close =>
	{
		if (settingsDraft.hasPendingChanges && !allowClose)
		{
			close.accepted = false
			pendingSettingsDialog.open()
		}
		else
		{
			resetDraft()
		}
	}

	FileDialog
	{
		id: satelliteFileDialog
		title: qsTr("Import Enigma2 satellites.xml")
		nameFilters:
		[
			qsTr("Enigma2 satellite lists (satellites.xml *.xml)"),
			qsTr("All files (*)")
		]
		onAccepted:
		{
			const preview =
				settingsWindow.controller.previewSatellites(selectedFile)
			if (preview.valid)
			{
				settingsDraft.satelliteImportPath = preview.path
				settingsDraft.satellites = preview.satellites
			}
		}
	}

	DesktopFolderDialog
	{
		id: timeshiftFolderDialog
		title: qsTr("Select timeshift storage folder")
		onAccepted:
		{
			const selectedPath = settingsWindow.controller.localPathFromUrl(
				selectedFolder)
			if (selectedPath.length > 0)
			{
				settingsDraft.timeshiftStoragePath = selectedPath
			}
		}
	}

	DesktopFolderDialog
	{
		id: recordingFolderDialog
		title: qsTr("Select recordings folder")
		onAccepted:
		{
			const selectedPath = settingsWindow.controller.localPathFromUrl(
				selectedFolder)
			if (selectedPath.length > 0)
			{
				settingsDraft.recordingDirectory = selectedPath
			}
		}
	}

	Dialog
	{
		id: pendingSettingsDialog
		anchors.centerIn: parent
		implicitWidth: 440
		modal: true
		title: qsTr("Unapplied Settings")
		closePolicy: Popup.CloseOnEscape

		contentItem: Label
		{
			text: qsTr("Discard the unapplied settings and close the window?")
			wrapMode: Text.WordWrap
		}

		footer: DialogButtonBox
		{
			Button
			{
				text: qsTr("Discard and Close")
				DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
				onClicked:
				{
					settingsWindow.resetDraft()
					settingsWindow.allowClose = true
					pendingSettingsDialog.close()
					settingsWindow.close()
					settingsWindow.allowClose = false
				}
			}

			Button
			{
				text: qsTr("Cancel")
				DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
				onClicked: pendingSettingsDialog.close()
			}
		}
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
				text: qsTr("Settings")
				font.pixelSize: 20
				font.bold: true
			}

			Button
			{
				text: qsTr("Apply")
				enabled: settingsDraft.hasPendingChanges
				onClicked: settingsDraft.apply()
			}

			Button
			{
				text: qsTr("Restore")
				enabled: settingsDraft.hasPendingChanges
				onClicked: settingsWindow.resetDraft()
			}

			Button
			{
				text: qsTr("Close")
				onClicked: settingsWindow.close()
			}
		}

		MenuSeparator
		{
			Layout.fillWidth: true
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			spacing: 0

			Pane
			{
				Layout.preferredWidth: 220
				Layout.fillHeight: true
				padding: 8

				ListView
				{
					id: settingsCategoryList

					anchors.fill: parent
					clip: true
					currentIndex: 0
					model: settingsWindow.playbackSettingsAvailable
						? [
							{
								label: qsTr("Reception"),
								pageIndex: 0,
								topLevel: true
							},
							{
								label: qsTr("Satellite database"),
								pageIndex: 1
							},
							{
								label: qsTr("Metadata"),
								pageIndex: 6
							},
							{
								label: qsTr("Playback"),
								pageIndex: 8,
								topLevel: true
							},
							{
								label: qsTr("Audio preferences"),
								pageIndex: 7
							},
							{
								label: qsTr("Timeshift"),
								pageIndex: 13
							},
							{
								label: qsTr("Recording"),
								pageIndex: 17
							},
							{
								label: qsTr("Subtitles"),
								pageIndex: 11,
								topLevel: true
							},
							{
								label: qsTr("DVB subtitles"),
								pageIndex: 12
							},
							{
								label: qsTr("Subtitle selection"),
								pageIndex: 10
							},
							{
								label: qsTr("Videotext"),
								pageIndex: 9,
								topLevel: true
							},
							{
								label: qsTr("User interface"),
								pageIndex: 4,
								topLevel: true
							},
							{
								label: qsTr("Channel pane"),
								pageIndex: 2
							},
							{
								label: qsTr("On-screen display"),
								pageIndex: 14
							},
							{
								label: qsTr("System"),
								pageIndex: 3,
								topLevel: true
							},
							{
								label: qsTr("Display backend"),
								pageIndex: 16
							},
							{
								label: qsTr("Logging"),
								pageIndex: 5
							},
							{
								label: qsTr("Conditional access"),
								pageIndex: 15,
								topLevel: true
							}
						]
						: [
							{
								label: qsTr("Reception"),
								pageIndex: 0,
								topLevel: true
							},
							{
								label: qsTr("Satellite database"),
								pageIndex: 1
							},
							{
								label: qsTr("User interface"),
								pageIndex: 4,
								topLevel: true
							},
							{
								label: qsTr("System"),
								pageIndex: 3,
								topLevel: true
							},
							{
								label: qsTr("Display backend"),
								pageIndex: 16
							},
							{
								label: qsTr("Logging"),
								pageIndex: 5
							}
						]
					onCurrentIndexChanged:
					{
						const currentPage = model[currentIndex]
						if (currentPage)
						{
							settingsWindow.currentSettingsPage =
								currentPage.pageIndex
						}
					}

					ScrollBar.vertical: DesktopScrollBar
					{
						policy: ScrollBar.AsNeeded
					}

					delegate: ItemDelegate
					{
						id: settingsCategoryDelegate
						required property var modelData
						required property int index

						width: ListView.view.width
						leftPadding: 0
						rightPadding: 0
						topPadding: 7
						bottomPadding: 7
						implicitHeight: Math.max(
							38,
							implicitContentHeight + topPadding + bottomPadding)
						text: modelData.label
						font.bold: modelData.topLevel === true
						highlighted: ListView.isCurrentItem
						onClicked: settingsCategoryList.currentIndex = index

						contentItem: Label
						{
							text: settingsCategoryDelegate.text
							font: settingsCategoryDelegate.font
							color: settingsCategoryDelegate.highlighted
								? settingsCategoryDelegate.palette.highlightedText
								: settingsCategoryDelegate.palette.text
							leftPadding: modelData.topLevel === true ? 8 : 20
							verticalAlignment: Text.AlignVCenter
							elide: Text.ElideRight
							clip: false
						}
					}
				}
			}

			Rectangle
			{
				Layout.preferredWidth: 1
				Layout.fillHeight: true
				color: palette.mid
			}

			StackLayout
			{
				Layout.fillWidth: true
				Layout.fillHeight: true
				currentIndex: settingsWindow.currentSettingsPage

				TunerSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
				}

				SatelliteDatabaseSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
					onImportRequested: satelliteFileDialog.open()
				}

				ChannelPaneSettingsPage
				{
					draft: settingsDraft
				}

				StorageSettingsPage
				{
					controller: settingsWindow.controller
				}

				InterfaceSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
					viewerSettingsAvailable:
						settingsWindow.playbackSettingsAvailable
				}

				LoggingSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
				}

				MetadataSettingsPage
				{
					draft: settingsDraft
				}

				AudioPreferencesSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
				}

				PlaybackSettingsPage
				{
					draft: settingsDraft
				}

				VideotextSettingsPage
				{
					draft: settingsDraft
				}

				SubtitleSelectionSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
				}

				SubtitleSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
				}

				DvbSubtitleSettingsPage
				{
					draft: settingsDraft
				}

				TimeshiftSettingsPage
				{
					draft: settingsDraft
					systemMemorySizeMiB:
						settingsWindow.controller.systemMemorySizeMiB
					onBrowseRequested: timeshiftFolderDialog.open()
				}

				ProgrammeOverlaySettingsPage
				{
					draft: settingsDraft
				}

				ConditionalAccessSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
				}

				DisplayBackendSettingsPage
				{
					controller: settingsWindow.controller
					draft: settingsDraft
				}

				RecordingSettingsPage
				{
					draft: settingsDraft
					onBrowseRequested: recordingFolderDialog.open()
				}
			}
		}
	}
}
