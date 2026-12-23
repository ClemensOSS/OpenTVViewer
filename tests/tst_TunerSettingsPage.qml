import QtQuick
import QtTest
import OpenTVViewerTests as App

TestCase
{
	name: "TunerSettingsPage"
	when: windowShown

	Component
	{
		id: controllerComponent
		QtObject
		{
			property int tunerConfigurationRevision: 0
			property var adapters: [
				{displayName: "Tuner A", description: "", path: "/a", deliverySystems: ["DVB-S2"], satellite: true},
				{displayName: "Tuner B", description: "", path: "/b", deliverySystems: ["DVB-S2"], satellite: true},
				{displayName: "Tuner C", description: "", path: "/c", deliverySystems: ["DVB-S2"], satellite: true},
				{displayName: "Cable", description: "", path: "/d", deliverySystems: ["DVB-C"], satellite: false}
			]
			property var satellites: [
				{name: "Astra 19.2E", position: 192},
				{name: "Hotbird 13.0E", position: 130}
			]
			property var options: ({
				"0/connection": "own", "0/distribution": "diseqc",
				"1/connection": "own", "1/distribution": "unicable",
				"1/userBand": 3, "1/userBandFrequency": 1680,
				"2/connection": "shared", "2/connectionTuner": 0, "2/distribution": "diseqc"
			})
			property var ports: ({"0/192": "A", "0/130": "B", "1/192": "A"})

			function tunerEnabled(tuner) { return true }
			function tunerOption(tuner, name)
			{
				const value = options[tuner + "/" + name]
				if (value !== undefined)
					return value
				return {connection: "own", connectionTuner: -1, distribution: "diseqc",
					userBand: 1, userBandFrequency: 1210, pin: -1}[name]
			}
			function satelliteDiseqcPort(tuner, position)
			{
				return ports[tuner + "/" + position] || "Disabled"
			}
			function satelliteScanInputEnabled(tuner, position, input) { return true }
			function userBandCount(distribution)
			{
				return distribution === "unicable" ? 8 : distribution === "jess" ? 32 : 0
			}
			function defaultUserBandFrequency(band)
			{
				return [1210, 1420, 1680, 2040, 984, 1020, 1056, 1092][band - 1] || 0
			}
			function satelliteInputs(distribution)
			{
				return distribution === "unicable" ? ["A", "B"]
					: distribution === "jess" ? ["1", "2", "3", "4"]
					: ["Direct", "A", "B", "C", "D"]
			}
			function satelliteInputName(port, distribution)
			{
				return satelliteInputs(distribution).indexOf(port) >= 0 ? port : "Disabled"
			}
		}
	}
	Component
	{
		id: draftComponent
		App.SettingsDraft {}
	}
	Component
	{
		id: pageComponent
		App.TunerSettingsPage {}
	}

	function createPage()
	{
		const controller = createTemporaryObject(controllerComponent, this)
		const draft = createTemporaryObject(draftComponent, this, {controller})
		const page = createTemporaryObject(pageComponent, this,
			{controller, draft, width: 700, height: 900})
		verify(page !== null)
		return {controller, draft, page, list: findChild(page, "tunerSelectionList")}
	}

	function test_summaries()
	{
		const {page} = createPage()
		compare(page.summary(0), "Own cable · DiSEqC A, B")
		compare(page.summary(1), "Unicable · user band 3, 1680 MHz")
		compare(page.summary(2), "Shares the cable of Tuner A")
		compare(page.summary(3), "DVB-C is not supported yet")
		compare(page.problem(0), "")
		compare(page.problem(2), "")
	}

	function test_followingPicksATunerWithItsOwnCable()
	{
		const {draft, page, list} = createPage()
		list.currentIndex = 1
		compare(page.followCandidates, [0])
		page.stageConnection("same")
		compare(draft.tunerOptionValue(1, "connection"), "same")
		compare(draft.tunerOptionValue(1, "connectionTuner"), 0)
		compare(page.setupTuner, 0)
		compare(page.distribution, "diseqc")
		page.stageConnection("own")
		compare(draft.tunerOptionValue(1, "connection"), "own")
	}

	function test_followedTunerMustKeepItsOwnCable()
	{
		const {draft, page, list} = createPage()
		list.currentIndex = 0
		page.stageConnection("shared")
		compare(page.problem(0), "Tuner C follows this tuner, so this tuner needs its own cable.")
		verify(page.problem(2).length > 0)
		draft.stageTunerOption(0, "connection", "own")
		compare(page.problem(0), "")
	}

	function test_userBandsOnOneCableMustDiffer()
	{
		const {draft, page} = createPage()
		draft.stageTunerOption(2, "connectionTuner", 1)
		draft.stageTunerOption(2, "userBand", 3)
		compare(page.problem(2), "Tuner B on the same cable also uses user band 3.")
		draft.stageTunerOption(2, "userBand", 4)
		compare(page.problem(2), "")
		compare(page.summary(2), "Shares the cable of Tuner B · user band 4, 1210 MHz")
		draft.stageTunerEnabled(2, false)
		draft.stageTunerOption(2, "userBand", 3)
		compare(page.problem(2), "")
	}

	function test_userBandChangeKeepsACustomFrequency()
	{
		const {draft, page, list} = createPage()
		list.currentIndex = 1
		page.stageUserBand(4)
		compare(draft.tunerOptionValue(1, "userBandFrequency"), 2040)
		draft.stageTunerOption(1, "userBandFrequency", 1500)
		page.stageUserBand(5)
		compare(draft.tunerOptionValue(1, "userBandFrequency"), 1500)
		draft.stageTunerOption(1, "userBand", 3)
		draft.stageTunerOption(1, "userBandFrequency", 1680)
		// Staging the applied values again leaves nothing pending.
		compare(Object.keys(draft.tunerOptions).length, 0)
	}
}
