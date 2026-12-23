import QtQuick

Rectangle
{
	id: entry
	required property string pageEntry
	color: "black"

	Canvas
	{
		anchors.fill: parent
		antialiasing: false
		property string pageEntry: entry.pageEntry

		onPaint:
		{
			const digitPatterns =
			[
				[14, 17, 19, 21, 25, 17, 14],
				[4, 12, 4, 4, 4, 4, 14],
				[14, 17, 1, 2, 4, 8, 31],
				[30, 1, 1, 14, 1, 1, 30],
				[2, 6, 10, 18, 31, 2, 2],
				[31, 16, 16, 30, 1, 1, 30],
				[14, 16, 16, 30, 17, 17, 14],
				[31, 1, 2, 4, 8, 8, 8],
				[14, 17, 17, 14, 17, 17, 14],
				[14, 17, 17, 15, 1, 1, 14]
			]
			const context = getContext("2d")
			context.reset()
			context.clearRect(0, 0, width, height)
			context.scale(width / 36, height / 10)
			context.fillStyle = "#00ff00"
			for (let characterIndex = 0;
				characterIndex < 3;
				++characterIndex)
			{
				const character = characterIndex < pageEntry.length
					? pageEntry[characterIndex]
					: "_"
				const characterX = characterIndex * 12
				if (character === "_")
				{
					context.fillRect(characterX + 1, 8, 10, 1)
					continue
				}
				const pattern = digitPatterns[Number(character)]
				for (let row = 0; row < pattern.length; ++row)
				{
					for (let column = 0; column < 5; ++column)
					{
						if (pattern[row] & (1 << (4 - column)))
						{
							context.fillRect(
								characterX + 1 + column * 2,
								row + 1,
								2,
								1)
						}
					}
				}
			}
		}

		onPageEntryChanged: requestPaint()
		onWidthChanged: requestPaint()
		onHeightChanged: requestPaint()
		Component.onCompleted: requestPaint()
	}
}
