import QtQuick
import QtTest
import "../src/app/qml" as App

TestCase
{
	name: "SettingsDraft"

	Component
	{
		id: draftComponent
		App.SettingsDraft {}
	}

	function test_eachManagedFieldParticipatesInRestore()
	{
		const draft = createTemporaryObject(draftComponent, null, {controller: {}})
		verify(draft !== null)
		const applied = {}
		for (const name of draft.scalarSettingFields)
		{
			applied[name] = draft[name]
		}
		for (const name of draft.arraySettingFields)
		{
			applied[name] = draft[name].slice()
		}
		for (const name of draft.mapSettingFields)
		{
			applied[name] = Object.assign({}, draft[name])
		}
		draft.controller = applied
		draft.reset()
		verify(!draft.hasPendingChanges)
		for (const name of draft.scalarSettingFields)
		{
			const value = draft[name]
			draft[name] = typeof value === "boolean" ? !value
				: typeof value === "number" ? value + 1 : value + "-changed"
			verify(draft.hasPendingChanges, name)
			draft.reset()
			compare(draft[name], applied[name], name)
			verify(!draft.hasPendingChanges, name)
		}
		for (const name of draft.arraySettingFields)
		{
			draft[name] = draft[name].concat(["changed"])
			verify(draft.hasPendingChanges, name)
			draft.reset()
			verify(draft.arraysEqual(draft[name], applied[name]), name)
			verify(draft[name] !== applied[name], "Draft must own its array")
			verify(!draft.hasPendingChanges, name)
		}
		for (const name of draft.mapSettingFields)
		{
			draft[name] = Object.assign({}, draft[name], {changed: "debug"})
			verify(draft.hasPendingChanges, name)
			draft.reset()
			verify(draft.mapsEqual(draft[name], applied[name]), name)
			verify(draft[name] !== applied[name], "Draft must own its map")
			verify(!draft.hasPendingChanges, name)
		}
		for (const name of ["tunerStates", "diseqcPorts", "scanInputs", "tunerOptions"])
		{
			draft[name] = {changed: true}
			verify(draft.hasPendingChanges, name)
			draft.reset()
			verify(!draft.hasPendingChanges, name)
		}
		draft.removedSubtitleChoiceIds = ["channel"]
		verify(draft.hasPendingChanges)
		draft.reset()
		verify(!draft.hasPendingChanges)
		draft.satelliteImportPath = "/example/satellites.xml"
		verify(draft.hasPendingChanges)
		draft.reset()
		verify(!draft.hasPendingChanges)
	}
}
