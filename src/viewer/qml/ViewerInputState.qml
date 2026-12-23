import QtQml

QtObject
{
	required property bool windowActive
	required property bool videotextActive
	required property bool shortcutsOverlayActive
	required property bool textInputActive
	required property bool menuActive
	required property bool programmeInputActive

	readonly property bool viewerShortcutsEnabled:
		windowActive && !videotextActive && !shortcutsOverlayActive
			&& !textInputActive && !menuActive
	readonly property bool programmeShortcutsEnabled:
		viewerShortcutsEnabled && !programmeInputActive
}
