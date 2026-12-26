import QtQuick
import QtQuick.Dialogs
import QtTest
import OpenTVViewerTests

TestCase
{
	name: "DesktopFolderDialog"
	when: windowShown

	DesktopFolderDialog
	{
		id: picker
		options: FolderDialog.DontUseNativeDialog
	}

	function test_selectFolder()
	{
		const parentFolder = Qt.resolvedUrl("fixtures/folder-picker")
		const leaf = Qt.resolvedUrl("fixtures/folder-picker/leaf")
		picker.currentFolder = parentFolder
		picker.open()
		tryCompare(picker, "visible", true)
		tryCompare(picker, "selectedFolder", leaf)
		picker.currentFolder = leaf
		tryCompare(picker, "selectedFolder", leaf)
		picker.close()
	}
}
