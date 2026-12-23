pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item
{
	id: favouritesPane
	required property var controller
	// The window's channel session; the shared controller without one.
	property var session: null
	readonly property var channelSession: session ?? controller
	required property bool paneEnabled
	required property real panelTopInset
	required property real edgeTopInset
	required property real bottomRevealInset
	required property bool transientRevealBlocked
	readonly property bool searchActiveFocus: searchField.activeFocus
	readonly property bool shown: panel.visible
	readonly property real reservedWidth:
		shown && controller.favouritesPanePinned ? panel.width : 0
	signal channelEditorRequested()
	signal favouritesEditorRequested()
	signal transientUiRequested()
	property bool revealed: false
	property bool scrollbarSearchExpanded: false

	// The selected tab: "favourites", "channels" or a bouquet id. A tab that
	// is not shown falls back to the first shown tab.
	property string selectedTab: ""
	readonly property var bouquets: controller.bouquets
	readonly property bool hasBouquets: bouquets.length > 0
	readonly property var tabs:
	{
		const result = []
		// Without bouquets, Favourites is always there.
		if (!hasBouquets || controller.channelPaneFavouritesTab)
		{
			result.push({
				key: "favourites",
				label: hasBouquets ? "★" : qsTr("★ Favourites"),
				title: qsTr("Favourites"),
				icon: "",
				symbol: "",
				bouquetIndex: -1
			})
		}
		if (hasBouquets)
		{
			for (let index = 0; index < bouquets.length; ++index)
			{
				result.push({
					key: bouquets[index].id,
					label: (index + 1).toString(),
					title: bouquets[index].displayName,
					icon: bouquets[index].icon.toString(),
					symbol: bouquets[index].symbol ?? "",
					bouquetIndex: index
				})
			}
		}
		if (controller.channelPaneAllChannelsTab || result.length === 0)
		{
			result.push({
				key: "channels",
				label: hasBouquets ? qsTr("All") : qsTr("All Channels"),
				title: qsTr("All channels"),
				icon: "",
				symbol: "",
				bouquetIndex: -1
			})
		}
		return result
	}
	readonly property int currentTabIndex:
		Math.max(0, tabs.findIndex(tab => tab.key === selectedTab))
	readonly property var currentTab: tabs[currentTabIndex]
	readonly property bool showAllChannels: currentTab.key === "channels"
	readonly property int currentBouquetIndex: currentTab.bouquetIndex
	readonly property var currentModel: showAllChannels
		? controller.viewerChannelListModel
		: currentBouquetIndex >= 0
			? bouquets[currentBouquetIndex].model
			: controller.favouritesListModel

	Component.onCompleted:
	{
		const start = controller.channelPaneStartTab
		selectedTab = start === "last"
			? controller.channelPaneLastTab
			: start === "first" && hasBouquets
				? bouquets[0].id
				: start === "channels" ? "channels" : "favourites"
		updateStepBouquet()
	}
	onCurrentTabChanged: updateStepBouquet()
	onSessionChanged: updateStepBouquet()

	// + and − step through the open bouquet, otherwise Favourites.
	function updateStepBouquet()
	{
		if (session !== null)
		{
			session.stepBouquetId = currentTab.bouquetIndex >= 0 ? currentTab.key : ""
		}
	}

	function selectTab(key)
	{
		clearSearch()
		selectedTab = key
		controller.channelPaneLastTab = key
		tabBar.positionViewAtIndex(currentTabIndex, ListView.Contain)
	}

	function clearSearch()
	{
		scrollbarSearchExpanded = false
		searchField.clear()
		controller.setViewerChannelFilter("")
		controller.setFavouritesFilter("")
		for (let index = 0; index < bouquets.length; ++index)
		{
			controller.setBouquetFilter(index, "")
		}
	}

	function setSearch(text)
	{
		if (showAllChannels)
		{
			controller.setViewerChannelFilter(text)
		}
		else if (currentBouquetIndex >= 0)
		{
			controller.setBouquetFilter(currentBouquetIndex, text)
		}
		else
		{
			controller.setFavouritesFilter(text)
		}
	}

	// Stages a change of Favourites (list 0) or a bouquet (list n) in the
	// Bouquet Editor and opens it to apply.
	function setChannelInList(listIndex, identity, member)
	{
		if (controller.bouquetEditor.setChannelInBouquet(listIndex, identity, member))
		{
			favouritesEditorRequested()
		}
	}

	function dismissTransient()
	{
		if (!controller.favouritesPanePinned)
		{
			revealed = false
		}
	}

	function settleReveal()
	{
		Qt.callLater(function()
		{
			if (!controller.favouritesPanePinned)
			{
				revealed = edgeHover.hovered || panelHover.hovered
			}
		})
	}

	Pane
	{
		id: panel
		anchors.top: parent.top
		anchors.topMargin: favouritesPane.panelTopInset
		anchors.bottom: parent.bottom
		anchors.right: parent.right
		width: UiMetrics.sidePanelWidth
		visible: favouritesPane.paneEnabled
			&& (favouritesPane.revealed
				|| favouritesPane.controller.favouritesPanePinned)
		padding: 0

		MouseArea
		{
			anchors.fill: parent
			acceptedButtons: Qt.AllButtons
			onWheel: wheel => wheel.accepted = true
		}

		HoverHandler
		{
			id: panelHover
			onHoveredChanged:
			{
				if (hovered)
				{
					favouritesPane.transientUiRequested()
					favouritesPane.revealed = true
				}
				else
				{
					favouritesPane.settleReveal()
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
				Layout.margins: 8

				Label
				{
					Layout.fillWidth: true
					text: favouritesPane.currentTab.title
					font.bold: true
					elide: Text.ElideRight
				}

				ToolButton
				{
					text: "✎"
					font.pixelSize: 16
					Accessible.name: qsTr("Open Channel Editor")
					onClicked: favouritesPane.channelEditorRequested()
					ToolTip.visible: hovered
					ToolTip.text: qsTr("Channel Editor")
				}

				ToolButton
				{
					text: "★"
					font.pixelSize: 16
					Accessible.name: qsTr("Open Bouquet Editor")
					onClicked: favouritesPane.favouritesEditorRequested()
					ToolTip.visible: hovered
					ToolTip.text: qsTr("Bouquet Editor")
				}

				ToolButton
				{
					id: pinButton
					checkable: true
					checked: favouritesPane.controller.favouritesPanePinned
					Accessible.name: checked
						? qsTr("Unpin favourites pane")
						: qsTr("Pin favourites pane")
					onClicked:
					{
						favouritesPane.controller.favouritesPanePinned = checked
						if (!checked)
						{
							favouritesPane.revealed =
								panelHover.hovered || edgeHover.hovered
						}
					}
					ToolTip.visible: hovered
					ToolTip.text: checked
						? qsTr("Unpin the favourites pane")
						: qsTr("Keep the favourites pane open")

					contentItem: PinIcon
					{
						iconColor: pinButton.palette.buttonText
					}
				}
			}

			MenuSeparator
			{
				Layout.fillWidth: true
			}

			Item
			{
				Layout.fillWidth: true
				Layout.fillHeight: true

				ListView
				{
					id: channelList
					objectName: "favouritesChannelList"
					readonly property int scrollBarGutter:
						UiMetrics.scrollBarWidth

					anchors.fill: parent
					clip: true
					boundsBehavior: Flickable.StopAtBounds
					model: favouritesPane.currentModel
					reuseItems: true

					ScrollBar.vertical: DesktopScrollBar
					{
						policy: ScrollBar.AsNeeded
					}

					delegate: Rectangle
					{
						id: channelRow
						required property string name
						required property string nameDetail
						required property string channelType
						required property string channelIdentity
						required property url picon
						required property int favouriteNumber
						required property int index
						// Every tab shows the channel's Favourites number.
						readonly property int channelNumber: favouriteNumber >= 0
							? favouriteNumber + favouritesPane.controller.programmeOverlayNumberBase
							: -1
						readonly property bool active:
							favouritesPane.channelSession.activeChannelIdentity
								=== channelRow.channelIdentity
						// Channels no tuner can receive for this window are dimmed.
						readonly property bool available:
							favouritesPane.channelSession.availabilityRevision !== undefined
								&& favouritesPane.channelSession.channelAvailable !== undefined
								? favouritesPane.channelSession.availabilityRevision >= 0
									&& favouritesPane.channelSession.channelAvailable(
										channelRow.channelIdentity)
								: true
						readonly property color textColor: active
							? panel.palette.highlightedText
							: panel.palette.text

						width: ListView.view.width - channelList.scrollBarGutter
						height: UiMetrics.listRowHeight
						color: active
							? panel.palette.highlight
							: favouritesPane.controller.uiAlternatingRows && index % 2
								? panel.palette.alternateBase
								: panel.palette.base
						Accessible.role: Accessible.ListItem
						Accessible.name: (channelRow.channelNumber < 0
							? channelRow.name
							: qsTr("%1, %2").arg(
								channelRow.channelNumber).arg(channelRow.name))
							+ (channelRow.nameDetail ? ", " + channelRow.nameDetail : "")
						Accessible.selected: active

						HoverHandler
						{
							id: channelHover
							cursorShape: Qt.PointingHandCursor
						}

						ChannelProgrammeToolTip
						{
							objectName: "channelProgrammeToolTip"
							controller: favouritesPane.controller
							channelIdentity: channelRow.channelIdentity
							hovered: channelHover.hovered && !channelList.moving
						}

						TapHandler
						{
							acceptedButtons: Qt.LeftButton
							onTapped:
							{
								channelList.currentIndex = channelRow.index
								channelList.forceActiveFocus()
								favouritesPane.channelSession.selectChannel(
									channelRow.channelIdentity)
							}
						}

						TapHandler
						{
							acceptedButtons: Qt.RightButton
							onTapped:
							{
								channelMenu.channelIdentity = channelRow.channelIdentity
								channelMenu.channelName = channelRow.name
								channelMenu.popup()
							}
						}

						RowLayout
						{
							objectName: "channelRowContent"
							anchors.fill: parent
							spacing: 4
							opacity: channelRow.available ? 1 : 0.45

							Label
							{
								Layout.preferredWidth: 32
								text: channelRow.channelNumber >= 0 ? channelRow.channelNumber : ""
								horizontalAlignment: Text.AlignRight
								color: channelRow.textColor
								opacity: 0.72
							}

							Item
							{
								Layout.preferredWidth: 48
								Layout.fillHeight: true
								objectName: "channelIcon"

								Image
								{
									anchors.fill: parent
									anchors.margins: 2
									source: channelRow.picon
									sourceSize.width: 44
									sourceSize.height: Math.max(
										1,
										UiMetrics.listRowHeight - 4)
									fillMode: Image.PreserveAspectFit
									asynchronous: true
									cache: false
									visible: source.toString().length > 0
								}

								Label
								{
									anchors.fill: parent
									visible: channelRow.picon.toString().length === 0
									text: channelRow.channelType === "Radio"
										? "📻"
										: "📺"
									horizontalAlignment: Text.AlignHCenter
									verticalAlignment: Text.AlignVCenter
									color: channelRow.textColor
								}
							}

							Label
							{
								Layout.fillWidth: true
								text: channelRow.name
								elide: Text.ElideRight
								color: channelRow.textColor
							}
						}

						Label
						{
							visible: channelRow.nameDetail.length > 0
							Layout.maximumWidth: channelRow.width * 0.4
							text: channelRow.nameDetail
							textFormat: Text.PlainText
							elide: Text.ElideRight
							font.pixelSize: Math.round(Qt.application.font.pixelSize * 0.85)
							color: channelRow.textColor
							opacity: 0.8
						}

					}

					Label
					{
						anchors.centerIn: parent
						width: parent.width - 32
						visible: channelList.count === 0
						text: favouritesPane.showAllChannels || searchField.text.length > 0
							? qsTr("No matching channels")
							: favouritesPane.currentBouquetIndex >= 0
								? qsTr("This bouquet is empty. Add channels in the Bouquet Editor.")
								: qsTr("No favourites. Add channels in Channel Editor.")
						horizontalAlignment: Text.AlignHCenter
						wrapMode: Text.WordWrap
						opacity: 0.65
					}
				}

				ToolButton
				{
					anchors.top: parent.top
					anchors.right: parent.right
					width: 20
					height: 22
					z: 3
					visible: !favouritesPane.showAllChannels
						&& favouritesPane.controller.favouritesSearchMode
							=== "scrollbar"
					text: favouritesPane.scrollbarSearchExpanded ? "×" : "⌕"
					font.pixelSize: 14
					Accessible.name: favouritesPane.scrollbarSearchExpanded
						? qsTr("Close favourites search")
						: qsTr("Search favourites")
					onClicked:
					{
						favouritesPane.scrollbarSearchExpanded =
							!favouritesPane.scrollbarSearchExpanded
						if (favouritesPane.scrollbarSearchExpanded)
						{
							searchField.forceActiveFocus()
						}
						else
						{
							searchField.clear()
						}
					}
					ToolTip.visible: hovered
					ToolTip.text: qsTr("Search favourites")
				}
			}

			TextField
			{
				id: searchField
				Layout.fillWidth: true
				Layout.leftMargin: 6
				Layout.rightMargin: 6
				Layout.topMargin: 4
				visible: favouritesPane.showAllChannels
					|| favouritesPane.controller.favouritesSearchMode === "always"
					|| (favouritesPane.controller.favouritesSearchMode
							=== "scrollbar"
						&& favouritesPane.scrollbarSearchExpanded)
				placeholderText: favouritesPane.showAllChannels
					? qsTr("Search all channels")
					: favouritesPane.currentBouquetIndex >= 0
						? qsTr("Search %1").arg(favouritesPane.currentTab.title)
						: qsTr("Search favourites")
				selectByMouse: true
				onTextChanged: favouritesPane.setSearch(text)
			}

			// One tab per list; scrolls sideways when there are many bouquets.
			ListView
			{
				id: tabBar
				objectName: "channelPaneTabs"
				readonly property real tabWidth: Math.max(
					UiMetrics.listRowHeight + 8,
					width / Math.max(1, count))
				Layout.fillWidth: true
				Layout.leftMargin: 6
				Layout.rightMargin: 6
				Layout.topMargin: 4
				Layout.bottomMargin: 4
				Layout.preferredHeight: UiMetrics.listRowHeight + 6
				orientation: ListView.Horizontal
				clip: true
				spacing: 2
				boundsBehavior: Flickable.StopAtBounds
				model: favouritesPane.tabs
				currentIndex: favouritesPane.currentTabIndex

				WheelHandler
				{
					acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
					onWheel: event =>
					{
						const delta = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
						tabBar.contentX = Math.max(
							0,
							Math.min(
								tabBar.contentWidth - tabBar.width,
								tabBar.contentX - delta / 2))
					}
				}

				delegate: ToolButton
				{
					id: tabButton
					required property var modelData
					required property int index

					width: tabBar.tabWidth
					height: tabBar.height
					checkable: true
					checked: index === favouritesPane.currentTabIndex
					text: modelData.icon.length > 0 || modelData.symbol.length > 0 ? "" : modelData.label
					Accessible.name: modelData.title
					onClicked: favouritesPane.selectTab(modelData.key)
					ToolTip.visible: hovered && favouritesPane.hasBouquets
					ToolTip.text: modelData.title

					BouquetIcon
					{
						anchors.centerIn: parent
						width: parent.width - 8
						height: parent.height - 8
						visible: tabButton.text.length === 0
						source: tabButton.modelData.icon
						symbol: tabButton.modelData.symbol
						color: tabButton.palette.buttonText
					}
				}
			}
		}
	}

	Menu
	{
		id: channelMenu
		property string channelIdentity: ""
		property string channelName: ""

		MenuItem
		{
			text: qsTr("★ Favourites")
			checkable: true
			checked: favouritesPane.controller.bouquetEditor.revision >= 0
				&& favouritesPane.controller.bouquetEditor.bouquetContains(0, channelMenu.channelIdentity)
			onTriggered: favouritesPane.setChannelInList(0, channelMenu.channelIdentity, checked)
		}

		Menu
		{
			id: addToBouquetMenu
			title: qsTr("Bouquets")
			enabled: favouritesPane.hasBouquets

			Instantiator
			{
				model: favouritesPane.bouquets
				delegate: MenuItem
				{
					required property var modelData
					required property int index
					text: modelData.displayName
					checkable: true
					checked: favouritesPane.controller.bouquetEditor.revision >= 0
						&& favouritesPane.controller.bouquetEditor.bouquetContains(
							index + 1,
							channelMenu.channelIdentity)
					onTriggered: favouritesPane.setChannelInList(
						index + 1,
						channelMenu.channelIdentity,
						checked)
				}
				onObjectAdded: (index, object) => addToBouquetMenu.insertItem(index, object)
				onObjectRemoved: (index, object) => addToBouquetMenu.removeItem(object)
			}
		}

		MenuItem
		{
			text: favouritesPane.currentBouquetIndex >= 0
				? qsTr("Remove from %1").arg(favouritesPane.currentTab.title)
				: ""
			visible: favouritesPane.currentBouquetIndex >= 0
			height: visible ? implicitHeight : 0
			onTriggered: favouritesPane.setChannelInList(
				favouritesPane.currentBouquetIndex + 1,
				channelMenu.channelIdentity,
				false)
		}

		MenuItem
		{
			text: qsTr("Open Bouquet Editor")
			onTriggered: favouritesPane.favouritesEditorRequested()
		}
	}

	Item
	{
		anchors.top: parent.top
		anchors.topMargin: favouritesPane.edgeTopInset
		anchors.bottom: parent.bottom
		anchors.bottomMargin: favouritesPane.bottomRevealInset
		anchors.right: parent.right
		width: UiMetrics.edgeRevealWidth
		visible: favouritesPane.paneEnabled
			&& !favouritesPane.transientRevealBlocked

		HoverHandler
		{
			id: edgeHover
			onHoveredChanged:
			{
				if (hovered)
				{
					favouritesPane.transientUiRequested()
					favouritesPane.revealed = true
				}
				else
				{
					favouritesPane.settleReveal()
				}
			}
		}
	}
}
