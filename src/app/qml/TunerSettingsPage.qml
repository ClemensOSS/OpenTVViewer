pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft
	readonly property var adapters: controller.adapters
	readonly property int tunerIndex: tunerSelectionList.currentIndex
	readonly property var tuner: tunerIndex >= 0 && tunerIndex < adapters.length
		? adapters[tunerIndex]
		: null
	readonly property bool satelliteTuner: tuner !== null && tuner.satellite === true
	readonly property string connection: tuner !== null
		? optionValue(tunerIndex, "connection")
		: "own"
	readonly property int followedTuner: tuner !== null
		? optionValue(tunerIndex, "connectionTuner")
		: -1
	readonly property int setupTuner: tuner !== null ? setupTunerOf(tunerIndex) : -1
	readonly property bool followsSetup: tuner !== null && setupTuner !== tunerIndex
	readonly property string distribution: setupTuner >= 0
		? optionValue(setupTuner, "distribution")
		: "diseqc"
	readonly property bool singleCable: distribution !== "diseqc"
	readonly property var followCandidates: tuner !== null
		? followCandidatesOf(tunerIndex)
		: []
	readonly property var satellites: draft.satelliteImportPath.length > 0
		? draft.satellites
		: controller.satellites
	readonly property string warningColor: "#d32f2f"
	contentHeight: content.implicitHeight

	// The index of a value in a combo box model of {label, value} entries.
	// Unlike ComboBox.indexOfValue, it follows model changes.
	function indexOfOption(options, value)
	{
		return options.findIndex(option => option.value === value)
	}

	function optionValue(tuner, name)
	{
		return draft.tunerOptionValue(tuner, name)
	}

	function tunerName(tuner)
	{
		return tuner >= 0 && tuner < adapters.length
			? adapters[tuner].displayName
			: qsTr("Unknown tuner")
	}

	function isOwnCable(tuner)
	{
		return tuner >= 0
			&& tuner < adapters.length
			&& optionValue(tuner, "connection") === "own"
	}

	// Like TunerSettings: the followed tuner's setup applies when it has its
	// own cable, otherwise the tuner's own setup.
	function setupTunerOf(tuner)
	{
		if (optionValue(tuner, "connection") === "own")
		{
			return tuner
		}
		const followed = optionValue(tuner, "connectionTuner")
		return followed !== tuner && isOwnCable(followed) ? followed : tuner
	}

	function cableOwnerOf(tuner)
	{
		return optionValue(tuner, "connection") === "shared"
			? setupTunerOf(tuner)
			: tuner
	}

	function followCandidatesOf(tuner)
	{
		const candidates = []
		for (let index = 0; index < adapters.length; ++index)
		{
			if (index !== tuner
				&& adapters[index].satellite === true
				&& isOwnCable(index))
			{
				candidates.push(index)
			}
		}
		return candidates
	}

	function followersOf(tuner)
	{
		const followers = []
		for (let index = 0; index < adapters.length; ++index)
		{
			if (index !== tuner
				&& optionValue(index, "connection") !== "own"
				&& optionValue(index, "connectionTuner") === tuner)
			{
				followers.push(index)
			}
		}
		return followers
	}

	function distributionName(distribution)
	{
		return distribution === "unicable" ? qsTr("Unicable")
			: distribution === "jess" ? qsTr("JESS")
			: qsTr("DiSEqC")
	}

	function userBandText(tuner)
	{
		return qsTr("user band %1, %2 MHz")
			.arg(optionValue(tuner, "userBand"))
			.arg(optionValue(tuner, "userBandFrequency"))
	}

	// The inputs a tuner's satellites use, in input order.
	function usedInputs(tuner, distribution)
	{
		const inputs = controller.satelliteInputs(distribution)
		const used = new Set()
		for (const satellite of satellites)
		{
			const input = controller.satelliteInputName(
				draft.diseqcPortValue(tuner, satellite.position),
				distribution)
			if (input !== "Disabled")
			{
				used.add(input)
			}
		}
		return inputs.filter(input => used.has(input))
	}

	function summary(tuner)
	{
		const adapter = adapters[tuner]
		if (adapter.satellite !== true)
		{
			return adapter.deliverySystems.length > 0
				? qsTr("%1 is not supported yet").arg(
					adapter.deliverySystems.join(", "))
				: qsTr("Not a satellite tuner")
		}
		if (!draft.tunerEnabledValue(tuner))
		{
			return qsTr("Disabled")
		}
		const setup = setupTunerOf(tuner)
		const distribution = optionValue(setup, "distribution")
		const band = distribution !== "diseqc" ? " · " + userBandText(tuner) : ""
		const connection = optionValue(tuner, "connection")
		if (connection !== "own")
		{
			if (setup === tuner)
			{
				return qsTr("Follows no tuner")
			}
			return (connection === "shared"
				? qsTr("Shares the cable of %1")
				: qsTr("Set up like %1")).arg(tunerName(setup)) + band
		}
		if (distribution !== "diseqc")
		{
			return distributionName(distribution) + band
		}
		const inputs = usedInputs(tuner, distribution)
		if (inputs.length === 0)
		{
			return qsTr("Own cable · no satellites")
		}
		if (inputs.length === 1 && inputs[0] === "Direct")
		{
			return qsTr("Own cable · direct LNB")
		}
		return qsTr("Own cable · DiSEqC %1").arg(
			inputs.map(input => input === "Direct" ? qsTr("direct") : input)
				.join(", "))
	}

	// What keeps the staged setup of a tuner from being applied, if anything.
	function problem(tuner)
	{
		if (adapters[tuner].satellite !== true)
		{
			return ""
		}
		const connection = optionValue(tuner, "connection")
		if (connection !== "own")
		{
			const followers = followersOf(tuner)
			if (followers.length > 0)
			{
				return qsTr("%1 follows this tuner, so this tuner needs its own cable.")
					.arg(followers.map(index => tunerName(index)).join(", "))
			}
			const followed = optionValue(tuner, "connectionTuner")
			if (followed < 0 || followed >= adapters.length || followed === tuner)
			{
				return qsTr("Choose the tuner this tuner follows.")
			}
			if (!isOwnCable(followed))
			{
				return qsTr("%1 does not have its own cable. Choose a tuner that has one.")
					.arg(tunerName(followed))
			}
		}
		const distribution = optionValue(setupTunerOf(tuner), "distribution")
		if (distribution === "diseqc")
		{
			return ""
		}
		const band = optionValue(tuner, "userBand")
		if (band > controller.userBandCount(distribution))
		{
			return qsTr("%1 has no user band %2.")
				.arg(distributionName(distribution))
				.arg(band)
		}
		if (!draft.tunerEnabledValue(tuner))
		{
			return ""
		}
		const cable = cableOwnerOf(tuner)
		for (let index = 0; index < adapters.length; ++index)
		{
			if (index !== tuner
				&& adapters[index].satellite === true
				&& draft.tunerEnabledValue(index)
				&& cableOwnerOf(index) === cable
				&& optionValue(setupTunerOf(index), "distribution") !== "diseqc"
				&& optionValue(index, "userBand") === band)
			{
				return qsTr("%1 on the same cable also uses user band %2.")
					.arg(tunerName(index))
					.arg(band)
			}
		}
		return ""
	}

	function stageConnection(connection)
	{
		draft.stageTunerOption(tunerIndex, "connection", connection)
		if (connection !== "own"
			&& followCandidates.indexOf(followedTuner) < 0
			&& followCandidates.length > 0)
		{
			draft.stageTunerOption(tunerIndex, "connectionTuner", followCandidates[0])
		}
	}

	function stageUserBand(band)
	{
		const previousBand = optionValue(tunerIndex, "userBand")
		const frequency = optionValue(tunerIndex, "userBandFrequency")
		draft.stageTunerOption(tunerIndex, "userBand", band)
		const usualFrequency = controller.defaultUserBandFrequency(band)
		if (usualFrequency > 0
			&& frequency === controller.defaultUserBandFrequency(previousBand))
		{
			draft.stageTunerOption(tunerIndex, "userBandFrequency", usualFrequency)
		}
	}

	component SectionHeading: Label
	{
		Layout.fillWidth: true
		Layout.leftMargin: 16
		Layout.rightMargin: 16
		Layout.topMargin: 8
		font.pixelSize: 15
		font.bold: true
	}

	// Labels of the form rows, one width for all sections.
	component FormLabel: Label
	{
		Layout.minimumWidth: 90
	}

	component Note: Label
	{
		Layout.fillWidth: true
		Layout.leftMargin: 16
		Layout.rightMargin: 16
		wrapMode: Text.WordWrap
		opacity: 0.75
		visible: text.length > 0
	}

	ColumnLayout
	{
		id: content
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Tuners")
			font.pixelSize: 18
			font.bold: true
		}

		Note
		{
			text: qsTr("Enable the DVB frontends to use, and describe how each one is connected to the dish.")
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 8

			Frame
			{
				Layout.fillWidth: true
				padding: 1

				ListView
				{
					id: tunerSelectionList
					objectName: "tunerSelectionList"
					implicitHeight: Math.max(34, contentHeight)
					width: parent.width
					height: implicitHeight
					clip: true
					interactive: false
					model: page.adapters
					currentIndex: count > 0 ? 0 : -1

					delegate: ItemDelegate
					{
						id: tunerDelegate
						required property int index
						required property var modelData
						readonly property string problemText: page.problem(index)
						readonly property color textColor: highlighted
							? palette.highlightedText
							: palette.text

						width: ListView.view.width
						topPadding: 6
						bottomPadding: 6
						highlighted: ListView.isCurrentItem
						onClicked: tunerSelectionList.currentIndex = index

						contentItem: RowLayout
						{
							spacing: 8

							CheckBox
							{
								Layout.alignment: Qt.AlignVCenter
								checked: page.draft.tunerEnabledValue(tunerDelegate.index)
								Accessible.name: qsTr("Enable %1").arg(
									tunerDelegate.modelData.displayName)
								onClicked:
								{
									tunerSelectionList.currentIndex = tunerDelegate.index
									page.draft.stageTunerEnabled(tunerDelegate.index, checked)
								}
							}

							ColumnLayout
							{
								Layout.fillWidth: true
								spacing: 1

								Label
								{
									Layout.fillWidth: true
									text: qsTr("%1. %2")
										.arg(tunerDelegate.index + 1)
										.arg(tunerDelegate.modelData.displayName)
									color: tunerDelegate.textColor
									elide: Text.ElideRight
								}

								Label
								{
									Layout.fillWidth: true
									text: tunerDelegate.problemText.length > 0
										? tunerDelegate.problemText
										: page.summary(tunerDelegate.index)
									color: tunerDelegate.problemText.length > 0
										&& !tunerDelegate.highlighted
										? page.warningColor
										: tunerDelegate.textColor
									opacity: tunerDelegate.problemText.length > 0 ? 1 : 0.75
									font.pixelSize: Math.round(tunerDelegate.font.pixelSize * 0.9)
									elide: Text.ElideRight
								}
							}
						}
					}

					highlightMoveDuration: 0
					highlight: Rectangle
					{
						color: palette.highlight
					}
				}
			}

			Button
			{
				Layout.alignment: Qt.AlignTop
				text: qsTr("Detect Again")
				enabled: !page.draft.hasPendingChanges
				onClicked: page.controller.refreshAdapters()
				ToolTip.visible: hovered && !enabled
				ToolTip.text: qsTr("Apply or restore the pending changes first.")
			}
		}

		Note
		{
			visible: page.tuner === null
			text: qsTr("No DVB frontend detected.")
		}

		MenuSeparator
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.tuner !== null
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			visible: page.tuner !== null
			text: page.tuner !== null ? page.tuner.displayName : ""
			font.pixelSize: 18
			font.bold: true
			elide: Text.ElideRight
		}

		Note
		{
			text: page.tuner === null ? ""
				: [page.tuner.description, page.tuner.path]
					.filter(part => part.length > 0)
					.join("\n")
			wrapMode: Text.Wrap
		}

		Note
		{
			visible: page.tuner !== null && !page.satelliteTuner
			text: qsTr("Only satellite tuners can be used so far. Support for other delivery systems is planned.")
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			readonly property string problemText: page.tuner !== null
				? page.problem(page.tunerIndex)
				: ""
			visible: problemText.length > 0
			text: problemText
			color: page.warningColor
			wrapMode: Text.WordWrap
		}

		ColumnLayout
		{
			Layout.fillWidth: true
			spacing: 10
			visible: page.satelliteTuner

			SectionHeading
			{
				text: qsTr("Connection")
			}

			GridLayout
			{
				Layout.fillWidth: true
				Layout.leftMargin: 16
				Layout.rightMargin: 16
				columns: 2
				columnSpacing: 12
				rowSpacing: 8

				FormLabel
				{
					text: qsTr("Cable")
				}

				SettingsComboBox
				{
					Layout.fillWidth: true
					Layout.maximumWidth: 460
					textRole: "label"
					valueRole: "value"
					model:
					[
						{ label: qsTr("Its own cable"), value: "own" },
						{ label: qsTr("Shares a cable with another tuner (splitter)"), value: "shared" },
						{ label: qsTr("Its own cable, set up like another tuner"), value: "same" }
					]
					currentIndex: page.indexOfOption(model, page.connection)
					onActivated: page.stageConnection(currentValue)
				}

				FormLabel
				{
					visible: page.connection !== "own"
					text: qsTr("Follows")
				}

				SettingsComboBox
				{
					Layout.fillWidth: true
					Layout.maximumWidth: 460
					visible: page.connection !== "own"
					enabled: page.followCandidates.length > 0
					textRole: "label"
					valueRole: "value"
					model: page.followCandidates.map(index => ({
						label: page.tunerName(index),
						value: index
					}))
					currentIndex: page.indexOfOption(model, page.followedTuner)
					displayText: currentIndex >= 0
						? currentText
						: qsTr("No tuner has its own cable")
					onActivated: page.draft.stageTunerOption(
						page.tunerIndex,
						"connectionTuner",
						currentValue)
				}
			}

			Note
			{
				text: page.connection === "own"
					? qsTr("The tuner has a cable to the dish, multiswitch or single-cable distribution of its own.")
					: !page.followsSetup ? ""
					: page.connection === "same"
					? qsTr("The tuner has a cable of its own that reaches the same satellites in the same way as %1, for example a second output of a quad LNB. It uses the satellites, signal distribution and search bands of %1.")
						.arg(page.tunerName(page.setupTuner))
					: page.singleCable
					? qsTr("The tuner is connected through a splitter to the single cable of %1 and uses its satellites and signal distribution. Each tuner on a single cable needs a user band of its own.")
						.arg(page.tunerName(page.setupTuner))
					: qsTr("The tuner is connected through a splitter to the cable of %1, which powers the cable and selects the satellite input. Both tuners play at the same time only while they need the same satellite, polarisation and band; otherwise this tuner counts as busy.")
						.arg(page.tunerName(page.setupTuner))
			}

			SectionHeading
			{
				text: qsTr("Signal distribution")
			}

			GridLayout
			{
				Layout.fillWidth: true
				Layout.leftMargin: 16
				Layout.rightMargin: 16
				columns: 2
				columnSpacing: 12
				rowSpacing: 8

				FormLabel
				{
					text: qsTr("Type")
				}

				SettingsComboBox
				{
					Layout.fillWidth: true
					Layout.maximumWidth: 460
					enabled: !page.followsSetup && page.connection === "own"
					textRole: "label"
					valueRole: "value"
					model:
					[
						{ label: qsTr("Universal LNB, optionally with a DiSEqC switch"), value: "diseqc" },
						{ label: qsTr("Unicable (EN 50494)"), value: "unicable" },
						{ label: qsTr("JESS / Unicable II (EN 50607)"), value: "jess" }
					]
					currentIndex: page.indexOfOption(model, page.distribution)
					onActivated: page.draft.stageTunerOption(
						page.tunerIndex,
						"distribution",
						currentValue)
				}

				FormLabel
				{
					visible: page.singleCable
					text: qsTr("User band")
				}

				SpinBox
				{
					id: userBandBox
					visible: page.singleCable
					from: 1
					to: Math.max(
						page.controller.userBandCount(page.distribution),
						value)
					editable: true
					value: page.tuner !== null
						? page.optionValue(page.tunerIndex, "userBand")
						: 1
					onValueModified: page.stageUserBand(value)
				}

				FormLabel
				{
					visible: page.singleCable
					text: qsTr("Frequency")
				}

				RowLayout
				{
					visible: page.singleCable
					spacing: 8

					SpinBox
					{
						id: userBandFrequencyBox
						from: 950
						to: 2200
						editable: true
						value: page.tuner !== null
							? page.optionValue(page.tunerIndex, "userBandFrequency")
							: 950
						// Plain digits, as device labels write them.
						textFromValue: (number, locale) => number.toString()
						valueFromText: (text, locale) => parseInt(text, 10)
						onValueModified: page.draft.stageTunerOption(
							page.tunerIndex,
							"userBandFrequency",
							value)
					}

					Label
					{
						text: qsTr("MHz")
					}

					Button
					{
						readonly property int usualFrequency:
							page.controller.defaultUserBandFrequency(userBandBox.value)
						text: qsTr("Use %1 MHz").arg(usualFrequency)
						visible: usualFrequency > 0
						enabled: usualFrequency !== userBandFrequencyBox.value
						onClicked: page.draft.stageTunerOption(
							page.tunerIndex,
							"userBandFrequency",
							usualFrequency)
						ToolTip.visible: hovered
						ToolTip.text: qsTr("The frequency most devices use for user band %1")
							.arg(userBandBox.value)
					}
				}

				FormLabel
				{
					visible: page.singleCable
					text: qsTr("PIN")
				}

				RowLayout
				{
					visible: page.singleCable
					spacing: 8

					CheckBox
					{
						id: pinCheckBox
						text: qsTr("Protected")
						checked: page.tuner !== null
							&& page.optionValue(page.tunerIndex, "pin") >= 0
						onClicked: page.draft.stageTunerOption(
							page.tunerIndex,
							"pin",
							checked ? pinBox.value : -1)
					}

					SpinBox
					{
						id: pinBox
						enabled: pinCheckBox.checked
						from: 0
						to: 255
						editable: true
						value: page.tuner !== null
							? Math.max(0, page.optionValue(page.tunerIndex, "pin"))
							: 0
						onValueModified: page.draft.stageTunerOption(
							page.tunerIndex,
							"pin",
							value)
					}
				}
			}

			Note
			{
				text: page.followsSetup
					? qsTr("Set by %1.").arg(page.tunerName(page.setupTuner))
						+ (page.singleCable
							? " " + qsTr("The user band, its frequency and the PIN belong to this tuner.")
							: "")
					: page.distribution === "diseqc"
					? qsTr("For a single LNB, a multiswitch, or up to four LNBs on a DiSEqC 1.0 switch.")
					: qsTr("A single-cable distribution serves several tuners on one cable, each in a user band of its own. The installation manual or the device label lists the user bands and their frequencies.")
			}

			SectionHeading
			{
				text: qsTr("Satellites")
			}

			Note
			{
				text: page.followsSetup
					? qsTr("Uses the satellites of %1. Change them there.")
						.arg(page.tunerName(page.setupTuner))
					: qsTr("Choose the input that reaches each satellite, and the bands a channel search scans. Saved channels remain independent of the tuner.")
			}

			RowLayout
			{
				Layout.fillWidth: true
				Layout.leftMargin: 16
				Layout.rightMargin: 16
				spacing: 6
				visible: page.satellites.length > 0

				Label
				{
					Layout.fillWidth: true
					text: qsTr("Satellite")
					font.bold: true
				}

				Label
				{
					Layout.preferredWidth: 120
					text: page.distribution === "diseqc"
						? qsTr("Switch input")
						: qsTr("Position")
					font.bold: true
				}

				Repeater
				{
					model:
					[
						{ label: "H/L", tip: qsTr("Horizontal, low band") },
						{ label: "V/L", tip: qsTr("Vertical, low band") },
						{ label: "H/H", tip: qsTr("Horizontal, high band") },
						{ label: "V/H", tip: qsTr("Vertical, high band") }
					]

					delegate: Label
					{
						id: bandHeading
						required property var modelData

						Layout.preferredWidth: 38
						text: modelData.label
						horizontalAlignment: Text.AlignHCenter
						font.bold: true

						HoverHandler
						{
							id: bandHeadingHover
						}

						ToolTip.visible: bandHeadingHover.hovered
						ToolTip.text: bandHeading.modelData.tip
					}
				}
			}

			Repeater
			{
				model: page.satellites

				delegate: RowLayout
				{
					id: satelliteRow
					required property var modelData
					readonly property int position: modelData.position
					readonly property string input: page.setupTuner >= 0
						? page.controller.satelliteInputName(
							page.draft.diseqcPortValue(page.setupTuner, position),
							page.distribution)
						: "Disabled"

					Layout.fillWidth: true
					Layout.leftMargin: 16
					Layout.rightMargin: 16
					Layout.preferredHeight: 40
					spacing: 6
					enabled: !page.followsSetup && page.connection === "own"

					Label
					{
						Layout.fillWidth: true
						text: satelliteRow.modelData.name
						elide: Text.ElideRight
					}

					SettingsComboBox
					{
						Layout.preferredWidth: 120
						textRole: "label"
						valueRole: "value"
						model: [{ label: qsTr("Not connected"), value: "Disabled" }].concat(
							page.controller.satelliteInputs(page.distribution).map(input => ({
								label: input === "Direct" ? qsTr("Direct") : input,
								value: input
							})))
						currentIndex: Math.max(0, page.indexOfOption(model, satelliteRow.input))
						onActivated:
						{
							if (currentValue !== satelliteRow.input)
							{
								page.draft.stageDiseqcPort(
									page.tunerIndex,
									satelliteRow.position,
									currentValue)
							}
						}
						Accessible.name: qsTr("Input for %1").arg(satelliteRow.modelData.name)
					}

					Repeater
					{
						model:
						[
							"horizontalLow",
							"verticalLow",
							"horizontalHigh",
							"verticalHigh"
						]

						delegate: CheckBox
						{
							required property string modelData

							Layout.preferredWidth: 38
							Layout.alignment: Qt.AlignVCenter
							enabled: satelliteRow.input !== "Disabled"
							checked: page.draft.scanInputValue(
								page.setupTuner,
								satelliteRow.position,
								modelData)
							onClicked: page.draft.stageScanInput(
								page.tunerIndex,
								satelliteRow.position,
								modelData,
								checked)
						}
					}
				}
			}

			Note
			{
				visible: page.satellites.length === 0
				text: qsTr("No satellites are known yet. Import a satellite list under Satellite database.")
			}
		}

		Item
		{
			Layout.preferredHeight: 6
		}
	}
}
