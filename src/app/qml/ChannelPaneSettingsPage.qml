import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SettingsPageScrollView
{
	id: page
	required property var draft

	function valueIndex(options, value)
	{
		return Math.max(0, options.findIndex(option => option.value === value))
	}

	component Heading: Label
	{
		Layout.fillWidth: true
		Layout.leftMargin: 16
		Layout.rightMargin: 16
		Layout.topMargin: 8
		font.bold: true
	}

	component Note: Label
	{
		Layout.fillWidth: true
		Layout.leftMargin: 16
		Layout.rightMargin: 16
		wrapMode: Text.WordWrap
		opacity: 0.75
	}

	component Option: CheckBox
	{
		Layout.fillWidth: true
		Layout.leftMargin: 16
		Layout.rightMargin: 16
	}

	ColumnLayout
	{
		width: page.availableWidth
		spacing: 8

		Label
		{
			Layout.fillWidth: true
			Layout.margins: 16
			Layout.bottomMargin: 0
			text: qsTr("Channel pane")
			font.pixelSize: 18
			font.bold: true
		}

		Note
		{
			text: qsTr("The channel pane at the right of the viewer lists your favourites, your bouquets and all channels. Create bouquets and choose their icons in the Bouquet Editor.")
		}

		Option
		{
			text: qsTr("Show the channel pane")
			checked: page.draft.channelPaneEnabled
			onClicked: page.draft.channelPaneEnabled = checked
		}

		Heading
		{
			text: qsTr("Tabs")
		}

		Note
		{
			text: qsTr("The tabs at the bottom of the pane switch between the lists: Favourites on the left, then one tab per bouquet, and All channels on the right.")
		}

		Option
		{
			text: qsTr("Show the ★ Favourites tab")
			checked: page.draft.channelPaneFavouritesTab
			onClicked: page.draft.channelPaneFavouritesTab = checked
		}

		Note
		{
			Layout.leftMargin: 48
			text: qsTr("Your favourites list, which numbers the channels. Without bouquets this tab is always shown.")
		}

		Option
		{
			text: qsTr("Show the All channels tab")
			checked: page.draft.channelPaneAllChannelsTab
			onClicked: page.draft.channelPaneAllChannelsTab = checked
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 12

			Label
			{
				text: qsTr("Open with")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 240
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("The tab used last"), value: "last" },
					{ label: qsTr("Favourites"), value: "favourites" },
					{ label: qsTr("The first bouquet"), value: "first" },
					{ label: qsTr("All channels"), value: "channels" }
				]
				currentIndex: page.valueIndex(model, page.draft.channelPaneStartTab)
				onActivated: page.draft.channelPaneStartTab = currentValue
			}
		}

		Heading
		{
			text: qsTr("Search")
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 12

			Label
			{
				text: qsTr("Search field in Favourites and bouquets")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 240
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("Always visible"), value: "always" },
					{ label: qsTr("Button on scroll bar"), value: "scrollbar" },
					{ label: qsTr("Off"), value: "hidden" }
				]
				currentIndex: page.valueIndex(model, page.draft.favouritesSearchMode)
				onActivated: page.draft.favouritesSearchMode = currentValue
			}
		}

		Note
		{
			text: qsTr("All channels always shows its search field.")
		}

		Heading
		{
			text: qsTr("Channel numbers")
		}

		RowLayout
		{
			Layout.fillWidth: true
			Layout.leftMargin: 16
			Layout.rightMargin: 16
			spacing: 12

			Label
			{
				text: qsTr("Numbering")
			}

			SettingsComboBox
			{
				Layout.preferredWidth: 180
				textRole: "label"
				valueRole: "value"
				model:
				[
					{ label: qsTr("Start at 1"), value: 1 },
					{ label: qsTr("Start at 0"), value: 0 }
				]
				currentIndex: page.valueIndex(model, page.draft.programmeOverlayNumberBase)
				onActivated: page.draft.programmeOverlayNumberBase = currentValue
			}
		}

		Note
		{
			text: qsTr("Channels are numbered by their place in Favourites. Every tab shows these numbers, and the number keys select channels by them.")
		}

		Option
		{
			text: qsTr("Wrap around at the end of the list with + and −")
			checked: page.draft.programmeOverlayLooping
			onClicked: page.draft.programmeOverlayLooping = checked
		}

		Note
		{
			text: qsTr("+ and − step through the list of the tab that is open, or through Favourites while All channels is open.")
		}

		Item
		{
			Layout.fillHeight: true
		}
	}
}
