import QtQuick
import QtQuick.Window
import QtTest
import "../src/app/qml" as App

TestCase
{
	name: "WindowCloseGuard"

	Component
	{
		id: guardComponent
		App.WindowCloseGuard {}
	}

	Component
	{
		id: editorComponent
		Window
		{
			property bool pendingChanges: false
			property int closeAttempts: 0
			onClosing: close =>
			{
				++closeAttempts
				close.accepted = !pendingChanges
			}
		}
	}

	function test_pendingEditorCancelsApplicationClose()
	{
		const first = createTemporaryObject(editorComponent, null, {visible: true})
		const pending = createTemporaryObject(editorComponent, null,
			{visible: true, pendingChanges: true})
		const last = createTemporaryObject(editorComponent, null, {visible: true})
		const hidden = createTemporaryObject(editorComponent, null, {pendingChanges: true})
		const guard = createTemporaryObject(guardComponent, null,
			{windows: [first, pending, last, hidden]})
		verify(!guard.closeWindows())
		verify(!first.visible)
		verify(pending.visible)
		verify(last.visible)
		compare(last.closeAttempts, 0)
		compare(hidden.closeAttempts, 0)

		// Cancelling the editor's warning must keep the application open.
		verify(!guard.closeWindows())
		compare(first.closeAttempts, 1)
		pending.pendingChanges = false
		verify(guard.closeWindows())
		verify(!pending.visible)
		verify(!last.visible)
		compare(hidden.closeAttempts, 0)
		verify(guard.closeWindows())
	}
}
