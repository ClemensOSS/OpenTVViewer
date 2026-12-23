pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft
	property string pendingDisclaimerSetting: ""

	function requestDisclaimer(setting)
	{
		pendingDisclaimerSetting = setting
		disclaimerDialog.open()
	}

	Dialog
	{
		id: disclaimerDialog
		anchors.centerIn: parent
		implicitWidth: 520
		modal: true
		title: page.pendingDisclaimerSetting === "dvbapi"
			? qsTr("Descrambling Use and Responsibility")
			: qsTr("OSCam Use and Responsibility")
		closePolicy: Popup.CloseOnEscape
		standardButtons: Dialog.NoButton

		contentItem: ColumnLayout
		{
			spacing: 12

			Label
			{
				Layout.fillWidth: true
				text: page.pendingDisclaimerSetting === "dvbapi"
					? qsTr("Descrambling can provide access to encrypted television services. Use it only with subscriptions, servers, and content that you are legally authorized to use. You are solely responsible for complying with all applicable laws and agreements.")
					: qsTr("OSCam can access conditional-access systems and decrypt television services. Use it only with cards, subscriptions, servers, and content that you are legally authorized to use. You are solely responsible for complying with all applicable laws and agreements.")
				wrapMode: Text.WordWrap
			}

			CheckBox
			{
				id: responsibilityCheck
				Layout.fillWidth: true
				text: page.pendingDisclaimerSetting === "dvbapi"
					? qsTr("I understand and accept responsibility for my use of descrambling.")
					: qsTr("I understand and accept responsibility for my use of OSCam.")
				onCheckedChanged:
				{
					if (checked)
					{
						disclaimerError.visible = false
					}
				}
			}

			Label
			{
				id: disclaimerError
				Layout.fillWidth: true
				visible: false
				text: page.pendingDisclaimerSetting === "dvbapi"
					? qsTr("Accept responsibility before enabling descrambling.")
					: qsTr("Accept responsibility before enabling OSCam.")
				color: palette.accent
				wrapMode: Text.WordWrap
			}
		}

		footer: DialogButtonBox
		{
			Button
			{
				text: qsTr("Accept and Enable")
				DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
				onClicked:
				{
					if (!responsibilityCheck.checked)
					{
						disclaimerError.visible = true
						return
					}
					if (page.pendingDisclaimerSetting === "dvbapi")
					{
						page.draft.dvbApiDisclaimerAccepted = true
						page.draft.dvbApiEnabled = true
					}
					else if (page.pendingDisclaimerSetting === "autostart")
					{
						page.draft.oscamAutoStartDisclaimerAccepted = true
						page.draft.oscamAutoStartEnabled = true
					}
					disclaimerDialog.close()
				}
			}

			Button
			{
				text: qsTr("Cancel")
				DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
				onClicked: disclaimerDialog.close()
			}
		}

		onOpened:
		{
			responsibilityCheck.checked = false
			disclaimerError.visible = false
		}
		onClosed: page.pendingDisclaimerSetting = ""
	}

	Dialog
	{
		id: overwriteConfigurationDialog
		anchors.centerIn: parent
		implicitWidth: 500
		modal: true
		title: qsTr("Overwrite OSCam Configuration?")
		closePolicy: Popup.CloseOnEscape

		contentItem: Label
		{
			text: qsTr("One or more OSCam configuration files already exist. Overwrite oscam.conf, oscam.user, oscam.server, and oscam.dvbapi with the example configuration?")
			wrapMode: Text.WordWrap
		}

		footer: DialogButtonBox
		{
			Button
			{
				text: qsTr("Overwrite")
				DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
				onClicked:
				{
					page.controller.initializeOscamConfiguration(true)
					overwriteConfigurationDialog.close()
				}
			}

			Button
			{
				text: qsTr("Cancel")
				DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
				onClicked: overwriteConfigurationDialog.close()
			}
		}
	}

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Conditional access")
			font.pixelSize: 18
			font.bold: true
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Enable DVBAPI descrambling")
			checked: page.draft.dvbApiEnabled
			onClicked:
			{
				if (checked && !page.draft.dvbApiDisclaimerAccepted)
				{
					page.draft.dvbApiEnabled = false
					page.requestDisclaimer("dvbapi")
					return
				}
				page.draft.dvbApiEnabled = checked
				if (!checked)
				{
					page.draft.dvbApiDisclaimerAccepted = false
				}
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Encrypted services use the configured DVBAPI server. This works independently of OSCam automatic startup.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		GridLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.topMargin: 6
			columns: 2
			columnSpacing: 10
			rowSpacing: 6

			Label
			{
				text: qsTr("DVBAPI server")
				font.bold: true
			}

			TextField
			{
				Layout.fillWidth: true
				text: page.draft.dvbApiHost
				placeholderText: qsTr("127.0.0.1")
				selectByMouse: true
				onTextEdited: page.draft.dvbApiHost = text
			}

			Label
			{
				text: qsTr("Port")
				font.bold: true
			}

			TextField
			{
				Layout.preferredWidth: 130
				text: page.draft.dvbApiPort.toString()
				placeholderText: qsTr("17992")
				selectByMouse: true
				inputMethodHints: Qt.ImhDigitsOnly
				validator: IntValidator
				{
					bottom: 1
					top: 65535
				}
				onTextEdited: page.draft.dvbApiPort = Number(text)
			}
		}

		CheckBox
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.topMargin: 8
			text: qsTr("Start OSCam automatically with OpenTVViewer")
			checked: page.draft.oscamAutoStartEnabled
			onClicked:
			{
				if (checked && !page.draft.oscamAutoStartDisclaimerAccepted)
				{
					page.draft.oscamAutoStartEnabled = false
					page.requestDisclaimer("autostart")
					return
				}
				page.draft.oscamAutoStartEnabled = checked
				if (!checked)
				{
					page.draft.oscamAutoStartDisclaimerAccepted = false
				}
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("A viewer-owned OSCam child stops when OpenTVViewer exits. Leave this disabled when another OSCam instance provides DVBAPI.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		GridLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			columns: 2
			columnSpacing: 10
			rowSpacing: 6

			Label
			{
				text: qsTr("Executable")
				font.bold: true
			}

			TextField
			{
				Layout.fillWidth: true
				text: page.draft.oscamExecutable
				placeholderText: qsTr("oscam or /path/to/oscam")
				selectByMouse: true
				onTextEdited: page.draft.oscamExecutable = text
			}

			Label
			{
				text: qsTr("Configuration folder")
				font.bold: true
			}

			Label
			{
				Layout.fillWidth: true
				text: page.controller.oscamConfigDirectory
				wrapMode: Text.WrapAnywhere
				opacity: 0.75
			}
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16

			Button
			{
				text: qsTr("Open OSCam Web Interface")
				onClicked: page.controller.openOscamWebInterface()
			}

			Label
			{
				Layout.fillWidth: true
				text: page.controller.oscamWebInterfaceUrl
				elide: Text.ElideRight
				opacity: 0.75
			}
		}

		Button
		{
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: qsTr("Initialize Example OSCam Configuration")
			enabled: !page.draft.hasPendingChanges
			onClicked:
			{
				if (page.controller.oscamConfigurationExists())
				{
					overwriteConfigurationDialog.open()
				}
				else
				{
					page.controller.initializeOscamConfiguration(false)
				}
			}
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			Layout.bottomMargin: 16
			text: qsTr("No OSCam files are created automatically. Apply address and port changes before initializing. The optional initializer creates a loopback-only configuration using the applied DVBAPI port and a disabled fake reader. Existing configuration files are overwritten only after confirmation.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
