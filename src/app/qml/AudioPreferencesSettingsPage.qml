pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft

	Binding
	{
		target: page.contentItem
		property: "interactive"
		when: preferenceList.dragging
		value: false
	}

	function movePreference(sourceIndex, targetIndex)
	{
		const visibleOrder = visiblePreferenceOrder()
		if (sourceIndex < 0
			|| sourceIndex >= visibleOrder.length
			|| targetIndex < 0
			|| targetIndex >= visibleOrder.length
			|| sourceIndex === targetIndex)
		{
			return
		}
		const updatedOrder = draft.audioPreferenceOrder.slice()
		const sourceOrderIndex = updatedOrder.indexOf(visibleOrder[sourceIndex])
		const targetOrderIndex = updatedOrder.indexOf(visibleOrder[targetIndex])
		const moved = updatedOrder.splice(sourceOrderIndex, 1)[0]
		updatedOrder.splice(targetOrderIndex, 0, moved)
		draft.audioPreferenceOrder = updatedOrder
		preferenceList.currentIndex = targetIndex
	}

	function visiblePreferenceOrder()
	{
		const visibleOrder = []
		for (const key of draft.audioPreferenceOrder)
		{
			const entry = preferenceEntry(key)
			if (preferenceScope.currentIndex === 0
				|| key === "fallback:any"
				|| entry.favouriteChannelCount > 0)
			{
				visibleOrder.push(key)
			}
		}
		return visibleOrder
	}

	function preferenceEntry(key)
	{
		for (const entry of controller.audioPreferenceEntries)
		{
			if (entry.key === key)
			{
				return entry
			}
		}
		return controller.audioPreferenceEntry(key)
	}

	ColumnLayout
	{
		width: page.availableWidth
		height: Math.max(page.availableHeight, implicitHeight)
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Audio preferences")
			font.pixelSize: 18
			font.bold: true
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Move formats and languages above “(Broadcaster preference)” to prefer them on every channel. Auto selection uses the first matching entry, while the fallback keeps broadcaster order.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 8

			Label
			{
				text: qsTr("Show tracks from:")
			}

			TabBar
			{
				id: preferenceScope
				objectName: "audioPreferenceScope"
				Layout.preferredWidth: 250
				currentIndex: 0
				onCurrentIndexChanged: preferenceList.currentIndex = -1

				TabButton
				{
					text: qsTr("Full list")
				}

				TabButton
				{
					text: qsTr("Favourites")
				}
			}

			Label
			{
				Layout.fillWidth: true
				readonly property var catalogue:
					page.preferenceEntry("fallback:any")
				readonly property int channelCount:
					preferenceScope.currentIndex === 0
						? catalogue.catalogueChannelCount
						: catalogue.catalogueFavouriteChannelCount
				readonly property int metadataCount:
					preferenceScope.currentIndex === 0
						? catalogue.channelCount
						: catalogue.favouriteChannelCount
				text: qsTr("%1 of %2 channels have audio metadata")
					.arg(metadataCount)
					.arg(channelCount)
				opacity: 0.7
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 8

			Rectangle
			{
				Layout.fillWidth: true
				Layout.fillHeight: true
				Layout.minimumHeight: 230
				color: page.palette.base
				border.color: page.palette.mid

				FontMetrics
				{
					id: metrics
					font: page.font
				}

				ReorderableListView
				{
					id: preferenceList
					objectName: "audioPreferenceList"
					anchors.fill: parent
					anchors.margins: 1
					rowHeight: Math.max(38, Math.ceil(metrics.height) + 14)
					scrollBarGutter: contentHeight > height ? UiMetrics.scrollBarWidth : 0
					onMoveRequested: (source, target) =>
					{
						page.movePreference(source, target)
						positionViewAtIndex(target, ListView.Contain)
					}
					model: page.controller.audioPreferenceEntries.length > 0
						? page.visiblePreferenceOrder()
						: []
					currentIndex: -1

					ScrollBar.vertical: DesktopScrollBar
					{
						policy: ScrollBar.AsNeeded
					}

					delegate: ItemDelegate
					{
						id: preferenceRow
						required property string modelData
						required property int index
						readonly property var entry:
							page.preferenceEntry(modelData)
						readonly property int channelCount:
							preferenceScope.currentIndex === 0
								? entry.channelCount
								: entry.favouriteChannelCount

						readonly property var dragPreviewData: ({
							label: entry.label,
							category: entry.category,
							availability: availabilityLabel.text
						})

						width: ListView.view.width - preferenceList.scrollBarGutter
						height: preferenceList.rowHeight
						leftPadding: 0
						highlighted: ListView.isCurrentItem
						opacity: preferenceList.dragSourceIndex === index
							? 0.55
							: channelCount > 0 ? 1.0 : 0.55
						onClicked: preferenceList.currentIndex = index

						contentItem: RowLayout
						{
							spacing: 8

							Label
							{
								Layout.preferredWidth: preferenceList.handleWidth
								Layout.fillHeight: true
								text: "⋮⋮"
								horizontalAlignment: Text.AlignHCenter
								verticalAlignment: Text.AlignVCenter
							}

							Label
							{
								Layout.fillWidth: true
								text: preferenceRow.entry.label
								leftPadding: 8
								verticalAlignment: Text.AlignVCenter
								elide: Text.ElideRight
								clip: false
							}

							Label
							{
								Layout.preferredWidth: 80
								text: preferenceRow.entry.category
								verticalAlignment: Text.AlignVCenter
								opacity: 0.7
								clip: false
							}

							Label
							{
								id: availabilityLabel
								Layout.preferredWidth: 90
								horizontalAlignment: Text.AlignRight
								verticalAlignment: Text.AlignVCenter
								text: preferenceRow.channelCount > 0
									? qsTr("%1 channels").arg(
										preferenceRow.channelCount)
									: qsTr("Unavailable")
								opacity: 0.7
								clip: false
							}
						}
					}

					dragPreview: RowLayout
					{
						spacing: 8

						Label
						{
							Layout.fillWidth: true
							leftPadding: 8
							text: preferenceList.previewData.label
							elide: Text.ElideRight
							font.bold: true
							color: page.palette.highlightedText
						}

						Label
						{
							Layout.preferredWidth: 80
							text: preferenceList.previewData.category
							elide: Text.ElideRight
							color: page.palette.highlightedText
						}

						Label
						{
							Layout.preferredWidth: 90
							horizontalAlignment: Text.AlignRight
							rightPadding: 8
							text: preferenceList.previewData.availability
							elide: Text.ElideRight
							color: page.palette.highlightedText
						}
					}
				}
			}

			ColumnLayout
			{
				Layout.alignment: Qt.AlignTop

				Button
				{
					Layout.preferredWidth: 42
					text: "↑"
					enabled: preferenceList.currentIndex > 0
					Accessible.name: qsTr("Move Up")
					ToolTip.visible: hovered
					ToolTip.text: qsTr("Move Up")
					onClicked: page.movePreference(
						preferenceList.currentIndex,
						preferenceList.currentIndex - 1)
				}

				Button
				{
					Layout.preferredWidth: 42
					text: "↓"
					enabled: preferenceList.currentIndex >= 0
						&& preferenceList.currentIndex
							< preferenceList.count - 1
					Accessible.name: qsTr("Move Down")
					ToolTip.visible: hovered
					ToolTip.text: qsTr("Move Down")
					onClicked: page.movePreference(
						preferenceList.currentIndex,
						preferenceList.currentIndex + 1)
				}
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.bottomMargin: 16
			text: qsTr("The entire stored channel list is analysed automatically at startup and after channel searches. Channels without cached stream metadata are filled when explicitly scanned or watched. Unavailable preferences remain saved so scans and imports do not rewrite your choices.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}
	}
}
