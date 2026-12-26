import QtQuick.Dialogs

FolderDialog
{
	// Qt Quick leaves Open disabled in folders with no child directories.
	function selectCurrentFolderIfEmpty()
	{
		if (visible && !selectedFolder.toString() && currentFolder.toString())
		{
			selectedFolder = currentFolder
		}
	}

	onVisibleChanged: selectCurrentFolderIfEmpty()
	onCurrentFolderChanged: selectCurrentFolderIfEmpty()
}
