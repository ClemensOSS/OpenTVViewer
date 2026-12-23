pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../app/qml" as Common

// A menu of channels: the favourites, or given channel entries. With
// bouquets and a bouquetMenu, the favourites menu lists Favourites and the
// bouquets instead and shows the chosen list's channels in bouquetMenu.
Menu
{
	id: menu
	required property var controller
	// The window's channel session; the shared controller without one.
	property var session: null
	readonly property var channelSession: session ?? controller
	// Channel entries to show instead of the controller's, for a submenu.
	property var channelEntries: null
	readonly property bool bouquetMode: channelEntries === null
		&& bouquetMenu !== null
		&& (controller.bouquetMenuEntries ?? []).length > 0
	property var displayedEntries: []
	readonly property int rowHeight: 36
	signal interactionEnded()
	signal channelActivated()

	title: qsTr("&Favourites")

	function bouquetRows()
	{
		const rows = []
		if (controller.channelPaneFavouritesTab ?? true)
		{
			rows.push({
				bouquet: true,
				name: qsTr("Favourites"),
				picon: "",
				symbol: "",
				label: "★",
				entries: controller.favouriteMenuEntries
			})
		}
		const bouquets = controller.bouquetMenuEntries
		for (let index = 0; index < bouquets.length; ++index)
		{
			rows.push({
				bouquet: true,
				name: bouquets[index].displayName,
				picon: bouquets[index].icon,
				symbol: bouquets[index].symbol ?? "",
				label: (index + 1).toString(),
				entries: bouquets[index].entries
			})
		}
		return rows
	}

	onAboutToShow:
	{
		topMargin = parent instanceof MenuBarItem
			? parent.mapToItem(null, 0, parent.height).y
			: margins
		displayedEntries = channelEntries !== null
			? channelEntries.slice()
			: bouquetMode ? bouquetRows() : controller.favouriteMenuEntries.slice()
		channels.currentIndex = -1
		channels.positionViewAtBeginning()
	}
	onOpened: channels.forceActiveFocus()
	onClosed:
	{
		bouquetMenu?.close()
		interactionEnded()
	}

	function activate(index)
	{
		if (index < 0 || index >= displayedEntries.length)
		{
			return
		}
		const entry = displayedEntries[index]
		if (entry.bouquet === true)
		{
			openBouquet(index)
			return
		}
		dismiss()
		channelActivated()
		channelSession.selectChannel(entry.channelIdentity)
	}

	function openBouquet(index)
	{
		if (bouquetMenu === null || index < 0 || index >= displayedEntries.length)
		{
			return
		}
		bouquetMenu.close()
		bouquetMenu.title = displayedEntries[index].name
		bouquetMenu.channelEntries = displayedEntries[index].entries
		// Next to the bouquet's row: on the right, or on the left when the
		// window has no room there.
		const submenuWidth = Math.max(bouquetMenu.implicitWidth, 280)
		const right = channels.mapToItem(null, channels.width, 0).x
		const x = right + submenuWidth <= channels.Window.width
			? channels.width
			: -submenuWidth
		bouquetMenu.popup(channels, x, index * rowHeight - channels.contentY)
	}

	// The menu that shows an opened bouquet's channels.
	property var bouquetMenu: null

	contentItem: ListView
	{
		id: channels
		implicitWidth: 280
		implicitHeight: Math.max(1, count) * menu.rowHeight
		model: menu.displayedEntries
		clip: true
		boundsBehavior: Flickable.StopAtBounds
		currentIndex: -1
		keyNavigationEnabled: true
		keyNavigationWraps: true
		Keys.onReturnPressed: menu.activate(currentIndex)
		Keys.onEnterPressed: menu.activate(currentIndex)
		Keys.onSpacePressed: menu.activate(currentIndex)
		Keys.onRightPressed: menu.activate(currentIndex)

		ScrollBar.vertical: ScrollBar
		{
			policy: ScrollBar.AsNeeded
		}

		Label
		{
			anchors.centerIn: parent
			visible: channels.count === 0
			text: qsTr("No favourites")
		}

		delegate: ItemDelegate
		{
			id: channelItem
			required property var modelData
			required property int index
			readonly property bool bouquet: modelData.bouquet === true

			width: channels.width
			height: menu.rowHeight
			hoverEnabled: true
			text: modelData.name
			readonly property color textColor: highlighted
				? palette.highlightedText
				: palette.text
			// Channels no tuner can receive for this window are dimmed.
			readonly property bool available: bouquet
				|| (menu.channelSession.availabilityRevision !== undefined
					&& menu.channelSession.channelAvailable !== undefined
					? menu.channelSession.availabilityRevision >= 0
						&& menu.channelSession.channelAvailable(modelData.channelIdentity)
					: true)
			opacity: available ? 1 : 0.45
			font.bold: !bouquet
				&& modelData.channelIdentity === menu.channelSession.activeChannelIdentity
			highlighted: hovered || channels.currentIndex === index
			onHoveredChanged:
			{
				if (hovered && bouquet)
				{
					menu.openBouquet(index)
				}
			}

			// The picon or bouquet icon, or the bouquet's position, in a
			// fixed slot so names line up; then the name, and an arrow for
			// a bouquet's submenu.
			contentItem: RowLayout
			{
				spacing: 8

				Item
				{
					Layout.preferredWidth: 40
					Layout.preferredHeight: 24

					Image
					{
						anchors.fill: parent
						source: channelItem.bouquet ? "" : channelItem.modelData.picon
						sourceSize.height: 48
						fillMode: Image.PreserveAspectFit
						asynchronous: true
						visible: !channelItem.bouquet && source.toString().length > 0
					}

					BouquetIcon
					{
						anchors.fill: parent
						visible: channelItem.bouquet
						source: channelItem.bouquet ? channelItem.modelData.picon : ""
						symbol: channelItem.modelData.symbol ?? ""
						fallbackText: channelItem.modelData.label ?? ""
						color: channelItem.textColor
					}
				}

				Label
				{
					Layout.fillWidth: true
					text: channelItem.text
					font: channelItem.font
					elide: Text.ElideRight
					verticalAlignment: Text.AlignVCenter
					color: channelItem.textColor
				}

				Label
				{
					visible: channelItem.bouquet
					text: "›"
					color: channelItem.textColor
				}
			}

			Common.ChannelProgrammeToolTip
			{
				objectName: "channelProgrammeToolTip"
				controller: menu.controller
				channelIdentity: channelItem.bouquet ? "" : channelItem.modelData.channelIdentity
				hovered: !channelItem.bouquet && channelItem.hovered && menu.opened && !channels.moving
			}

			background: Rectangle
			{
				color: channelItem.highlighted
					? channelItem.palette.highlight
					: channelItem.modelData.active
						? Qt.alpha(channelItem.palette.highlight, 0.35)
						: "transparent"
			}

			onClicked: menu.activate(index)
		}
	}
}
