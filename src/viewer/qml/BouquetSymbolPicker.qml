pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Built-in symbols for a bouquet's icon, and a field for a short text of
// one's own. Emits symbolChosen and closes.
Popup
{
	id: picker
	// The longest own text, in characters; as BouquetEditor accepts.
	property int maximumLength: 3
	property bool canReset: false
	signal imageRequested()
	signal numberRequested()
	signal symbolChosen(string symbol)

	// Only symbols DejaVu Sans, Debian's default font, has, so they need no
	// emoji font and take the theme's text colour like the numbers.
	readonly property var groups: [
		{
			title: qsTr("Shapes"),
			symbols: ["★", "☆", "●", "○", "■", "□", "▲", "▼", "◆", "◇", "♥", "♦",
				"♣", "♠", "✚", "✖", "✱", "✦", "✪", "✿", "❖", "⬢"]
		},
		{
			title: qsTr("Numbers"),
			symbols: ["❶", "❷", "❸", "❹", "❺", "❻", "❼", "❽", "❾", "❿",
				"①", "②", "③", "④", "⑤", "⑥", "⑦", "⑧", "⑨", "⑩"]
		},
		{
			title: qsTr("Pictures"),
			symbols: ["▶", "♫", "☀", "☾", "☂", "✈", "⚑", "☎", "✉", "⌂", "☺",
				"♔", "♞", "⚡", "☘", "⚙", "✎", "⚓", "⚛", "⚖", "☮", "♻", "⚕", "✂", "♨"]
		}
	]

	padding: 10
	modal: false
	focus: true
	closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
	onOpened: ownText.text = ""

	function fits(symbol)
	{
		const length = [...symbol.trim()].length
		return length > 0 && length <= maximumLength
	}

	function choose(symbol)
	{
		const text = symbol.trim()
		if (!fits(text))
		{
			return
		}
		symbolChosen(text)
		close()
	}

	contentItem: ColumnLayout
	{
		spacing: 6

		RowLayout
		{
			Button
			{
				text: qsTranslate("BouquetEditorWindow", "Image…")
				onClicked:
				{
					picker.close()
					picker.imageRequested()
				}
			}

			Item { Layout.fillWidth: true }

			Button
			{
				objectName: "bouquetUseNumber"
				text: qsTranslate("BouquetEditorWindow", "Use Number")
				enabled: picker.canReset
				onClicked:
				{
					picker.close()
					picker.numberRequested()
				}
			}
		}

		Repeater
		{
			model: picker.groups

			delegate: ColumnLayout
			{
				id: group
				required property var modelData
				spacing: 2

				Label
				{
					text: group.modelData.title
					font.bold: true
				}

				GridLayout
				{
					columns: 12
					columnSpacing: 2
					rowSpacing: 2

					Repeater
					{
						model: group.modelData.symbols

						delegate: ToolButton
						{
							id: symbolButton
							required property string modelData
							objectName: "bouquetSymbol_" + modelData
							Layout.preferredWidth: 32
							Layout.preferredHeight: 32
							text: modelData
							font.pixelSize: 18
							onClicked: picker.choose(modelData)
						}
					}
				}
			}
		}

		Label
		{
			text: qsTr("Own text")
			font.bold: true
		}

		RowLayout
		{
			spacing: 4

			TextField
			{
				id: ownText
				objectName: "bouquetSymbolText"
				Layout.preferredWidth: 120
				placeholderText: qsTr("e.g. HD")
				maximumLength: 8
				onAccepted: picker.choose(text)
			}

			Button
			{
				text: qsTr("Use")
				enabled: picker.fits(ownText.text)
				onClicked: picker.choose(ownText.text)
			}

			Label
			{
				text: qsTr("At most %1 characters").arg(picker.maximumLength)
				opacity: 0.7
			}
		}
	}
}
