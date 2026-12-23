pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window

Window
{
	id: bouquetWindow
	required property var controller
	readonly property var editor: controller.bouquetEditor
	readonly property int currentBouquet: editor.currentBouquet
	readonly property var currentBouquetEntry:
		currentBouquet >= 0 && currentBouquet < editor.bouquets.length
			? editor.bouquets[currentBouquet]
			: null
	// The first list is Favourites; the bouquets follow it.
	readonly property bool editingFavourites: currentBouquetEntry?.favourites === true
	property bool allowClose: false

	width: 960
	height: 600
	minimumWidth: 760
	minimumHeight: 400
	visible: false
	title: qsTr("Bouquet Editor")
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
			editor.begin()
		}
	}

	onClosing: close =>
	{
		if (editor.hasPendingChanges && !allowClose)
		{
			close.accepted = false
			pendingChangesDialog.open()
		}
		else
		{
			editor.discard()
		}
	}

	// Opens the editor on a bouquet, for example from the channel pane.
	function showBouquet(index)
	{
		editor.begin()
		editor.currentBouquet = index
	}

	function moveSelected(targetRow)
	{
		const selectedRow = channelList.currentIndex
		if (selectedRow < 0
			|| targetRow < 0
			|| targetRow >= channelList.count
			|| targetRow === selectedRow)
		{
			return
		}
		if (editor.move(selectedRow, targetRow))
		{
			channelList.currentIndex = targetRow
			channelList.positionViewAtIndex(targetRow, ListView.Contain)
		}
	}

	function removeSelected()
	{
		const selectedRow = channelList.currentIndex
		if (selectedRow >= 0 && editor.remove(selectedRow))
		{
			channelList.currentIndex = Math.min(selectedRow, channelList.count - 1)
		}
	}

	function requestBouquetRemoval()
	{
		if (currentBouquetEntry === null)
		{
			return
		}
		if (currentBouquetEntry.count > 0)
		{
			removeBouquetDialog.open()
		}
		else
		{
			editor.removeBouquet(currentBouquet)
		}
	}

	component ColumnDivider: Rectangle
	{
		Layout.preferredWidth: 1
		Layout.fillHeight: true
		color: bouquetWindow.palette.mid
	}

	// The bouquet's icon, or its position when it has none; a star for
	// Favourites.
	component BouquetBadge: BouquetIcon
	{
		required property var bouquet
		required property int position
		property color textColor: bouquetWindow.palette.text
		source: bouquet?.icon ?? ""
		symbol: bouquet?.symbol ?? ""
		fallbackText: bouquet?.favourites === true ? "★" : position
		color: textColor
	}

	FileDialog
	{
		id: iconDialog
		title: qsTr("Choose a bouquet icon")
		nameFilters:
		[
			qsTr("Images (*.png *.svg *.jpg *.jpeg *.webp)"),
			qsTr("All files (*)")
		]
		onAccepted: bouquetWindow.editor.setBouquetIcon(
			bouquetWindow.currentBouquet,
			selectedFile)
	}

	Dialog
	{
		id: pendingChangesDialog
		anchors.centerIn: parent
		implicitWidth: 460
		modal: true
		title: qsTr("Unapplied Bouquet Changes")
		closePolicy: Popup.CloseOnEscape

		contentItem: Label
		{
			text: qsTr("Discard the unapplied bouquet changes and close the window?")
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
					bouquetWindow.editor.discard()
					bouquetWindow.allowClose = true
					pendingChangesDialog.close()
					bouquetWindow.close()
					bouquetWindow.allowClose = false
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

	Dialog
	{
		id: removeBouquetDialog
		anchors.centerIn: parent
		implicitWidth: 460
		modal: true
		title: qsTr("Remove Bouquet")
		closePolicy: Popup.CloseOnEscape

		contentItem: Label
		{
			text: bouquetWindow.currentBouquetEntry !== null
				? qsTr("Remove “%1” and its %2 channel(s) from the bouquets? The channels stay in the channel list.")
					.arg(bouquetWindow.currentBouquetEntry.displayName)
					.arg(bouquetWindow.currentBouquetEntry.count)
				: ""
			wrapMode: Text.WordWrap
		}

		footer: DialogButtonBox
		{
			Button
			{
				text: qsTr("Remove")
				DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
				onClicked:
				{
					bouquetWindow.editor.removeBouquet(bouquetWindow.currentBouquet)
					removeBouquetDialog.close()
				}
			}

			Button
			{
				text: qsTr("Cancel")
				DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
				onClicked: removeBouquetDialog.close()
			}
		}
	}

	Dialog
	{
		id: channelPicker
		anchors.centerIn: parent
		width: Math.min(bouquetWindow.width - 40, 760)
		height: bouquetWindow.height - 40
		modal: true
		title: bouquetWindow.currentBouquetEntry !== null
			? qsTr("Channels in %1").arg(bouquetWindow.currentBouquetEntry.displayName)
			: ""
		closePolicy: Popup.CloseOnEscape
		onAboutToShow:
		{
			// Bouquets are usually made from Favourites; all channels are
			// one click away.
			bouquetWindow.editor.pickerShowsAllChannels =
				bouquetWindow.editingFavourites
					|| bouquetWindow.editor.favouriteCount === 0
			bouquetWindow.editor.preparePicker()
		}
		onOpened:
		{
			pickerSearch.clear()
			pickerSearch.forceActiveFocus()
		}

		contentItem: ColumnLayout
		{
			spacing: 6

			RowLayout
			{
				Layout.fillWidth: true
				spacing: 4
				visible: !bouquetWindow.editingFavourites

				Button
				{
					Layout.fillWidth: true
					text: qsTr("★ From Favourites")
					checkable: true
					checked: !bouquetWindow.editor.pickerShowsAllChannels
					onClicked: bouquetWindow.editor.pickerShowsAllChannels = false
				}

				Button
				{
					Layout.fillWidth: true
					text: qsTr("All Channels")
					checkable: true
					checked: bouquetWindow.editor.pickerShowsAllChannels
					onClicked: bouquetWindow.editor.pickerShowsAllChannels = true
				}
			}

			Label
			{
				Layout.fillWidth: true
				text: bouquetWindow.editingFavourites
					? qsTr("Tick the channels that belong in Favourites.")
					: bouquetWindow.editor.pickerShowsAllChannels
						? qsTr("Adding a channel to a bouquet does not make it a favourite.")
						: qsTr("Your favourites, in their order.")
				wrapMode: Text.WordWrap
				opacity: 0.7
			}

			TextField
			{
				id: pickerSearch
				Layout.fillWidth: true
				placeholderText: bouquetWindow.editor.pickerShowsAllChannels
					? qsTr("Search all channels")
					: qsTr("Search favourites")
				selectByMouse: true
				onTextChanged: bouquetWindow.editor.channelPickerModel.filterText = text
			}

			ListView
			{
				id: pickerList
				Layout.fillWidth: true
				Layout.fillHeight: true
				clip: true
				boundsBehavior: Flickable.StopAtBounds
				model: bouquetWindow.editor.channelPickerModel
				reuseItems: true

				ScrollBar.vertical: DesktopScrollBar
				{
					policy: ScrollBar.AsNeeded
				}

				delegate: CheckDelegate
				{
					id: pickerRow
					required property string satelliteName
					required property int serviceId
					required property string name
					required property string provider
					required property string channelType
					required property string channelIdentity
					required property url picon
					required property int favouriteNumber
					required property int index

					width: ListView.view.width - UiMetrics.scrollBarWidth
					height: UiMetrics.listRowHeight
					checked: bouquetWindow.editor.revision >= 0
						&& bouquetWindow.editor.bouquetContains(
							bouquetWindow.currentBouquet,
							pickerRow.channelIdentity)
					onClicked: bouquetWindow.editor.setChannelInBouquet(
						bouquetWindow.currentBouquet,
						pickerRow.channelIdentity,
						checked)

					contentItem: RowLayout
					{
						spacing: 6

						Label
						{
							Layout.preferredWidth: 32
							text: pickerRow.favouriteNumber >= 0
								? pickerRow.favouriteNumber
									+ bouquetWindow.controller.programmeOverlayNumberBase
								: ""
							horizontalAlignment: Text.AlignRight
							opacity: 0.7
						}

						Item
						{
							Layout.preferredWidth: 48
							Layout.fillHeight: true

							Image
							{
								anchors.fill: parent
								source: pickerRow.picon
								sourceSize.height: Math.max(1, UiMetrics.listRowHeight - 4)
								fillMode: Image.PreserveAspectFit
								asynchronous: true
								visible: source.toString().length > 0
							}

							Label
							{
								anchors.fill: parent
								visible: pickerRow.picon.toString().length === 0
								text: pickerRow.channelType === "Radio" ? "📻" : "📺"
								horizontalAlignment: Text.AlignHCenter
								verticalAlignment: Text.AlignVCenter
							}
						}

						Label
						{
							Layout.fillWidth: true
							text: pickerRow.name
							elide: Text.ElideRight
						}

						Label
						{
							Layout.preferredWidth: 120
							text: pickerRow.provider
							elide: Text.ElideRight
							opacity: 0.7
						}

						Label
						{
							Layout.preferredWidth: 150
							text: pickerRow.satelliteName
							elide: Text.ElideRight
						}

						Label
						{
							Layout.preferredWidth: 76
							text: pickerRow.serviceId > 0 ? "SID " + pickerRow.serviceId : ""
							opacity: 0.7
						}
					}
				}
			}
		}

		footer: DialogButtonBox
		{
			Button
			{
				text: qsTr("Done")
				DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
				onClicked: channelPicker.close()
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
				text: qsTr("Bouquet Editor")
				font.pixelSize: 20
				font.bold: true
			}

			Button
			{
				text: qsTr("Apply")
				enabled: bouquetWindow.editor.hasPendingChanges
				onClicked: bouquetWindow.editor.apply()
			}

			Button
			{
				text: qsTr("Restore")
				enabled: bouquetWindow.editor.hasPendingChanges
				onClicked:
				{
					bouquetWindow.editor.restore()
					channelList.currentIndex = -1
				}
			}

			Button
			{
				text: qsTr("Close")
				onClicked: bouquetWindow.close()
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

			// Bouquets.
			ColumnLayout
			{
				Layout.preferredWidth: 260
				Layout.maximumWidth: 260
				Layout.fillHeight: true
				Layout.margins: 8
				spacing: 6

				Label
				{
					text: qsTr("Bouquets")
					font.bold: true
				}

				Frame
				{
					Layout.fillWidth: true
					Layout.fillHeight: true
					padding: 1

					ListView
					{
						id: bouquetList
						anchors.fill: parent
						clip: true
						boundsBehavior: Flickable.StopAtBounds
						model: bouquetWindow.editor.bouquets
						currentIndex: bouquetWindow.currentBouquet

						ScrollBar.vertical: DesktopScrollBar
						{
							policy: ScrollBar.AsNeeded
						}

						delegate: ItemDelegate
						{
							id: bouquetRow
							required property var modelData
							required property int index
							readonly property color textColor: highlighted
								? palette.highlightedText
								: palette.text

							width: ListView.view.width
							height: Math.max(UiMetrics.listRowHeight, 34)
							highlighted: ListView.isCurrentItem
							onClicked: bouquetWindow.editor.currentBouquet = index

							contentItem: RowLayout
							{
								spacing: 8

								BouquetBadge
								{
									bouquet: bouquetRow.modelData
									position: bouquetRow.index
									textColor: bouquetRow.textColor
								}

								Label
								{
									Layout.fillWidth: true
									text: bouquetRow.modelData.displayName
									elide: Text.ElideRight
									color: bouquetRow.textColor
								}

								Label
								{
									text: bouquetRow.modelData.count
									color: bouquetRow.textColor
									opacity: 0.7
								}
							}
						}

						highlightMoveDuration: 0
						highlight: Rectangle
						{
							color: bouquetList.palette.highlight
						}
					}
				}

				RowLayout
				{
					Layout.fillWidth: true
					spacing: 4

					ToolButton
					{
						text: "+"
						font.pixelSize: 18
						Accessible.name: qsTr("Add Bouquet")
						onClicked:
						{
							bouquetWindow.editor.addBouquet("")
							nameField.forceActiveFocus()
							nameField.selectAll()
						}
						ToolTip.visible: hovered
						ToolTip.text: qsTr("Add Bouquet")
					}

					ToolButton
					{
						text: "▲"
						enabled: bouquetWindow.currentBouquet > 1
						Accessible.name: qsTr("Move Up")
						onClicked: bouquetWindow.editor.moveBouquet(
							bouquetWindow.currentBouquet,
							bouquetWindow.currentBouquet - 1)
						ToolTip.visible: hovered
						ToolTip.text: qsTr("Move Up")
					}

					ToolButton
					{
						text: "▼"
						enabled: bouquetWindow.currentBouquet >= 1
							&& bouquetWindow.currentBouquet
								< bouquetWindow.editor.bouquets.length - 1
						Accessible.name: qsTr("Move Down")
						onClicked: bouquetWindow.editor.moveBouquet(
							bouquetWindow.currentBouquet,
							bouquetWindow.currentBouquet + 1)
						ToolTip.visible: hovered
						ToolTip.text: qsTr("Move Down")
					}

					Item
					{
						Layout.fillWidth: true
					}

					ToolButton
					{
						text: "−"
						font.pixelSize: 18
						enabled: !bouquetWindow.editingFavourites
						Accessible.name: qsTr("Remove Bouquet")
						onClicked: bouquetWindow.requestBouquetRemoval()
						ToolTip.visible: hovered
						ToolTip.text: qsTr("Remove Bouquet")
					}
				}

				Label
				{
					Layout.fillWidth: true
					Layout.maximumWidth: 260
					text: qsTr("Favourites set the channel numbers. Each bouquet has its own order. Drag the handles or use Alt+↑ and Alt+↓ to move channels.")
					wrapMode: Text.WordWrap
					opacity: 0.7
					font.pixelSize: Math.round(Qt.application.font.pixelSize * 0.9)
				}
			}

			ColumnDivider {}

			// The selected bouquet.
			ColumnLayout
			{
				Layout.fillWidth: true
				Layout.fillHeight: true
				spacing: 0

				RowLayout
				{
					Layout.fillWidth: true
					Layout.margins: 8
					spacing: 8

					Label
					{
						text: qsTr("Name")
					}

					TextField
					{
						id: nameField
						objectName: "bouquetNameField"
						// The bouquet being renamed, by id: a click on another
						// bouquet changes the selection before the field loses
						// focus.
						property string editedBouquetId: ""
						Layout.fillWidth: true
						selectByMouse: true
						enabled: !bouquetWindow.editingFavourites
						Component.onCompleted: showCurrentName()
						onTextEdited: editedBouquetId = bouquetWindow.currentBouquetEntry?.id ?? ""
						onEditingFinished:
						{
							commitName()
							showCurrentName()
						}

						function commitName()
						{
							const index = bouquetWindow.editor.bouquets.findIndex(
								bouquet => bouquet.id === editedBouquetId)
							editedBouquetId = ""
							if (index >= 0)
							{
								bouquetWindow.editor.renameBouquet(index, text)
							}
						}

						function showCurrentName()
						{
							text = bouquetWindow.currentBouquetEntry?.displayName ?? ""
						}

						Connections
						{
							target: bouquetWindow.editor
							function onCurrentBouquetChanged()
							{
								nameField.commitName()
								nameField.showCurrentName()
							}
							function onBouquetsChanged()
							{
								if (nameField.editedBouquetId.length === 0)
								{
									nameField.showCurrentName()
								}
							}
						}
					}

					Button
					{
						id: iconButton
						objectName: "bouquetIconButton"
						visible: !bouquetWindow.editingFavourites
						text: qsTr("Icon")
						onClicked: symbolPicker.open()

						contentItem: RowLayout
						{
							BouquetBadge
							{
								bouquet: bouquetWindow.currentBouquetEntry
								position: bouquetWindow.currentBouquet
							}

							Label
							{
								text: iconButton.text + " ▾"
							}
						}

						BouquetSymbolPicker
						{
							id: symbolPicker
							objectName: "bouquetSymbolPicker"
							x: iconButton.width - width
							y: iconButton.height
							margins: 6
							canReset: (bouquetWindow.currentBouquetEntry?.icon?.toString() ?? "").length > 0
								|| (bouquetWindow.currentBouquetEntry?.symbol ?? "").length > 0
							onSymbolChosen: symbol => bouquetWindow.editor.setBouquetSymbol(
								bouquetWindow.currentBouquet, symbol)
							onImageRequested: iconDialog.open()
							onNumberRequested: bouquetWindow.editor.clearBouquetIcon(
								bouquetWindow.currentBouquet)
						}
					}
				}

				RowLayout
				{
					Layout.fillWidth: true
					Layout.leftMargin: 8
					Layout.rightMargin: 8
					Layout.bottomMargin: 8
					spacing: 4

					Button
					{
						text: qsTr("Add Channels…")
						onClicked: channelPicker.open()
					}

					Item
					{
						Layout.preferredWidth: 12
					}

					Button
					{
						text: qsTr("Top")
						enabled: channelList.currentIndex > 0
						onClicked: bouquetWindow.moveSelected(0)
					}

					Button
					{
						text: qsTr("Move Up")
						enabled: channelList.currentIndex > 0
						onClicked: bouquetWindow.moveSelected(channelList.currentIndex - 1)
					}

					Button
					{
						text: qsTr("Move Down")
						enabled: channelList.currentIndex >= 0
							&& channelList.currentIndex < channelList.count - 1
						onClicked: bouquetWindow.moveSelected(channelList.currentIndex + 1)
					}

					Button
					{
						text: qsTr("Bottom")
						enabled: channelList.currentIndex >= 0
							&& channelList.currentIndex < channelList.count - 1
						onClicked: bouquetWindow.moveSelected(channelList.count - 1)
					}

					Item
					{
						Layout.fillWidth: true
					}

					Label
					{
						text: qsTr("%1 channels").arg(channelList.count)
						opacity: 0.7
					}

					Button
					{
						text: qsTr("Remove")
						enabled: channelList.currentIndex >= 0
						onClicked: bouquetWindow.removeSelected()
					}
				}

				Rectangle
				{
					Layout.fillWidth: true
					Layout.preferredHeight: 30
					color: bouquetWindow.palette.alternateBase
					border.width: 1
					border.color: bouquetWindow.palette.mid

					RowLayout
					{
						anchors.fill: parent
						anchors.rightMargin: 14
						spacing: 0

						Label
						{
							Layout.preferredWidth: channelList.handleWidth
							text: "↕"
							Accessible.name: qsTr("Move")
							horizontalAlignment: Text.AlignHCenter
							font.bold: true
						}

						ColumnDivider {}

						Label
						{
							Layout.preferredWidth: 42
							text: qsTr("No.")
							horizontalAlignment: Text.AlignHCenter
							font.bold: true
						}

						ColumnDivider {}

						Label
						{
							Layout.preferredWidth: 72
							text: qsTr("Picon")
							horizontalAlignment: Text.AlignHCenter
							font.bold: true
						}

						ColumnDivider {}

						Label
						{
							Layout.fillWidth: true
							leftPadding: 6
							text: qsTr("Name")
							font.bold: true
						}

						ColumnDivider {}

						Label
						{
							Layout.preferredWidth: 150
							leftPadding: 6
							text: qsTr("Provider")
							font.bold: true
						}

						ColumnDivider {}

						Label
						{
							Layout.preferredWidth: 130
							leftPadding: 6
							text: qsTr("Source")
							font.bold: true
						}
					}
				}

				ReorderableListView
				{
					id: channelList
					objectName: "bouquetChannelList"
					rowHeight: UiMetrics.listRowHeight
					onMoveRequested: (source, target) =>
					{
						if (bouquetWindow.editor.move(source, target))
						{
							currentIndex = target
							positionViewAtIndex(target, ListView.Contain)
						}
					}

					Layout.fillWidth: true
					Layout.fillHeight: true
					model: bouquetWindow.editor.model
					reuseItems: true
					currentIndex: -1
					focus: true
					Keys.onPressed: event =>
					{
						if (event.key === Qt.Key_Delete)
						{
							bouquetWindow.removeSelected()
							event.accepted = true
						}
						else if (event.modifiers & Qt.AltModifier && event.key === Qt.Key_Up)
						{
							bouquetWindow.moveSelected(currentIndex - 1)
							event.accepted = true
						}
						else if (event.modifiers & Qt.AltModifier && event.key === Qt.Key_Down)
						{
							bouquetWindow.moveSelected(currentIndex + 1)
							event.accepted = true
						}
					}

					Connections
					{
						target: bouquetWindow.editor
						function onCurrentBouquetChanged()
						{
							channelList.currentIndex = -1
						}
					}

					ScrollBar.vertical: DesktopScrollBar
					{
						policy: ScrollBar.AsNeeded
					}

					delegate: Rectangle
					{
						id: channelRow
						readonly property var dragPreviewData: ({ name, provider, channelType, picon })
						required property string name
						required property string provider
						required property string channelType
						required property string channelIdentity
						required property string satelliteName
						required property url picon
						required property int favouriteNumber
						required property int index
						readonly property bool selected: ListView.isCurrentItem
						readonly property color textColor: selected
							? bouquetWindow.palette.highlightedText
							: bouquetWindow.palette.text

						width: ListView.view.width - channelList.scrollBarGutter
						height: channelList.rowHeight
						color: selected
							? bouquetWindow.palette.highlight
							: bouquetWindow.controller.uiAlternatingRows && index % 2
								? bouquetWindow.palette.alternateBase
								: bouquetWindow.palette.base
						opacity: channelList.dragSourceIndex === index ? 0.55 : 1.0

						TapHandler
						{
							acceptedButtons: Qt.LeftButton
							onTapped:
							{
								channelList.currentIndex = channelRow.index
								channelList.forceActiveFocus()
							}
						}

						RowLayout
						{
							anchors.fill: parent
							spacing: 0

							Label
							{
								Layout.preferredWidth: channelList.handleWidth
								Layout.fillHeight: true
								text: "⋮⋮"
								horizontalAlignment: Text.AlignHCenter
								verticalAlignment: Text.AlignVCenter
								color: channelRow.textColor
							}

							ColumnDivider {}

							Label
							{
								Layout.preferredWidth: 42
								text: channelRow.favouriteNumber >= 0
									? channelRow.favouriteNumber
										+ bouquetWindow.controller.programmeOverlayNumberBase
									: ""
								horizontalAlignment: Text.AlignHCenter
								color: channelRow.textColor
							}

							ColumnDivider {}

							Item
							{
								Layout.preferredWidth: 72
								Layout.fillHeight: true

								Image
								{
									anchors.fill: parent
									anchors.margins: 2
									source: channelRow.picon
									sourceSize.width: 68
									sourceSize.height: Math.max(1, UiMetrics.listRowHeight - 4)
									fillMode: Image.PreserveAspectFit
									asynchronous: true
									cache: true
									visible: source.toString().length > 0
								}

								Label
								{
									anchors.fill: parent
									visible: channelRow.picon.toString().length === 0
									text: channelRow.channelType === "Radio" ? "📻" : "📺"
									horizontalAlignment: Text.AlignHCenter
									verticalAlignment: Text.AlignVCenter
									color: channelRow.textColor
								}
							}

							ColumnDivider {}

							Label
							{
								Layout.fillWidth: true
								leftPadding: 6
								text: channelRow.name
								elide: Text.ElideRight
								color: channelRow.textColor
							}

							ColumnDivider {}

							Label
							{
								Layout.preferredWidth: 150
								leftPadding: 6
								text: channelRow.provider
								elide: Text.ElideRight
								color: channelRow.textColor
							}

							ColumnDivider {}

							Label
							{
								Layout.preferredWidth: 130
								leftPadding: 6
								text: channelRow.satelliteName
								elide: Text.ElideRight
								color: channelRow.textColor
							}
						}
					}

					dragPreview: RowLayout
					{
						spacing: 4

						Item
						{
							Layout.preferredWidth: 72
							Layout.fillHeight: true

							Image
							{
								anchors.fill: parent
								anchors.margins: 2
								source: channelList.previewData.picon
								sourceSize.width: 68
								sourceSize.height: Math.max(1, UiMetrics.listRowHeight - 4)
								fillMode: Image.PreserveAspectFit
								asynchronous: true
								visible: source.toString().length > 0
							}

							Label
							{
								anchors.fill: parent
								text: channelList.previewData.channelType === "Radio" ? "📻" : "📺"
								horizontalAlignment: Text.AlignHCenter
								verticalAlignment: Text.AlignVCenter
								color: bouquetWindow.palette.highlightedText
								visible: channelList.previewData.picon.toString().length === 0
							}
						}

						Label
						{
							Layout.fillWidth: true
							text: channelList.previewData.name
							elide: Text.ElideRight
							font.bold: true
							color: bouquetWindow.palette.highlightedText
						}

						Label
						{
							Layout.preferredWidth: 150
							text: channelList.previewData.provider
							elide: Text.ElideRight
							color: bouquetWindow.palette.highlightedText
						}
					}

					Label
					{
						anchors.centerIn: parent
						width: parent.width - 32
						visible: channelList.count === 0
						text: bouquetWindow.editingFavourites
							? qsTr("No favourites yet. Use Add Channels…, or the star in the Channel Editor.")
							: qsTr("This bouquet has no channels yet. Use Add Channels… to pick them from your favourites or from all channels.")
						horizontalAlignment: Text.AlignHCenter
						wrapMode: Text.WordWrap
						opacity: 0.65
					}
				}
			}
		}
	}
}
