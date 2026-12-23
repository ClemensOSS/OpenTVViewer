pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

Window
{
	id: searchWindow
	required property var controller
	signal settingsRequested()

	width: 760
	height: 700
	minimumWidth: 640
	minimumHeight: 480
	visible: false
	title: qsTr("Channel Search")
	color: palette.window
	flags: Qt.Dialog
	modality: Qt.ApplicationModal

	readonly property var selectedTuner:
		tunerCombo.currentIndex >= 0 && tunerCombo.model[tunerCombo.currentIndex]
			? tunerCombo.model[tunerCombo.currentIndex]
			: null
	readonly property int selectedTunerIndex:
		selectedTuner !== null && selectedTuner.tunerIndex !== undefined
			? selectedTuner.tunerIndex
			: -1
	readonly property var selectedSatellite:
		satelliteCombo.currentIndex >= 0 && satelliteCombo.model[satelliteCombo.currentIndex]
			? satelliteCombo.model[satelliteCombo.currentIndex]
			: null
	readonly property int selectedSatellitePosition:
		selectedSatellite !== null
			&& selectedSatellite.position !== undefined
				? selectedSatellite.position
				: 0
	readonly property bool allSatellitesSelected:
		selectedSatellite !== null
			&& selectedSatellite.allSatellites === true
	property var transponderModel: []
	// A channel search or a stream import is running.
	readonly property bool busy: controller.channelSearch.active || controller.streamImport.active
	property int allSatelliteTransponderCount: 0

	function refreshTuners()
	{
		const previousTuner = selectedTunerIndex
		tunerCombo.model = controller.enabledTuners()
		tunerCombo.currentIndex = 0
		for (let index = 0; index < tunerCombo.model.length; ++index)
		{
			if (tunerCombo.model[index].tunerIndex === previousTuner)
			{
				tunerCombo.currentIndex = index
				break
			}
		}
		refreshSatellites()
	}

	function refreshSatellites()
	{
		const previousPosition = selectedSatellitePosition
		const previousAllSatellites = allSatellitesSelected
		const configuredSatellites = selectedTunerIndex >= 0
			? controller.satellitesForTuner(selectedTunerIndex)
			: []
		const model = []
		if (configuredSatellites.length > 0)
		{
			model.push(
				{
					"name": qsTr("All satellites"),
					"allSatellites": true
				})
			for (let index = 0; index < configuredSatellites.length; ++index)
			{
				model.push(configuredSatellites[index])
			}
		}
		satelliteCombo.model = model
		satelliteCombo.currentIndex = 0
		for (let index = 1;
			!previousAllSatellites && index < satelliteCombo.model.length;
			++index)
		{
			if (satelliteCombo.model[index].position === previousPosition)
			{
				satelliteCombo.currentIndex = index
				break
			}
		}
		refreshTransponders()
	}

	function refreshTransponders()
	{
		transponderModel =
			satelliteCombo.currentIndex >= 0 && !allSatellitesSelected
			? controller.transpondersForTunerSatellite(
				selectedTunerIndex,
				selectedSatellitePosition)
			: []
		allSatelliteTransponderCount = 0
		if (allSatellitesSelected)
		{
			for (let index = 1; index < satelliteCombo.model.length; ++index)
			{
				allSatelliteTransponderCount +=
					controller.transpondersForTunerSatellite(
						selectedTunerIndex,
						satelliteCombo.model[index].position).length
			}
		}
		fromTransponderCombo.currentIndex = transponderModel.length > 0 ? 0 : -1
		toTransponderCombo.currentIndex = transponderModel.length - 1
		singleTransponderCombo.currentIndex = transponderModel.length > 0 ? 0 : -1
	}

	function selectedTransponderIndices()
	{
		const indices = []
		if (scanModeCombo.currentIndex === 2)
		{
			if (singleTransponderCombo.currentIndex >= 0)
			{
				indices.push(
					transponderModel[singleTransponderCombo.currentIndex].sourceIndex)
			}
			return indices
		}

		let firstIndex = 0
		let lastIndex = transponderModel.length - 1
		if (scanModeCombo.currentIndex === 1)
		{
			firstIndex = Math.min(
				fromTransponderCombo.currentIndex,
				toTransponderCombo.currentIndex)
			lastIndex = Math.max(
				fromTransponderCombo.currentIndex,
				toTransponderCombo.currentIndex)
		}
		for (let index = firstIndex; index <= lastIndex; ++index)
		{
			indices.push(transponderModel[index].sourceIndex)
		}
		return indices
	}

	onVisibleChanged:
	{
		if (visible)
		{
			refreshTuners()
		}
	}

	onClosing: close =>
	{
		if (controller.channelSearch.active)
		{
			close.accepted = false
			controller.channelSearch.cancel()
		}
		if (controller.streamImport.active)
		{
			close.accepted = false
			controller.streamImport.cancel()
		}
	}

	Connections
	{
		target: searchWindow.controller

		function onAdaptersChanged()
		{
			searchWindow.refreshTuners()
		}

		function onTunerConfigurationChanged()
		{
			searchWindow.refreshTuners()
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
				text: qsTr("Channel Search")
				font.pixelSize: 20
				font.bold: true
			}

			Button
			{
				text: qsTr("Close")
				enabled: !searchWindow.busy
				onClicked: searchWindow.close()
			}
		}

		MenuSeparator
		{
			Layout.fillWidth: true
		}

		TabBar
		{
			id: searchTabs
			objectName: "channelSearchTabs"
			Layout.fillWidth: true
			Layout.leftMargin: 12
			Layout.rightMargin: 12
			Layout.topMargin: 8
			enabled: !searchWindow.busy

			TabButton
			{
				text: qsTr("Satellite")
			}

			TabButton
			{
				text: qsTr("Network Streams")
			}
		}

		StackLayout
		{
			Layout.fillWidth: true
			Layout.fillHeight: true
			currentIndex: searchTabs.currentIndex

			ColumnLayout
			{
				spacing: 0

				GridLayout
				{
					Layout.fillWidth: true
					Layout.leftMargin: 16
					Layout.rightMargin: 16
					Layout.topMargin: 12
					columns: 2
					columnSpacing: 10
					rowSpacing: 8

					Label
					{
						text: qsTr("Tuner")
					}

					ComboBox
					{
						id: tunerCombo
						Layout.fillWidth: true
						enabled: !searchWindow.controller.channelSearch.active
						textRole: "displayName"
						onActivated: searchWindow.refreshSatellites()
					}

					Label
					{
						text: qsTr("Satellite")
					}

					ComboBox
					{
						id: satelliteCombo
						Layout.fillWidth: true
						enabled: !searchWindow.controller.channelSearch.active
						textRole: "name"
						onActivated: searchWindow.refreshTransponders()
					}

					Label
					{
						text: qsTr("Scan")
					}

					ComboBox
					{
						id: scanModeCombo
						Layout.fillWidth: true
						enabled: !searchWindow.controller.channelSearch.active
							&& !searchWindow.allSatellitesSelected
						model:
						[
							qsTr("All transponders"),
							qsTr("Transponder range"),
							qsTr("Single transponder")
						]
					}

					Item
					{
						width: 1
						height: 1
					}

					CheckBox
					{
						id: clearOldChannelsCheck
						Layout.fillWidth: true
						enabled: !searchWindow.controller.channelSearch.active
						text: qsTr("Clear old channels on scanned satellites")
					}

					Label
					{
						visible: !searchWindow.allSatellitesSelected
							&& scanModeCombo.currentIndex === 1
						text: qsTr("From")
					}

					ComboBox
					{
						id: fromTransponderCombo
						Layout.fillWidth: true
						visible: !searchWindow.allSatellitesSelected
							&& scanModeCombo.currentIndex === 1
						enabled: !searchWindow.controller.channelSearch.active
						model: searchWindow.transponderModel
						textRole: "label"
					}

					Label
					{
						visible: !searchWindow.allSatellitesSelected
							&& scanModeCombo.currentIndex === 1
						text: qsTr("To")
					}

					ComboBox
					{
						id: toTransponderCombo
						Layout.fillWidth: true
						visible: !searchWindow.allSatellitesSelected
							&& scanModeCombo.currentIndex === 1
						enabled: !searchWindow.controller.channelSearch.active
						model: searchWindow.transponderModel
						textRole: "label"
					}

					Label
					{
						visible: !searchWindow.allSatellitesSelected
							&& scanModeCombo.currentIndex === 2
						text: qsTr("Transponder")
					}

					ComboBox
					{
						id: singleTransponderCombo
						Layout.fillWidth: true
						visible: !searchWindow.allSatellitesSelected
							&& scanModeCombo.currentIndex === 2
						enabled: !searchWindow.controller.channelSearch.active
						model: searchWindow.transponderModel
						textRole: "label"
					}

					Label
					{
						Layout.columnSpan: 2
						Layout.fillWidth: true
						text: clearOldChannelsCheck.checked
							? qsTr("Only channels on the satellite positions included in this search are cleared. Other satellites are preserved.")
							: qsTr("Found services update the channel list. Services that are temporarily unavailable are kept.")
						wrapMode: Text.WordWrap
						opacity: 0.75
					}
				}

				RowLayout
				{
					Layout.fillWidth: true
					Layout.leftMargin: 16
					Layout.rightMargin: 16
					Layout.topMargin: 8

					Label
					{
						Layout.fillWidth: true
						visible: tunerCombo.count === 0 || satelliteCombo.count === 0
						text: tunerCombo.count === 0
							? qsTr("No enabled tuner is available.")
							: qsTr("No satellite is configured for this tuner.")
						color: palette.mid
					}

					Button
					{
						visible: tunerCombo.count === 0 || satelliteCombo.count === 0
						text: qsTr("Open Settings")
						onClicked: searchWindow.settingsRequested()
					}

					Button
					{
						text: searchWindow.controller.channelSearch.active
							? qsTr("Stop")
							: qsTr("Start Search")
						enabled: searchWindow.controller.channelSearch.active
							|| (searchWindow.selectedTunerIndex >= 0
								&& searchWindow.selectedSatellite !== null
								&& (searchWindow.allSatellitesSelected
									? searchWindow.allSatelliteTransponderCount > 0
									: searchWindow.transponderModel.length > 0))
						onClicked:
						{
							if (searchWindow.controller.channelSearch.active)
							{
								searchWindow.controller.channelSearch.cancel()
								return
							}
							if (searchWindow.allSatellitesSelected)
							{
								searchWindow.controller.channelSearch.startAllSatellites(
									searchWindow.selectedTunerIndex,
									clearOldChannelsCheck.checked)
							}
							else
							{
								searchWindow.controller.channelSearch.start(
									searchWindow.selectedTunerIndex,
									searchWindow.selectedSatellitePosition,
									searchWindow.selectedTransponderIndices(),
									clearOldChannelsCheck.checked)
							}
						}
					}
				}

				ProgressBar
				{
					Layout.fillWidth: true
					Layout.leftMargin: 16
					Layout.rightMargin: 16
					Layout.topMargin: 10
					from: 0
					to: Math.max(1, searchWindow.controller.channelSearch.total)
					value: searchWindow.controller.channelSearch.progress
				}

				RowLayout
				{
					Layout.fillWidth: true
					Layout.leftMargin: 16
					Layout.rightMargin: 16
					Layout.topMargin: 4

					Label
					{
						Layout.fillWidth: true
						text: searchWindow.controller.channelSearch.status
						elide: Text.ElideRight
					}

					Label
					{
						text: qsTr("Signal")
						opacity: 0.7
					}

					Rectangle
					{
						id: signalMeter

						readonly property var signal: searchWindow.controller.channelSearch.signalQuality
						readonly property real fillFraction: signal.maximum > signal.minimum
							? Math.max(0.0, Math.min(
								1.0,
								(signal.value - signal.minimum) / (signal.maximum - signal.minimum)))
							: 0.0

						Layout.preferredWidth: 90
						Layout.preferredHeight: 10
						color: searchWindow.palette.mid
						border.color: searchWindow.palette.dark
						border.width: 1
						opacity: signal.available ? 1.0 : 0.4

						Rectangle
						{
							x: 1
							y: 1
							width: Math.max(
								0,
								(signalMeter.width - 2) * signalMeter.fillFraction)
							height: signalMeter.height - 2
							color: "#43a047"
						}
					}

					Label
					{
						Layout.preferredWidth: 84
						text: searchWindow.controller.channelSearch.signalQuality.text
						horizontalAlignment: Text.AlignRight
						opacity: searchWindow.controller.channelSearch.signalQuality.available ? 1.0 : 0.7
					}

					Label
					{
						text: qsTr("%1 / %2 transponders")
							.arg(searchWindow.controller.channelSearch.progress)
							.arg(searchWindow.controller.channelSearch.total)
						opacity: 0.7
					}
				}

				MenuSeparator
				{
					Layout.fillWidth: true
					Layout.topMargin: 10
				}

				RowLayout
				{
					Layout.fillWidth: true
					Layout.leftMargin: 12
					Layout.rightMargin: 12
					Layout.topMargin: 6

					Label
					{
						Layout.fillWidth: true
						text: qsTr("Found channels")
						font.bold: true
					}

					Label
					{
						text: searchWindow.controller.channelSearch.results.length
						opacity: 0.7
					}
				}

				ListView
				{
					id: resultList
					Layout.fillWidth: true
					Layout.fillHeight: true
					Layout.leftMargin: 12
					Layout.rightMargin: 12
					Layout.bottomMargin: 12
					clip: true
					boundsBehavior: Flickable.StopAtBounds
					model: searchWindow.controller.channelSearch.results

					ScrollBar.vertical: ScrollBar
					{
						policy: ScrollBar.AsNeeded
					}

					delegate: ItemDelegate
					{
						id: resultRow
						required property var modelData
						required property int index

						width: ListView.view.width
							- (resultList.contentHeight > resultList.height ? 14 : 0)
						height: 38
						highlighted: ListView.isCurrentItem
						onClicked: resultList.currentIndex = index

						contentItem: RowLayout
						{
							spacing: 8

							Label
							{
								Layout.preferredWidth: 42
								text: resultRow.modelData.channelType
								font.bold: true
							}

							Label
							{
								Layout.fillWidth: true
								text: resultRow.modelData.name
								elide: Text.ElideRight
							}

							Label
							{
								Layout.preferredWidth: 180
								text: resultRow.modelData.provider
								elide: Text.ElideRight
								opacity: 0.7
							}

							Label
							{
								Layout.preferredWidth: 20
								text: resultRow.modelData.encrypted ? "🔒" : ""
							}
						}
					}
				}
			}

			StreamImportPage
			{
				controller: searchWindow.controller
			}
		}
	}
}
