pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// The Channel Search window's page for stream channels: import the bouquets
// of an Enigma2 receiver or a playlist file, scanning each stream once.
ColumnLayout
{
	id: page
	required property var controller
	readonly property var streamImport: controller.streamImport
	readonly property bool importing: streamImport.active

	// The chosen source: "receiver" or "playlist" for a new one, else the
	// id of an existing one.
	property string sourceChoice: "receiver"
	readonly property var existingSource:
	{
		const sources = streamImport.sources
		for (let index = 0; index < sources.length; ++index)
		{
			if (sources[index].id === sourceChoice)
			{
				return sources[index]
			}
		}
		return null
	}
	readonly property bool receiverMode: existingSource !== null
		? existingSource.kind === "enigma2"
		: sourceChoice === "receiver"
	// Chosen bouquet references, as {reference: true}.
	property var chosenBouquets: ({})
	readonly property int chosenBouquetCount: Object.keys(chosenBouquets).length
	// A new source is being imported; it is chosen once it exists.
	property int sourceCountBeforeImport: -1

	onSourceChoiceChanged: sourceCombo.currentIndex = sourceCombo.indexOfValue(sourceChoice)

	spacing: 0

	function sourceChoices()
	{
		const choices = [
			{ value: "receiver", text: qsTr("New Enigma2 receiver…") },
			{ value: "playlist", text: qsTr("New playlist file…") }
		]
		const sources = streamImport.sources
		for (let index = 0; index < sources.length; ++index)
		{
			choices.push({
				value: sources[index].id,
				text: qsTr("%1 (%2 channel(s))").arg(sources[index].name).arg(sources[index].channelCount)
			})
		}
		return choices
	}

	function showSource()
	{
		const source = existingSource
		nameField.text = source !== null ? source.name : ""
		hostField.text = source !== null ? source.host : ""
		webPortField.value = source !== null && source.webPort > 0 ? source.webPort : 80
		streamPortField.value = source !== null && source.streamPort > 0 ? source.streamPort : 8001
		playlistField.text = source !== null ? source.playlistPath : ""
		createBouquetsCheck.checked = source !== null ? source.createsBouquets : true
		const chosen = {}
		if (source !== null)
		{
			for (let index = 0; index < source.bouquets.length; ++index)
			{
				chosen[source.bouquets[index]] = true
			}
		}
		chosenBouquets = chosen
		if (source !== null && source.kind === "enigma2" && source.host.length > 0)
		{
			streamImport.loadReceiverBouquets(source.host, webPortField.value)
		}
	}

	function setBouquetChosen(reference, chosen)
	{
		const updated = Object.assign({}, chosenBouquets)
		if (chosen)
		{
			updated[reference] = true
		}
		else
		{
			delete updated[reference]
		}
		chosenBouquets = updated
	}

	function startImport()
	{
		const sourceId = existingSource !== null ? existingSource.id : ""
		sourceCountBeforeImport = sourceId.length === 0 ? streamImport.sources.length : -1
		if (receiverMode)
		{
			const bouquets = []
			const available = streamImport.receiverBouquets
			for (let index = 0; index < available.length; ++index)
			{
				if (chosenBouquets[available[index].reference] === true)
				{
					bouquets.push({ reference: available[index].reference, name: available[index].name })
				}
			}
			streamImport.importReceiver(sourceId, nameField.text, hostField.text,
				webPortField.value, streamPortField.value, bouquets, createBouquetsCheck.checked)
		}
		else
		{
			streamImport.importPlaylist(sourceId, nameField.text, playlistField.text.trim(),
				createBouquetsCheck.checked)
		}
	}

	Connections
	{
		target: page.streamImport

		function onSourcesChanged()
		{
			const sources = page.streamImport.sources
			if (page.sourceCountBeforeImport >= 0 && sources.length > page.sourceCountBeforeImport)
			{
				page.sourceCountBeforeImport = -1
				page.sourceChoice = sources[sources.length - 1].id
			}
			sourceCombo.currentIndex = sourceCombo.indexOfValue(page.sourceChoice)
		}

		function onReceiverBouquetsChanged()
		{
			if (nameField.text.length === 0 && page.streamImport.receiverName.length > 0)
			{
				nameField.text = page.streamImport.receiverName
			}
			// A new receiver starts with its first TV bouquet chosen.
			const available = page.streamImport.receiverBouquets
			if (page.existingSource === null && page.chosenBouquetCount === 0 && available.length > 0
				&& !page.streamImport.loadingBouquets)
			{
				page.setBouquetChosen(available[0].reference, true)
			}
		}
	}

	FileDialog
	{
		id: playlistDialog
		title: qsTr("Choose a playlist")
		nameFilters: [qsTr("Playlists (*.m3u *.m3u8)"), qsTr("All files (*)")]
		onAccepted: playlistField.text = decodeURIComponent(selectedFile.toString().replace(/^file:\/\//, ""))
	}

	GridLayout
	{
		Layout.fillWidth: true
		Layout.leftMargin: 16
		Layout.rightMargin: 16
		Layout.topMargin: 12
		columns: 2
		columnSpacing: 10
		rowSpacing: 8
		enabled: !page.importing

		Label
		{
			text: qsTr("Source")
		}

		ComboBox
		{
			id: sourceCombo
			objectName: "streamSourceCombo"
			Layout.fillWidth: true
			textRole: "text"
			valueRole: "value"
			model: page.sourceChoices()
			onActivated:
			{
				page.sourceChoice = currentValue
				page.showSource()
			}
			Component.onCompleted: currentIndex = indexOfValue(page.sourceChoice)
		}

		Label
		{
			text: qsTr("Name")
		}

		TextField
		{
			id: nameField
			objectName: "streamSourceNameField"
			Layout.fillWidth: true
			placeholderText: page.receiverMode
				? qsTr("Receiver name, e.g. living room")
				: qsTr("Playlist name")
		}

		Label
		{
			visible: page.receiverMode
			text: qsTr("Address")
		}

		RowLayout
		{
			visible: page.receiverMode
			Layout.fillWidth: true
			spacing: 8

			TextField
			{
				id: hostField
				objectName: "streamHostField"
				Layout.fillWidth: true
				placeholderText: qsTr("e.g. 192.168.1.20 or receiver.local")
				onAccepted: loadBouquetsButton.clicked()
			}

			Label
			{
				text: qsTr("Web port")
			}

			SpinBox
			{
				id: webPortField
				from: 1
				to: 65535
				value: 80
				editable: true
				textFromValue: value => value.toString()
				valueFromText: text => parseInt(text)
			}

			Label
			{
				text: qsTr("Stream port")
			}

			SpinBox
			{
				id: streamPortField
				from: 1
				to: 65535
				value: 8001
				editable: true
				textFromValue: value => value.toString()
				valueFromText: text => parseInt(text)
			}
		}

		Label
		{
			visible: page.receiverMode
			Layout.alignment: Qt.AlignTop
			Layout.topMargin: 6
			text: qsTr("Bouquets")
		}

		ColumnLayout
		{
			visible: page.receiverMode
			Layout.fillWidth: true
			spacing: 4

			RowLayout
			{
				Layout.fillWidth: true

				Button
				{
					id: loadBouquetsButton
					text: qsTr("Load Bouquets")
					enabled: hostField.text.trim().length > 0 && !page.streamImport.loadingBouquets
					onClicked: page.streamImport.loadReceiverBouquets(hostField.text, webPortField.value)
				}

				BusyIndicator
				{
					Layout.preferredWidth: 24
					Layout.preferredHeight: 24
					running: page.streamImport.loadingBouquets
					visible: running
				}

				Label
				{
					Layout.fillWidth: true
					text: page.streamImport.receiverError.length > 0
						? qsTr("The receiver did not answer: %1").arg(page.streamImport.receiverError)
						: page.streamImport.receiverBouquets.length > 0
							? qsTr("%1 of %2 bouquets chosen")
								.arg(page.chosenBouquetCount)
								.arg(page.streamImport.receiverBouquets.length)
							: qsTr("Reads the receiver's TV and radio bouquets through OpenWebif.")
					wrapMode: Text.WordWrap
					opacity: 0.75
				}
			}

			Frame
			{
				Layout.fillWidth: true
				Layout.preferredHeight: Math.min(150, bouquetList.contentHeight + topPadding + bottomPadding)
				visible: page.streamImport.receiverBouquets.length > 0
				padding: 2

				ListView
				{
					id: bouquetList
					anchors.fill: parent
					clip: true
					boundsBehavior: Flickable.StopAtBounds
					model: page.streamImport.receiverBouquets

					ScrollBar.vertical: ScrollBar
					{
						policy: ScrollBar.AsNeeded
					}

					delegate: CheckDelegate
					{
						id: bouquetRow
						required property var modelData
						width: ListView.view.width
						height: 30
						text: modelData.radio && !modelData.name.toLowerCase().includes("radio")
							? qsTr("%1 (radio)").arg(modelData.name)
							: modelData.name
						checked: page.chosenBouquets[modelData.reference] === true
						onToggled: page.setBouquetChosen(modelData.reference, checked)
					}
				}
			}
		}

		Label
		{
			visible: !page.receiverMode
			text: qsTr("File")
		}

		RowLayout
		{
			visible: !page.receiverMode
			Layout.fillWidth: true

			TextField
			{
				id: playlistField
				objectName: "streamPlaylistField"
				Layout.fillWidth: true
				placeholderText: qsTr("An M3U or M3U8 playlist, e.g. from OpenWebif")
			}

			Button
			{
				text: qsTr("Choose…")
				onClicked: playlistDialog.open()
			}
		}

		Item
		{
			width: 1
			height: 1
		}

		CheckBox
		{
			id: createBouquetsCheck
			Layout.fillWidth: true
			checked: true
			text: page.receiverMode
				? qsTr("Make each imported bouquet a bouquet here")
				: qsTr("Make the playlist a bouquet here")
		}

		Label
		{
			Layout.columnSpan: 2
			Layout.fillWidth: true
			text: qsTr("Each stream is opened once to store its PIDs, so channels switch faster. The receiver uses one of its tuners for each stream in turn, about two seconds each. Channels are updated while they play.")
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

		Button
		{
			text: qsTr("Remove Source")
			visible: page.existingSource !== null
			enabled: !page.importing
			onClicked: removeDialog.open()
		}

		Item
		{
			Layout.fillWidth: true
		}

		Button
		{
			objectName: "streamImportButton"
			text: page.importing ? qsTr("Stop") : qsTr("Import and Scan")
			enabled: page.importing
				|| (page.receiverMode
					? hostField.text.trim().length > 0 && page.chosenBouquetCount > 0
					: playlistField.text.trim().length > 0)
			onClicked:
			{
				if (page.importing)
				{
					page.streamImport.cancel()
					return
				}
				page.startImport()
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
		to: Math.max(1, page.streamImport.total)
		value: page.streamImport.progress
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
			text: page.streamImport.status
			elide: Text.ElideRight
		}

		Label
		{
			text: qsTr("%1 / %2 streams").arg(page.streamImport.progress).arg(page.streamImport.total)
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
			text: qsTr("Scanned streams")
			font.bold: true
		}

		Label
		{
			text: page.streamImport.results.length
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
		model: page.streamImport.results
		onCountChanged: positionViewAtEnd()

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
			height: 34

			contentItem: RowLayout
			{
				spacing: 8

				Label
				{
					Layout.preferredWidth: 20
					text: resultRow.modelData.scanned ? "✓" : "✗"
					color: resultRow.modelData.scanned ? "#43a047" : "#e53935"
					font.bold: true
				}

				Label
				{
					Layout.preferredWidth: 42
					text: resultRow.modelData.type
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
					Layout.preferredWidth: 260
					text: resultRow.modelData.scanned
						? (resultRow.modelData.video
							? qsTr("Video, %1 audio track(s)").arg(resultRow.modelData.audio)
							: qsTr("%1 audio track(s)").arg(resultRow.modelData.audio))
						: resultRow.modelData.message
					elide: Text.ElideRight
					opacity: 0.7
				}
			}
		}
	}

	Dialog
	{
		id: removeDialog
		anchors.centerIn: parent
		implicitWidth: 440
		modal: true
		title: qsTr("Remove Source")
		standardButtons: Dialog.Ok | Dialog.Cancel

		contentItem: Label
		{
			text: qsTr("Remove %1, its channels and the bouquets its imports made?")
				.arg(page.existingSource !== null ? page.existingSource.name : "")
			wrapMode: Text.WordWrap
		}

		onAccepted:
		{
			if (page.streamImport.removeSource(page.existingSource.id))
			{
				page.sourceChoice = "receiver"
				sourceCombo.currentIndex = 0
				page.showSource()
			}
		}
	}
}
