import QtQuick
import QtTest
import OpenTVViewerTests as App

TestCase
{
	id: test
	name: "LicenseDialog"
	when: windowShown
	width: 640
	height: 480

	App.LicenseDialog
	{
		id: dialog
		controller: QtObject
		{
			function licenseDirectory() { return "" }
			function licenseDocuments()
			{
				return [{title: "Notices", text: "First document"},
					{title: "Licence", text: "Second document"}]
			}
		}
	}

	function test_selectDocument()
	{
		dialog.open()
		tryCompare(dialog, "opened", true)
		const picker = findChild(dialog.contentItem, "licenseDocumentPicker")
		const body = findChild(dialog.contentItem, "licenseText")
		verify(body.readOnly)
		compare(body.text, "First document")
		picker.currentIndex = 1
		compare(body.text, "Second document")
		dialog.close()
	}
}
