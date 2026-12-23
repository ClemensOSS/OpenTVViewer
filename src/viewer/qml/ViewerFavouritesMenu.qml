import QtQuick

// The Favourites menu. Without bouquets it lists the favourite channels;
// with bouquets it lists Favourites and the bouquets, each with a submenu
// of its channels.
ViewerChannelMenu
{
	id: favouritesMenu

	bouquetMenu: ViewerChannelMenu
	{
		controller: favouritesMenu.controller
		session: favouritesMenu.session
		channelEntries: []
		onChannelActivated: favouritesMenu.dismiss()
	}
}
