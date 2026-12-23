import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var controller
	required property var draft

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 10

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Display backend")
			font.pixelSize: 18
			font.bold: true
		}

		SettingsComboBox
		{
			Layout.preferredWidth: 300
			Layout.leftMargin: 16
			enabled: page.controller.qtPlatformSelectionSupported
			textRole: "label"
			valueRole: "value"
			model:
			[
				{ label: qsTr("XWayland"), value: "xwayland" },
				{ label: qsTr("Native Wayland"), value: "wayland" },
				{ label: qsTr("Automatic"), value: "automatic" }
			]
			currentIndex: page.draft.qtPlatformMode === "wayland"
				? 1
				: page.draft.qtPlatformMode === "automatic" ? 2 : 0
			onActivated: page.draft.qtPlatformMode = currentValue
		}

		Label
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			text: page.controller.qtPlatformSelectionSupported
				? qsTr("XWayland is the default and supports always-on-top through the X11 window manager. Native Wayland integrates directly with the compositor but does not expose always-on-top on GNOME. This setting takes effect after restart; QT_QPA_PLATFORM overrides it.")
				: qsTr("Display backend selection is not available on this operating system.")
			wrapMode: Text.WordWrap
			opacity: 0.75
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
