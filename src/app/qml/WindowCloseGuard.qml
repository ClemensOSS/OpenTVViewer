import QtQml

QtObject
{
	// Windows not created yet are null.
	required property var windows

	function closeWindows()
	{
		for (const window of windows)
		{
			if (!window || !window.visible)
			{
				continue
			}
			window.close()
			if (window.visible)
			{
				window.raise()
				window.requestActivate()
				return false
			}
		}
		return true
	}
}
