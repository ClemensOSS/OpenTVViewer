import QtQuick
import QtTest
import "../src/viewer/qml" as Viewer

TestCase
{
	name: "ViewerInputState"

	Viewer.ViewerInputState
	{
		id: state
		windowActive: true
		videotextActive: false
		shortcutsOverlayActive: false
		textInputActive: false
		menuActive: false
		programmeInputActive: false
	}

	function test_inputOwnership()
	{
		verify(state.viewerShortcutsEnabled)
		verify(state.programmeShortcutsEnabled)
		for (const owner of ["videotextActive", "shortcutsOverlayActive", "textInputActive", "menuActive"])
		{
			state[owner] = true
			verify(!state.viewerShortcutsEnabled, owner)
			verify(!state.programmeShortcutsEnabled, owner)
			state[owner] = false
			verify(state.viewerShortcutsEnabled)
		}
		state.programmeInputActive = true
		verify(state.viewerShortcutsEnabled)
		verify(!state.programmeShortcutsEnabled)
		state.programmeInputActive = false
		state.windowActive = false
		verify(!state.viewerShortcutsEnabled)
		verify(!state.programmeShortcutsEnabled)
	}
}
