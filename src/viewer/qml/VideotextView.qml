pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope
{
	id: view
	required property var playbackModel
	property bool opacityControlVisible: false
	property bool active: true
	property int backgroundOpacity: 100
	property string pageEntry: ""
	property var pageHistory: []
	property var pageForwardHistory: []
	readonly property var headerPageLink:
	{
		const links = playbackModel.videotextLinks
		for (let index = 0; index < links.length; ++index)
		{
			const link = links[index]
			if (link.page === playbackModel.videotextPage
				&& link.y < 1.0 / 25.0)
			{
				return link
			}
		}
		return { x: 1.0 / 41.0, y: 0.0, width: 3.0 / 41.0,
			height: 1.0 / 25.0 }
	}
	signal closeRequested()
	signal opacityRequested()
	signal activationRequested()
	signal fullScreenToggleRequested()

	function appendHistory(history, page)
	{
		const updatedHistory = history.slice()
		if (updatedHistory.length === 0
			|| updatedHistory[updatedHistory.length - 1] !== page)
		{
			updatedHistory.push(page)
		}
		if (updatedHistory.length > 50)
		{
			updatedHistory.shift()
		}
		return updatedHistory
	}

	function openPage(page)
	{
		if (page < 100 || page > 899
			|| page === playbackModel.videotextPage)
		{
			return
		}
		pageHistory = appendHistory(
			pageHistory,
			playbackModel.videotextPage)
		pageForwardHistory = []
		playbackModel.selectVideotextPage(page)
	}

	function adjustPageNumber(offset)
	{
		openPage(Math.max(100, Math.min(
			899,
			playbackModel.videotextPage + offset)))
	}

	function goBack()
	{
		if (pageHistory.length === 0)
		{
			return
		}
		const updatedHistory = pageHistory.slice()
		const page = updatedHistory.pop()
		pageHistory = updatedHistory
		pageForwardHistory = appendHistory(
			pageForwardHistory,
			playbackModel.videotextPage)
		playbackModel.selectVideotextPage(page)
	}

	function goForward()
	{
		if (pageForwardHistory.length === 0)
		{
			return
		}
		const updatedForwardHistory = pageForwardHistory.slice()
		const page = updatedForwardHistory.pop()
		pageForwardHistory = updatedForwardHistory
		pageHistory = appendHistory(
			pageHistory,
			playbackModel.videotextPage)
		playbackModel.selectVideotextPage(page)
	}

	function enterDigit(digit)
	{
		if (!pageEntryTimer.running || pageEntry.length >= 3)
		{
			pageEntry = ""
		}
		pageEntry += digit.toString()
		if (pageEntry.length === 3)
		{
			const page = Number(pageEntry)
			if (page >= 100 && page <= 899)
			{
				openPage(page)
			}
			pageEntryTimer.stop()
			pageEntry = ""
			return
		}
		pageEntryTimer.restart()
	}

	Keys.priority: Keys.BeforeItem
	Keys.onPressed: event =>
	{
		if (event.key >= Qt.Key_0 && event.key <= Qt.Key_9)
		{
			view.enterDigit(event.key - Qt.Key_0)
		}
		else if (event.key === Qt.Key_Escape)
		{
			view.closeRequested()
		}
		else if (event.key === Qt.Key_Left)
		{
			view.goBack()
		}
		else if (event.key === Qt.Key_Right)
		{
			view.goForward()
		}
		else if (event.key === Qt.Key_Minus)
		{
			view.adjustPageNumber(-1)
		}
		else if (event.key === Qt.Key_Plus)
		{
			view.adjustPageNumber(1)
		}
		else if (event.key === Qt.Key_Backspace
			|| event.key === Qt.Key_Back)
		{
			view.goBack()
		}
		else if (event.key === Qt.Key_V)
		{
			view.activationRequested()
		}
		event.accepted = true
	}

	Timer
	{
		id: pageEntryTimer
		interval: 1500
		onTriggered: view.pageEntry = ""
	}

	Rectangle
	{
		anchors.fill: parent
		color: "transparent"

		Image
		{
			id: pageImage
			anchors.fill: parent
			anchors.margins: 8
			anchors.bottomMargin: controls.height + 14
			source: view.active && view.playbackModel.videotextPageReady
				? "image://videotext/" + view.playbackModel.viewerId + "/"
					+ view.playbackModel.videotextImageRevision
				: ""
			fillMode: Image.PreserveAspectFit
			smooth: false
			cache: false
		}

		Label
		{
			anchors.centerIn: pageImage
			visible: view.playbackModel.videotextAvailable
				&& !view.playbackModel.videotextPageReady
			text: qsTr("Waiting for page %1…").arg(
				view.playbackModel.videotextPage)
			color: "white"
			font.pixelSize: 18
		}

		MouseArea
		{
			anchors.fill: parent
			acceptedButtons: Qt.AllButtons
			onPressed: mouse =>
			{
				view.forceActiveFocus()
				mouse.accepted = true
			}
			onDoubleClicked: mouse =>
			{
				if (mouse.button === Qt.LeftButton)
				{
					view.fullScreenToggleRequested()
				}
			}
			onWheel: wheel => wheel.accepted = true
		}

		Item
		{
			id: pageLinkLayer
			x: pageImage.x + (pageImage.width - pageImage.paintedWidth) / 2
			y: pageImage.y + (pageImage.height - pageImage.paintedHeight) / 2
			width: pageImage.paintedWidth
			height: pageImage.paintedHeight
			visible: view.active && view.playbackModel.videotextPageReady

			Repeater
			{
				model: view.playbackModel.videotextLinks

				delegate: Rectangle
				{
					id: pageLink
					required property var modelData

					x: modelData.x * pageLinkLayer.width
					y: modelData.y * pageLinkLayer.height
					width: modelData.width * pageLinkLayer.width
					height: modelData.height * pageLinkLayer.height
					color: linkMouse.containsMouse ? "#5036bde8" : "transparent"
					border.color: linkMouse.containsMouse ? "#b036bde8" : "transparent"

					MouseArea
					{
						id: linkMouse
						anchors.fill: parent
						hoverEnabled: true
						cursorShape: Qt.PointingHandCursor
						onClicked: view.openPage(pageLink.modelData.page)
						onDoubleClicked: mouse =>
						{
							if (mouse.button === Qt.LeftButton)
							{
								view.fullScreenToggleRequested()
							}
						}
					}
				}
			}
		}

		TeletextPageEntry
		{
			x: pageLinkLayer.x
				+ view.headerPageLink.x * pageLinkLayer.width
			y: pageLinkLayer.y
				+ view.headerPageLink.y * pageLinkLayer.height
			visible: view.pageEntry.length > 0
			width: view.headerPageLink.width * pageLinkLayer.width
			height: view.headerPageLink.height * pageLinkLayer.height
			pageEntry: view.pageEntry
		}

		Rectangle
		{
			id: controls
			anchors.horizontalCenter: parent.horizontalCenter
			anchors.bottom: parent.bottom
			anchors.bottomMargin: 8
			width: controlsRow.implicitWidth + 16
			height: controlsRow.implicitHeight + 10
			color: "#e6151b24"
			border.color: "#70879a"
			radius: 4

			RowLayout
			{
				id: controlsRow
				anchors.centerIn: parent
				spacing: 6

				Button
				{
					text: "‹"
					focusPolicy: Qt.NoFocus
					enabled: view.pageHistory.length > 0
					ToolTip.text: qsTr("Back")
					ToolTip.visible: hovered
					onClicked: view.goBack()
				}

				TextField
				{
					Layout.preferredWidth: 64
					text: view.playbackModel.videotextPage.toString()
					horizontalAlignment: Text.AlignHCenter
					readOnly: true
					focusPolicy: Qt.NoFocus
				}

				Button
				{
					text: "›"
					focusPolicy: Qt.NoFocus
					enabled: view.pageForwardHistory.length > 0
					ToolTip.text: qsTr("Forward")
					ToolTip.visible: hovered
					onClicked: view.goForward()
				}

				Button
				{
					text: "−"
					focusPolicy: Qt.NoFocus
					ToolTip.text: qsTr("Previous page number")
					ToolTip.visible: hovered
					onClicked: view.adjustPageNumber(-1)
				}

				Button
				{
					text: "+"
					focusPolicy: Qt.NoFocus
					ToolTip.text: qsTr("Next page number")
					ToolTip.visible: hovered
					onClicked: view.adjustPageNumber(1)
				}

				Button
				{
					visible: view.opacityControlVisible
					focusPolicy: Qt.NoFocus
					text: qsTr("BG %1%").arg(
						view.backgroundOpacity)
					ToolTip.text: qsTr("Make videotext more transparent")
					ToolTip.visible: hovered
					onClicked: view.opacityRequested()
				}

				Button
				{
					text: "×"
					focusPolicy: Qt.NoFocus
					ToolTip.text: qsTr("Close videotext")
					ToolTip.visible: hovered
					onClicked: view.closeRequested()
				}
			}
		}
	}

	Connections
	{
		target: view.playbackModel
		function onVideotextChanged()
		{
			if (!view.playbackModel.videotextAvailable)
			{
				view.pageHistory = []
				view.pageForwardHistory = []
			}
		}
	}
}
