pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import QtQml.Models

ApplicationWindow {
	id: window
	required property var appController
	// The inspector's live capture, file inspection and analysis views.
	required property var inspector
	visible: false
	onClosing: close =>
	{
		close.accepted = closeGuard.closeWindows()
		if (close.accepted)
		{
			Qt.quit()
		}
	}
	WindowCloseGuard
	{
		id: closeGuard
		windows: [settingsWindow]
	}
	width: 1200
	height: 760
	minimumWidth: 900
	minimumHeight: 600
	title: qsTr("OpenTVViewer TS Inspector")
	property int focusedPid: -1
	property string selectedTreeItem: ""

	Binding
	{
		target: UiMetrics
		property: "density"
		value: window.appController.uiDensity
	}

	Binding
	{
		target: UiMetrics
		property: "separatorStyle"
		value: window.appController.uiSeparatorStyle
	}

	function openLiveAnalyzer(transponderIndex) {
		if (inspector.tuneTransponder(settingsWindow.tunerIndex, transponderIndex)) {
			focusedPid = -1
			selectedTreeItem = ""
			pageStack.currentIndex = 1
		}
	}

	function returnToTransponders() {
		if (inspector.liveCaptureActive)
			inspector.stopLiveCapture()
		pageStack.currentIndex = 0
	}

	function tunerSettingsChanged() {
		if (pageStack.currentIndex !== 0)
			returnToTransponders()
	}

	function focusPid(pid, synchronizeTree = true) {
		focusedPid = pid
		const index = inspector.pidRowForPid(pid)
		if (index >= 0) {
			pidList.positionViewAtIndex(index, ListView.Contain)
			pidList.savedContentY = pidList.contentY
		}
		if (!synchronizeTree)
			return
		const treeEntry = inspector.analyzerTreeEntryForPid(pid)
		if (treeEntry.valid) {
			const treeIndex = treeEntry.modelIndex
			selectedTreeItem = treeEntry.label
			analyzerTree.expandToIndex(treeIndex)
			Qt.callLater(function() {
				analyzerTreeSelection.setCurrentIndex(
					treeIndex,
					ItemSelectionModel.ClearAndSelect)
				analyzerTree.positionViewAtIndex(treeIndex, TableView.Contain)
			})
		}
	}

	component SortHeader: AbstractButton {
		id: sortHeader
		required property string sortColumn
		property string sortGroup: "pid"
		property real columnWidth: -1
		readonly property string activeColumn: sortGroup === "pid"
			? inspector.pidSortColumn
			: appController.transponderSortColumn
		readonly property bool ascending: sortGroup === "pid"
			? inspector.pidSortAscending
			: appController.transponderSortAscending
		Layout.preferredWidth: columnWidth
		Layout.fillWidth: columnWidth < 0
		Layout.fillHeight: true
		leftPadding: 6
		rightPadding: 6
		hoverEnabled: true
		onClicked: {
			if (sortGroup === "pid")
				inspector.sortPidRows(sortColumn)
			else
				appController.sortTransponders(sortColumn)
		}
		background: Rectangle {
			color: sortHeader.hovered ? sortHeader.palette.midlight : "transparent"
		}
		contentItem: RowLayout {
			spacing: 4
			Label {
				Layout.fillWidth: true
				text: sortHeader.text
				elide: Text.ElideRight
				font.bold: sortHeader.activeColumn === sortHeader.sortColumn
			}
			Label {
				visible: sortHeader.activeColumn === sortHeader.sortColumn
				text: sortHeader.ascending ? "▲" : "▼"
				font.pixelSize: 10
			}
		}
	}

	component VerticalDivider: Rectangle {
		Layout.preferredWidth: UiMetrics.dividerWidth
		Layout.fillHeight: true
		color: window.palette.mid
	}

	component DesktopSplitHandle: Item {
		id: desktopSplitHandle
		readonly property bool active:
			SplitHandle.hovered || SplitHandle.pressed
		implicitWidth: 6
		implicitHeight: 6

		Rectangle {
			anchors.horizontalCenter: parent.horizontalCenter
			width: 1
			height: parent.height
			color: desktopSplitHandle.active
				? window.palette.highlight
				: "black"
		}
	}

	SettingsWindow {
		id: settingsWindow
		controller: appController
		transientParent: null
		onTunerConfigurationChanged: window.tunerSettingsChanged()
	}

	LicenseDialog
	{
		id: licenseDialog
		controller: window.appController
	}

	header: ToolBar {
		RowLayout {
			anchors.fill: parent
			anchors.leftMargin: UiMetrics.contentMargin
			anchors.rightMargin: UiMetrics.contentMargin

			ToolButton {
				visible: pageStack.currentIndex === 1
				text: qsTr("‹ Back")
				onClicked: window.returnToTransponders()
			}
			Label {
				text: pageStack.currentIndex === 1
					? qsTr("Transport stream analyzer")
					: qsTr("OpenTVViewer")
				font.pixelSize: 20
				font.bold: true
			}

			Item { Layout.fillWidth: true }
			ToolButton
			{
				text: qsTr("Licences")
				onClicked: licenseDialog.open()
			}
			Button {
				text: qsTr("Settings")
				onClicked: {
					settingsWindow.showMaximized()
					settingsWindow.raise()
					settingsWindow.requestActivate()
				}
			}
		}
	}

	footer: Label {
		padding: 10
		text: appController.status
		background: Rectangle { color: palette.alternateBase }
	}

	StackLayout {
		id: pageStack
		anchors.fill: parent
		currentIndex: 0

		SplitView {
			orientation: Qt.Horizontal
			handle: DesktopSplitHandle {}

			Pane {
				SplitView.preferredWidth: 300
				SplitView.minimumWidth: 240

				ColumnLayout {
					anchors.fill: parent
					spacing: UiMetrics.sectionSpacing

					Label { text: qsTr("Satellite positions"); font.bold: true }
					ListView {
						id: satelliteList
						readonly property int scrollBarGutter:
							UiMetrics.scrollBarWidth
						Layout.fillWidth: true
						Layout.fillHeight: true
						clip: true
						model: appController.satellites
						spacing: 1
						ScrollBar.vertical: DesktopScrollBar {
							policy: ScrollBar.AsNeeded
						}

						delegate: Rectangle {
							id: satelliteRow
							required property var modelData
							required property int index
							readonly property bool selected:
								modelData.position === appController.selectedSatellitePosition
							width: ListView.view.width - satelliteList.scrollBarGutter
							height: 42
							radius: 3
							color: selected
								? window.palette.highlight
								: (window.appController.uiAlternatingRows && index % 2
									? window.palette.alternateBase
									: window.palette.base)
							border.width: selected ? 2 : 0
							border.color: window.palette.highlight

							RowLayout {
								anchors.fill: parent
								anchors.leftMargin: 8
								anchors.rightMargin: 8

								AbstractButton {
									Layout.fillWidth: true
									Layout.fillHeight: true
									onClicked: appController.selectSatellite(modelData.position)
									background: Item {}
									contentItem: Column {
										spacing: 2
										Label {
											width: parent.width
											text: modelData.name
											elide: Text.ElideRight
											font.bold: satelliteRow.selected
											color: satelliteRow.selected
												? window.palette.highlightedText
												: window.palette.text
										}
										Label {
											text: modelData.transponders + qsTr(" transponders")
											font.pixelSize: 10
											opacity: 0.8
											color: satelliteRow.selected
												? window.palette.highlightedText
												: window.palette.text
										}
									}
								}
							}
						}
					}
				}
			}

			Pane {
				SplitView.fillWidth: true

				ColumnLayout {
					anchors.fill: parent
					spacing: UiMetrics.sectionSpacing

					Label {
						text: qsTr("Transponders")
						font.pixelSize: 22
						font.bold: true
					}
					Label {
						Layout.fillWidth: true
						text: qsTr("Double-click a transponder to tune it and open the live analyzer.")
						wrapMode: Text.WordWrap
						opacity: 0.75
					}

					Rectangle {
						Layout.fillWidth: true
						Layout.preferredHeight: 30
						color: window.palette.alternateBase
						RowLayout {
							anchors.fill: parent
							anchors.leftMargin: 8
							anchors.rightMargin: 8
							spacing: 0
							SortHeader {
								sortGroup: "transponder"
								sortColumn: "frequencyKhz"
								columnWidth: 140
								text: qsTr("Frequency (MHz)")
							}
							VerticalDivider {}
							SortHeader {
								sortGroup: "transponder"
								sortColumn: "polarization"
								columnWidth: 80
								text: qsTr("Pol.")
							}
							VerticalDivider {}
							SortHeader {
								sortGroup: "transponder"
								sortColumn: "symbolRate"
								columnWidth: 140
								text: qsTr("Symbol rate (kS/s)")
							}
							VerticalDivider {}
							SortHeader {
								sortGroup: "transponder"
								sortColumn: "system"
								columnWidth: 100
								text: qsTr("System")
							}
							VerticalDivider {}
							SortHeader {
								sortGroup: "transponder"
								sortColumn: "modulation"
								columnWidth: 110
								text: qsTr("Modulation")
							}
							VerticalDivider {}
							SortHeader {
								sortGroup: "transponder"
								sortColumn: "fec"
								text: qsTr("FEC")
							}
							Item { Layout.preferredWidth: 14 }
						}
					}

					ListView {
						id: transponderList
						readonly property int scrollBarGutter:
							UiMetrics.scrollBarWidth
						Layout.fillWidth: true
						Layout.fillHeight: true
						clip: true
						model: appController.transponders
						ScrollBar.vertical: DesktopScrollBar {
							policy: ScrollBar.AsNeeded
						}

						delegate: Rectangle {
							id: transponderRow
							required property var modelData
							required property int index
							readonly property color textColor: ListView.isCurrentItem
								? window.palette.highlightedText
								: window.palette.text
							width: ListView.view.width - transponderList.scrollBarGutter
							height: 30
							color: ListView.isCurrentItem
								? window.palette.highlight
								: (window.appController.uiAlternatingRows && index % 2
									? window.palette.alternateBase
									: window.palette.base)

							RowLayout {
								anchors.fill: parent
								anchors.leftMargin: 8
								anchors.rightMargin: 8
								spacing: 0
								Label {
									Layout.preferredWidth: 140
									leftPadding: 6
									text: modelData.frequencyLabel
									color: transponderRow.textColor
								}
								VerticalDivider {}
								Label {
									Layout.preferredWidth: 80
									leftPadding: 6
									text: modelData.polarizationName
									color: transponderRow.textColor
								}
								VerticalDivider {}
								Label {
									Layout.preferredWidth: 140
									leftPadding: 6
									text: modelData.symbolRateLabel
									color: transponderRow.textColor
								}
								VerticalDivider {}
								Label {
									Layout.preferredWidth: 100
									leftPadding: 6
									text: modelData.systemName
									color: transponderRow.textColor
								}
								VerticalDivider {}
								Label {
									Layout.preferredWidth: 110
									leftPadding: 6
									text: modelData.modulationName
									color: transponderRow.textColor
								}
								VerticalDivider {}
								Label {
									Layout.fillWidth: true
									leftPadding: 6
									text: modelData.fecName
									color: transponderRow.textColor
								}
							}

							MouseArea {
								anchors.fill: parent
								onClicked: transponderList.currentIndex = index
								onDoubleClicked: {
									transponderList.currentIndex = index
									window.openLiveAnalyzer(index)
								}
							}
						}
					}

					Button {
						Layout.alignment: Qt.AlignRight
						text: qsTr("Tune and analyze selected")
						enabled: settingsWindow.tunerIndex >= 0 && transponderList.currentIndex >= 0
						onClicked: window.openLiveAnalyzer(transponderList.currentIndex)
					}
				}
			}
		}

		Pane {
			ColumnLayout {
				anchors.fill: parent
				spacing: UiMetrics.sectionSpacing

				RowLayout {
					Layout.fillWidth: true
					ColumnLayout {
						Layout.fillWidth: true
						Label {
							text: qsTr("PID statistics")
							font.pixelSize: 22
							font.bold: true
						}
						Label {
							Layout.fillWidth: true
							text: inspector.analyzerTitle
							elide: Text.ElideRight
							opacity: 0.75
						}
					}
					Label {
						visible: inspector.liveCaptureActive
							|| inspector.canRestartLiveCapture
						text: "●"
						color: inspector.liveCaptureActive
							? "#43a047"
							: "#d32f2f"
						font.pixelSize: 28
					}
					Button {
						visible: inspector.liveCaptureActive
						text: qsTr("Stop")
						onClicked: inspector.stopLiveCapture()
					}
					Button {
						visible: !inspector.liveCaptureActive
							&& inspector.canRestartLiveCapture
						text: qsTr("Start")
						onClicked: inspector.restartLiveCapture()
					}
				}

					SplitView {
						Layout.fillWidth: true
						Layout.fillHeight: true
						orientation: Qt.Horizontal
						handle: DesktopSplitHandle {}

						Pane {
						SplitView.preferredWidth: 320
						SplitView.minimumWidth: 220

						ColumnLayout {
							anchors.fill: parent
							Label {
								text: qsTr("Transport stream tree")
								font.bold: true
							}
							TreeView {
								id: analyzerTree
								property real savedContentY: 0
								readonly property int scrollBarGutter:
									UiMetrics.scrollBarWidth
								Layout.fillWidth: true
								Layout.fillHeight: true
								clip: true
								model: inspector.analyzerTreeModel
								animate: false
								alternatingRows: true
								selectionBehavior: TableView.SelectRows
								selectionMode: TableView.SingleSelection
								selectionModel: ItemSelectionModel {
									id: analyzerTreeSelection
									model: inspector.analyzerTreeModel
								}
								ScrollBar.vertical: DesktopScrollBar {
									policy: ScrollBar.AsNeeded
								}
								function restoreViewState() {
									if (rows <= 0)
										return
									expandRecursively(0, 2)
									for (let row = 0; row < rows; ++row) {
										const itemIndex = index(row, 0)
										if (model.data(itemIndex, Qt.DisplayRole)
											=== window.selectedTreeItem) {
											analyzerTreeSelection.setCurrentIndex(
												itemIndex,
												ItemSelectionModel.ClearAndSelect)
											break
										}
									}
									contentY = Math.max(
										0,
										Math.min(savedContentY, contentHeight - height))
								}
								delegate: TreeViewDelegate {
									id: treeRow
									implicitWidth:
										analyzerTree.width - analyzerTree.scrollBarGutter
									implicitHeight: 28
									contentItem: Label {
										text: treeRow.model.display
										elide: Text.ElideRight
										color: treeRow.model.observed === false
											? "#d32f2f"
											: treeRow.highlighted
												? window.palette.highlightedText
												: window.palette.text
									}
									onClicked: {
										window.selectedTreeItem = treeRow.model.display
										analyzerTreeSelection.setCurrentIndex(
											analyzerTree.index(treeRow.row, treeRow.column),
											ItemSelectionModel.ClearAndSelect)
										if (treeRow.model.pid !== undefined
											&& treeRow.model.pid >= 0)
											window.focusPid(treeRow.model.pid, false)
									}
								}
								Connections {
									target: inspector.analyzerTreeModel
									function onModelAboutToBeReset() {
										analyzerTree.savedContentY = analyzerTree.contentY
									}
									function onRowsInserted() {
										Qt.callLater(function() {
											analyzerTree.restoreViewState()
										})
									}
								}
							}
						}
					}

					Pane {
						SplitView.fillWidth: true

						ColumnLayout {
							anchors.fill: parent
							spacing: 0

							Rectangle {
								Layout.fillWidth: true
								Layout.preferredHeight: 30
								color: window.palette.alternateBase
								RowLayout {
									anchors.fill: parent
									anchors.leftMargin: 8
									anchors.rightMargin: 8
									spacing: 0
									SortHeader {
										columnWidth: 80
										text: qsTr("PID")
										sortColumn: "pid"
									}
									VerticalDivider {}
									SortHeader {
										columnWidth: 130
										text: qsTr("Packets")
										sortColumn: "packets"
									}
									VerticalDivider {}
									SortHeader {
										columnWidth: 130
										text: qsTr("Bitrate (kbit/s)")
										sortColumn: "bitrateKbps"
									}
									VerticalDivider {}
									SortHeader {
										columnWidth: 120
										text: qsTr("Share")
										sortColumn: "sharePercent"
									}
									VerticalDivider {}
									SortHeader {
										columnWidth: 160
										text: qsTr("Payload bytes")
										sortColumn: "payloadBytes"
									}
									VerticalDivider {}
									SortHeader {
										text: qsTr("Continuity errors")
										sortColumn: "continuityErrors"
									}
									Item { Layout.preferredWidth: 14 }
								}
							}
							ListView {
								id: pidList
								readonly property int scrollBarGutter:
									UiMetrics.scrollBarWidth
								property real savedContentY: 0
								Layout.fillWidth: true
								Layout.fillHeight: true
								clip: true
								model: inspector.pidTableModel
								currentIndex: -1
								highlightFollowsCurrentItem: false
								onMovementEnded: savedContentY = contentY
								ScrollBar.vertical: DesktopScrollBar {
									id: pidScrollBar
									policy: ScrollBar.AsNeeded
									onPressedChanged: {
										if (!pressed)
											pidList.savedContentY = pidList.contentY
									}
								}
								delegate: Rectangle {
									id: pidRow
									required property int pid
									required property var packets
									required property var bitrateKbps
									required property real sharePercent
									required property string shareLabel
									required property var payloadBytes
									required property var continuityErrors
									required property int index
									readonly property bool selected:
										pid === window.focusedPid
									readonly property color textColor: selected
										? window.palette.highlightedText
										: window.palette.text
									width: ListView.view.width - pidList.scrollBarGutter
									height: UiMetrics.listRowHeight
									color: selected
										? window.palette.highlight
										: window.appController.uiAlternatingRows && index % 2
											? window.palette.alternateBase
											: window.palette.base
									RowLayout {
										anchors.fill: parent
										anchors.leftMargin: 8
										anchors.rightMargin: 8
										spacing: 0
										Label {
											Layout.preferredWidth: 80
											leftPadding: 6
											text: pidRow.pid
											color: pidRow.textColor
										}
										VerticalDivider {}
										Label {
											Layout.preferredWidth: 130
											leftPadding: 6
											text: pidRow.packets
											color: pidRow.textColor
										}
										VerticalDivider {}
										Label {
											Layout.preferredWidth: 130
											leftPadding: 6
											text: pidRow.bitrateKbps
											color: pidRow.textColor
										}
										VerticalDivider {}
										Item {
											Layout.preferredWidth: 120
											Layout.fillHeight: true
											Rectangle {
												anchors.fill: parent
												anchors.leftMargin: 4
												anchors.rightMargin: 4
												anchors.topMargin: 5
												anchors.bottomMargin: 5
												color: window.palette.alternateBase
												radius: 2
												Rectangle {
													width: parent.width
														* Math.min(
															100,
															Math.max(0, pidRow.sharePercent))
														/ 100
													height: parent.height
													color: "#35d6dc"
													radius: 2
												}
												Label {
													anchors.centerIn: parent
													text: pidRow.shareLabel
													font.pixelSize: 11
													color: window.palette.text
												}
											}
										}
										VerticalDivider {}
										Label {
											Layout.preferredWidth: 160
											leftPadding: 6
											text: pidRow.payloadBytes
											color: pidRow.textColor
										}
										VerticalDivider {}
										Label {
											Layout.fillWidth: true
											leftPadding: 6
											text: pidRow.continuityErrors
											color: pidRow.textColor
										}
									}
									MouseArea {
										anchors.fill: parent
										onClicked: window.focusPid(pidRow.pid)
									}
								}
							}
						}
					}
				}
			}
		}
	}
}
