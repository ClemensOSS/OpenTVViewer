pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window

Window
{
	id: channelWindow
	required property var controller
	property bool allowClose: false
	property string channelListPiconSetDraft: "primary"
	property string programmeOverlayPiconSetDraft: "primary"
	readonly property bool piconUsagePending:
		channelListPiconSetDraft !== controller.channelListPiconSet
		|| programmeOverlayPiconSetDraft !== controller.programmeOverlayPiconSet
	readonly property bool hasPendingChanges:
		controller.channelListHasPendingChanges || piconUsagePending

	width: 1380
	height: 620
	minimumWidth: 920
	minimumHeight: 420
	visible: false
	title: qsTr("Channel Editor")
	color: palette.window
	flags: Qt.Window
		| (controller.viewerAlwaysOnTop
			&& controller.viewerAlwaysOnTopSupported
			? Qt.WindowStaysOnTopHint
			: 0)
	modality: Qt.NonModal

	onVisibleChanged:
	{
		if (visible)
		{
			controller.beginChannelListEdit()
			resetPiconUsageDraft()
		}
	}

	onClosing: close =>
	{
		if (controller.piconImportActive)
		{
			close.accepted = false
		}
		else if (hasPendingChanges && !allowClose)
		{
			close.accepted = false
			pendingChangesDialog.open()
		}
		else
		{
			controller.discardChannelListChanges()
		}
	}

	function deleteSelectedChannel()
	{
		const selectedRow = channelList.currentIndex
		if (selectedRow < 0)
		{
			return
		}
		if (controller.deleteChannel(selectedRow))
		{
			channelList.currentIndex = Math.min(
				selectedRow,
				channelList.count - 1)
		}
	}

	function resetPiconUsageDraft()
	{
		channelListPiconSetDraft = controller.channelListPiconSet
		programmeOverlayPiconSetDraft = controller.programmeOverlayPiconSet
	}

	function applyChanges()
	{
		if (piconUsagePending
			&& !controller.applyPiconDisplaySettings(
				channelListPiconSetDraft,
				programmeOverlayPiconSetDraft))
		{
			return
		}
		controller.applyChannelListChanges()
	}

	function restoreChanges()
	{
		controller.restoreChannelListChanges()
		resetPiconUsageDraft()
		channelList.currentIndex = -1
	}

	DesktopFolderDialog
	{
		id: piconFolderDialog
		property string piconSet: "primary"
		title: piconSet === "primary"
			? qsTr("Import primary Enigma2 SRP/SNP picon folder")
			: qsTr("Import secondary Enigma2 SRP/SNP picon folder")
		onAccepted:
		{
			channelWindow.controller.importPiconFolder(
				piconSet,
				selectedFolder)
		}
	}

	FileDialog
	{
		id: piconFileDialog
		property string piconSet: "primary"
		title: piconSet === "primary"
			? qsTr("Assign primary channel picon")
			: qsTr("Assign secondary channel picon")
		nameFilters:
		[
			qsTr("Images (*.png *.jpg *.jpeg *.webp *.bmp)"),
			qsTr("All files (*)")
		]
		onAccepted:
		{
			if (channelList.currentIndex >= 0)
			{
				channelWindow.controller.setChannelPicon(
					piconSet,
					channelList.currentIndex,
					selectedFile)
			}
		}
	}

	Dialog
	{
		id: pendingChangesDialog
		anchors.centerIn: parent
		implicitWidth: 460
		modal: true
		title: qsTr("Unapplied Channel Changes")
		closePolicy: Popup.CloseOnEscape

		contentItem: Label
		{
			text: qsTr("Discard the unapplied channel and picon changes and close the window?")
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
					channelWindow.controller.discardChannelListChanges()
					channelWindow.resetPiconUsageDraft()
					channelWindow.allowClose = true
					pendingChangesDialog.close()
					channelWindow.close()
					channelWindow.allowClose = false
				}
			}

			Button
			{
				text: qsTr("Cancel")
				DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
				onClicked: pendingChangesDialog.close()
			}
		}
	}

	component SortHeader: AbstractButton
	{
		id: sortHeader
		required property string sortColumn
		property real columnWidth: -1
		readonly property string activeColumn:
			channelWindow.controller.channelListModel.sortColumn
		readonly property bool ascending:
			channelWindow.controller.channelListModel.sortAscending

		Layout.preferredWidth: columnWidth
		Layout.fillWidth: columnWidth < 0
		Layout.fillHeight: true
		leftPadding: 6
		rightPadding: 6
		hoverEnabled: true
		onClicked:
		{
			channelList.currentIndex = -1
			channelWindow.controller.channelListModel.sortByColumn(sortColumn)
		}

		background: Rectangle
		{
			color: sortHeader.hovered ? sortHeader.palette.midlight : "transparent"
		}

		contentItem: RowLayout
		{
			spacing: 4

			CheckBox
			{
				Layout.preferredWidth: 20
				checked: channelWindow.controller.channelListModel
					.filterColumns.indexOf(sortHeader.sortColumn) >= 0
				onClicked:
				{
					channelList.currentIndex = -1
					channelWindow.controller.channelListModel.setFilterColumnEnabled(
						sortHeader.sortColumn,
						checked)
				}
			}

			Label
			{
				Layout.fillWidth: true
				text: sortHeader.text
				elide: Text.ElideRight
				font.bold: sortHeader.activeColumn === sortHeader.sortColumn
			}

			Label
			{
				visible: sortHeader.activeColumn === sortHeader.sortColumn
				text: sortHeader.ascending ? "▲" : "▼"
				font.pixelSize: 10
			}
		}
	}

	component VerticalDivider: Rectangle
	{
		Layout.preferredWidth: UiMetrics.dividerWidth
		Layout.fillHeight: true
		color: channelWindow.palette.mid
	}

	component FolderIcon: Canvas
	{
		id: folderIcon
		property color iconColor: channelWindow.palette.buttonText

		implicitWidth: 18
		implicitHeight: 18
		onIconColorChanged: requestPaint()
		onWidthChanged: requestPaint()
		onHeightChanged: requestPaint()
		onPaint:
		{
			const context = getContext("2d")
			context.clearRect(0, 0, width, height)
			const left = (width - 16) / 2
			const top = (height - 14) / 2
			context.beginPath()
			context.moveTo(left + 1, top + 4)
			context.lineTo(left + 1, top + 2)
			context.lineTo(left + 7, top + 2)
			context.lineTo(left + 9, top + 4)
			context.lineTo(left + 15, top + 4)
			context.lineTo(left + 15, top + 12)
			context.lineTo(left + 1, top + 12)
			context.closePath()
			context.lineWidth = 1.5
			context.lineJoin = "round"
			context.strokeStyle = iconColor
			context.stroke()
		}
	}

	component FilterIcon: Canvas
	{
		id: filterIcon
		property color iconColor: channelWindow.palette.text

		implicitWidth: 18
		implicitHeight: 18
		onIconColorChanged: requestPaint()
		onWidthChanged: requestPaint()
		onHeightChanged: requestPaint()
		onPaint:
		{
			const context = getContext("2d")
			context.clearRect(0, 0, width, height)
			const left = (width - 16) / 2
			const top = (height - 16) / 2
			context.beginPath()
			context.moveTo(left + 1, top + 3)
			context.lineTo(left + 15, top + 3)
			context.lineTo(left + 10, top + 9)
			context.lineTo(left + 10, top + 14)
			context.lineTo(left + 7, top + 12)
			context.lineTo(left + 7, top + 9)
			context.closePath()
			context.lineWidth = 1.5
			context.lineJoin = "round"
			context.strokeStyle = iconColor
			context.stroke()
		}
	}

	component ClearPiconsButton: ToolButton
	{
		required property string piconSet
		required property bool hasPicons

		text: qsTr("Clear")
		enabled: hasPicons && !channelWindow.controller.piconImportActive
		Accessible.name: piconSet === "primary"
			? qsTr("Clear primary picons")
			: qsTr("Clear secondary picons")
		ToolTip.visible: hovered
		ToolTip.text: qsTr("Apply removes all picons and manual assignments in this set.")
		onClicked: channelWindow.controller.clearPiconSet(piconSet)
	}

	component PiconPreviewButton: ToolButton
	{
		id: previewButton
		required property string piconSet
		required property string channelName
		required property url previewSource
		required property color foregroundColor
		required property int row

		Layout.preferredWidth: 72
		Layout.fillHeight: true
		z: 2
		Accessible.name: qsTr("Assign a %1 picon to %2")
			.arg(piconSet === "primary" ? qsTr("primary") : qsTr("secondary"))
			.arg(channelName)
		onClicked:
		{
			channelList.currentIndex = row
			piconFileDialog.piconSet = piconSet
			piconFileDialog.open()
		}
		contentItem: Item
		{
			Image
			{
				anchors.fill: parent
				anchors.margins: 2
				source: previewButton.previewSource
				sourceSize.width: 68
				sourceSize.height: Math.max(1, UiMetrics.listRowHeight - 4)
				fillMode: Image.PreserveAspectFit
				asynchronous: true
				cache: false
				visible: source.toString().length > 0
			}

			Label
			{
				anchors.centerIn: parent
				visible: previewButton.previewSource.toString().length === 0
				text: "+"
				color: previewButton.foregroundColor
				opacity: previewButton.hovered ? 1 : 0.45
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
			Layout.margins: UiMetrics.contentMargin

			Label
			{
				Layout.fillWidth: true
				text: qsTr("Channel Editor")
				font.pixelSize: 20
				font.bold: true
			}

			Label
			{
				text: qsTr("%1 channels").arg(
					channelWindow.controller.channelListModel.count)
				opacity: 0.7
			}

			BusyIndicator
			{
				Layout.preferredWidth: 24
				Layout.preferredHeight: 24
				visible: channelWindow.controller.piconImportActive
				running: visible
			}

			Label
			{
				visible: channelWindow.controller.piconImportActive
				text: qsTr("Processing picons…")
			}

			Button
			{
				id: piconsButton
				text: checked ? qsTr("Picons ▲") : qsTr("Picons ▼")
				checkable: true
				enabled: !channelWindow.controller.piconImportActive
				ToolTip.visible: hovered
				ToolTip.text: checked
					? qsTr("Hide picon imports")
					: qsTr("Show picon imports")
			}

			Button
			{
				text: qsTr("Apply")
				enabled: !channelWindow.controller.piconImportActive
					&& channelWindow.hasPendingChanges
				onClicked: channelWindow.applyChanges()
			}

			Button
			{
				text: qsTr("Restore")
				enabled: channelWindow.hasPendingChanges
					&& !channelWindow.controller.piconImportActive
				onClicked: channelWindow.restoreChanges()
			}

			Button
			{
				text: qsTr("Delete")
				enabled: channelList.currentIndex >= 0
					&& !channelWindow.controller.piconImportActive
				onClicked: channelWindow.deleteSelectedChannel()
			}

			Button
			{
				text: qsTr("Close")
				enabled: !channelWindow.controller.piconImportActive
				onClicked: channelWindow.close()
			}
		}

		MenuSeparator
		{
			Layout.fillWidth: true
		}

		Pane
		{
			Layout.fillWidth: true
			Layout.leftMargin: 12
			Layout.rightMargin: 12
			Layout.topMargin: 8
			visible: piconsButton.checked
			padding: 10

			background: Rectangle
			{
				color: channelWindow.palette.alternateBase
				border.color: channelWindow.palette.mid
				radius: 3
			}

			contentItem: RowLayout
			{
				spacing: 16

				ColumnLayout
				{
					Layout.fillWidth: true
					spacing: 4

					RowLayout
					{
						Layout.fillWidth: true
						spacing: 8

						ToolButton
						{
							id: primaryImportButton
							enabled: !channelWindow.controller.piconImportActive
							Accessible.name: qsTr("Import primary picon folder")
							onClicked:
							{
								piconFolderDialog.piconSet = "primary"
								piconFolderDialog.open()
							}
							ToolTip.visible: hovered
							ToolTip.text: qsTr("Import primary picon folder…")

							contentItem: FolderIcon
							{
								iconColor: primaryImportButton.palette.buttonText
							}
						}

						Label
						{
							Layout.preferredWidth: 80
							text: qsTr("Primary")
							font.bold: true
						}

						Label
						{
							Layout.fillWidth: true
							text: qsTr("%1 present, %2 assigned")
								.arg(channelWindow.controller.primaryPiconCount)
								.arg(channelWindow.controller.primaryAssignedPiconCount)
							opacity: 0.75
						}

						ClearPiconsButton
						{
							piconSet: "primary"
							hasPicons: channelWindow.controller.primaryPiconCount > 0
								|| channelWindow.controller.primaryAssignedPiconCount > 0
						}
					}

					RowLayout
					{
						Layout.fillWidth: true
						spacing: 8

						ToolButton
						{
							id: secondaryImportButton
							enabled: !channelWindow.controller.piconImportActive
							Accessible.name: qsTr("Import secondary picon folder")
							onClicked:
							{
								piconFolderDialog.piconSet = "secondary"
								piconFolderDialog.open()
							}
							ToolTip.visible: hovered
							ToolTip.text: qsTr("Import secondary picon folder…")

							contentItem: FolderIcon
							{
								iconColor: secondaryImportButton.palette.buttonText
							}
						}

						Label
						{
							Layout.preferredWidth: 80
							text: qsTr("Secondary")
							font.bold: true
						}

						Label
						{
							Layout.fillWidth: true
							text: qsTr("%1 present, %2 assigned")
								.arg(channelWindow.controller.secondaryPiconCount)
								.arg(channelWindow.controller.secondaryAssignedPiconCount)
							opacity: 0.75
						}

						ClearPiconsButton
						{
							piconSet: "secondary"
							hasPicons: channelWindow.controller.secondaryPiconCount > 0
								|| channelWindow.controller.secondaryAssignedPiconCount > 0
						}
					}
				}

				Rectangle
				{
					Layout.preferredWidth: UiMetrics.dividerWidth
					Layout.fillHeight: true
					color: channelWindow.palette.mid
				}

				ColumnLayout
				{
					Layout.preferredWidth: 270
					spacing: 4

					RowLayout
					{
						Layout.fillWidth: true
						spacing: 8

						Label
						{
							Layout.preferredWidth: 100
							text: qsTr("Channel list")
						}

						ComboBox
						{
							Layout.preferredWidth: 150
							textRole: "label"
							valueRole: "value"
							model:
							[
								{ label: qsTr("Primary"), value: "primary" },
								{ label: qsTr("Secondary"), value: "secondary" },
								{ label: qsTr("Off"), value: "none" }
							]
							currentIndex:
								channelWindow.channelListPiconSetDraft
									=== "secondary"
									? 1
									: channelWindow.channelListPiconSetDraft
										=== "none"
										? 2
										: 0
							onActivated:
								channelWindow.channelListPiconSetDraft = currentValue
						}
					}

					RowLayout
					{
						Layout.fillWidth: true
						spacing: 8

						Label
						{
							Layout.preferredWidth: 100
							text: qsTr("OSD")
						}

						ComboBox
						{
							Layout.preferredWidth: 150
							textRole: "label"
							valueRole: "value"
							model:
							[
								{ label: qsTr("Primary"), value: "primary" },
								{ label: qsTr("Secondary"), value: "secondary" },
								{ label: qsTr("Off"), value: "none" }
							]
							currentIndex:
								channelWindow.programmeOverlayPiconSetDraft
									=== "secondary"
									? 1
									: channelWindow.programmeOverlayPiconSetDraft
										=== "none"
										? 2
										: 0
							onActivated:
								channelWindow.programmeOverlayPiconSetDraft = currentValue
						}
					}
				}
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 12
			Layout.rightMargin: 12
			Layout.topMargin: 8
			Layout.bottomMargin: 8
			spacing: 8

			FilterIcon
			{
				Layout.preferredWidth: 18
				Layout.preferredHeight: 18
				Accessible.name: qsTr("Filter")
				opacity: 0.75
			}

			TextField
			{
				Layout.fillWidth: true
				placeholderText: qsTr("Filter selected columns")
				enabled: !channelWindow.controller.piconImportActive
				selectByMouse: true
				onTextChanged:
				{
					channelList.currentIndex = -1
					channelWindow.controller.setChannelFilter(text)
				}
			}
		}

		Rectangle
		{
			Layout.fillWidth: true
			Layout.preferredHeight: 30
			color: channelWindow.palette.alternateBase
			border.width: 1
			border.color: channelWindow.palette.mid

			RowLayout
			{
				anchors.fill: parent
				anchors.rightMargin: 14
				spacing: 0

				Label
				{
					Layout.preferredWidth: 34
					text: "★"
					horizontalAlignment: Text.AlignHCenter
				}

				VerticalDivider
				{
				}

				Label
				{
					Layout.preferredWidth: 72
					text: qsTr("Primary")
					horizontalAlignment: Text.AlignHCenter
					font.bold: true
				}

				VerticalDivider
				{
				}

				Label
				{
					Layout.preferredWidth: 72
					text: qsTr("Secondary")
					horizontalAlignment: Text.AlignHCenter
					font.bold: true
				}

				VerticalDivider
				{
				}

				SortHeader
				{
					columnWidth: 70
					text: qsTr("Type")
					sortColumn: "type"
				}

				VerticalDivider
				{
				}

				SortHeader
				{
					text: qsTr("Name")
					sortColumn: "name"
				}

				VerticalDivider
				{
				}

				SortHeader
				{
					columnWidth: 180
					text: qsTr("Provider")
					sortColumn: "provider"
				}

				VerticalDivider
				{
				}

				SortHeader
				{
					columnWidth: 160
					text: qsTr("Source")
					sortColumn: "satellite"
				}

				VerticalDivider
				{
				}

				SortHeader
				{
					columnWidth: 110
					text: qsTr("Frequency")
					sortColumn: "frequency"
				}

				VerticalDivider
				{
				}

				SortHeader
				{
					columnWidth: 80
					text: qsTr("SID")
					sortColumn: "serviceId"
				}

				VerticalDivider
				{
				}

				Label
				{
					Layout.preferredWidth: 210
					leftPadding: 6
					text: qsTr("Audio")
					font.bold: true
				}

				VerticalDivider
				{
				}

				SortHeader
				{
					columnWidth: 80
					text: qsTr("Access")
					sortColumn: "encrypted"
				}
			}
		}

		ListView
		{
			id: channelList
			readonly property int scrollBarGutter: UiMetrics.scrollBarWidth

			Layout.fillWidth: true
			Layout.fillHeight: true
			clip: true
			boundsBehavior: Flickable.StopAtBounds
			model: channelWindow.controller.channelListModel
			enabled: !channelWindow.controller.piconImportActive
			currentIndex: -1
			focus: true
			Keys.onPressed: event =>
			{
				if (event.key === Qt.Key_Delete)
				{
					channelWindow.deleteSelectedChannel()
					event.accepted = true
				}
			}

			ScrollBar.vertical: DesktopScrollBar
			{
				policy: ScrollBar.AsNeeded
			}

			delegate: Rectangle
			{
				id: channelRow
				required property string name
				required property string channelIdentity
				required property string provider
				required property string channelType
				required property string satelliteName
				required property int serviceId
				required property int frequencyKhz
				required property bool encrypted
				required property bool favourite
				required property url primaryPicon
				required property url secondaryPicon
				required property string audioOverride
				required property var audioOptions
				required property int index
				readonly property bool selected: ListView.isCurrentItem
				readonly property color textColor: selected
					? channelWindow.palette.highlightedText
					: channelWindow.palette.text

				width: ListView.view.width - channelList.scrollBarGutter
				height: UiMetrics.listRowHeight
				color: selected
					? channelWindow.palette.highlight
					: channelWindow.controller.uiAlternatingRows && index % 2
						? channelWindow.palette.alternateBase
						: channelWindow.palette.base

				HoverHandler
				{
					id: channelHover
				}

				ChannelProgrammeToolTip
				{
					controller: channelWindow.controller
					channelIdentity: channelRow.channelIdentity
					hovered: channelHover.hovered && !channelList.moving
				}

				RowLayout
				{
					anchors.fill: parent
					spacing: 0
					z: 2

					ToolButton
					{
						id: favouriteButton
						Layout.preferredWidth: 34
						Layout.fillHeight: true
						text: channelRow.favourite
							? "★"
							: hovered ? "☆" : ""
						font.pixelSize: 17
						z: 2
						Accessible.role: Accessible.CheckBox
						Accessible.checked: channelRow.favourite
						Accessible.name: channelRow.favourite
							? qsTr("Remove %1 from favourites").arg(channelRow.name)
							: qsTr("Add %1 to favourites").arg(channelRow.name)
						onClicked:
						{
							channelWindow.controller.setChannelFavourite(
								channelRow.index,
								!channelRow.favourite)
						}
					background: Rectangle
						{
							color: favouriteButton.hovered
								? channelWindow.palette.midlight
								: "transparent"
						}
					}

					VerticalDivider
					{
					}

					PiconPreviewButton
					{
						piconSet: "primary"
						channelName: channelRow.name
						previewSource: channelRow.primaryPicon
						foregroundColor: channelRow.textColor
						row: channelRow.index
					}

					VerticalDivider
					{
					}

					PiconPreviewButton
					{
						piconSet: "secondary"
						channelName: channelRow.name
						previewSource: channelRow.secondaryPicon
						foregroundColor: channelRow.textColor
						row: channelRow.index
					}

					VerticalDivider
					{
					}

					Label
					{
						Layout.preferredWidth: 70
						leftPadding: 6
						text: channelRow.channelType
						color: channelRow.textColor
					}

					VerticalDivider
					{
					}

					Label
					{
						Layout.fillWidth: true
						leftPadding: 6
						text: channelRow.name
						elide: Text.ElideRight
						color: channelRow.textColor
					}

					VerticalDivider
					{
					}

					Label
					{
						Layout.preferredWidth: 180
						leftPadding: 6
						text: channelRow.provider
						elide: Text.ElideRight
						color: channelRow.textColor
					}

					VerticalDivider
					{
					}

					Label
					{
						Layout.preferredWidth: 160
						leftPadding: 6
						text: channelRow.satelliteName
						elide: Text.ElideRight
						color: channelRow.textColor
					}

					VerticalDivider
					{
					}

					Label
					{
						Layout.preferredWidth: 110
						leftPadding: 6
						text: channelRow.frequencyKhz > 0
							? qsTr("%1 MHz").arg((channelRow.frequencyKhz / 1000).toFixed(3))
							: "—"
						color: channelRow.textColor
					}

					VerticalDivider
					{
					}

					Label
					{
						Layout.preferredWidth: 80
						leftPadding: 6
						text: channelRow.serviceId
						color: channelRow.textColor
					}

					VerticalDivider
					{
					}

					ComboBox
					{
						Layout.preferredWidth: 210
						Layout.fillHeight: true
						z: 2
						model: channelRow.audioOptions
						textRole: "label"
						valueRole: "value"
						currentIndex:
						{
							for (let optionIndex = 0;
								optionIndex < model.length;
								++optionIndex)
							{
								if (model[optionIndex].value
									=== channelRow.audioOverride)
								{
									return optionIndex
								}
							}
							return 0
						}
						onActivated:
						{
							channelList.currentIndex = channelRow.index
							channelWindow.controller.setChannelAudioOverride(
								channelRow.index,
								currentValue)
						}
				}

					VerticalDivider
					{
					}

					Label
					{
						Layout.preferredWidth: 80
						leftPadding: 6
						text: channelRow.encrypted
							? qsTr("Encrypted")
							: qsTr("Free")
						color: channelRow.textColor
					}
				}

				MouseArea
				{
					z: 1
					anchors.top: parent.top
					anchors.bottom: parent.bottom
					anchors.left: parent.left
					anchors.leftMargin: 35
					anchors.right: parent.right
					acceptedButtons: Qt.LeftButton
					onClicked:
					{
						channelList.currentIndex = channelRow.index
						channelList.forceActiveFocus()
					}
				}
			}

			Label
			{
				anchors.centerIn: parent
				width: parent.width - 32
				visible: channelList.count === 0
				text: qsTr("No channels. Run a channel search to populate the list.")
				horizontalAlignment: Text.AlignHCenter
				wrapMode: Text.WordWrap
				opacity: 0.65
			}
		}
	}
}
