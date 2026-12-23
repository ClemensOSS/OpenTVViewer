import QtQuick

// The Favourites menu. Without bouquets it lists the favourite channels;
// with bouquets it lists Favourites and the bouquets, each with a submenu
// of its channels.
ViewerChannelMenu
{
	id: favouritesMenu

	// Register the submenu with Qt so opening it keeps the parent menu open.
	// Our ListView supplies the visible rows in place of Qt's generated item.
	Component.onCompleted:
	{
		addMenu(bouquetMenu)
		itemAt(0).visible = false
	}

	bouquetMenu: ViewerChannelMenu
	{
		controller: favouritesMenu.controller
		session: favouritesMenu.session
		channelEntries: []
		onChannelActivated: favouritesMenu.dismiss()
	}
}
