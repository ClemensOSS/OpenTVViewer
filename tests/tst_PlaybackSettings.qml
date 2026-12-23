import QtQuick
import QtTest
import OpenTVViewerTests as App

TestCase
{
	name: "PlaybackSettings"

	Component
	{
		id: controllerComponent
		QtObject
		{
			property var hardwareDecoderDevices: [
				{label: "AMD", value: "amd", available: true, recommended: false},
				{label: "NVIDIA", value: "nvidia", available: true, recommended: true}
			]
		}
	}
	Component
	{
		id: draftComponent
		QtObject
		{
			required property var controller
			property string playbackBackend: "gstreamer"
			property string hardwareDecodingMode: "automatic"
			property string hardwareDecoderDevice: "amd"
			property bool rememberLastChannel: true
		}
	}
	Component
	{
		id: pageComponent
		App.PlaybackSettingsPage {}
	}

	function test_recommendationDoesNotOverwritePendingSelection()
	{
		const controller = createTemporaryObject(controllerComponent, this)
		const draft = createTemporaryObject(draftComponent, this, {controller})
		const page = createTemporaryObject(pageComponent, this, {draft, width: 640, height: 800})
		verify(page !== null)
		const selector = findChild(page, "hardwareDecoderSelector")
		verify(selector !== null)
		compare(page.recommendedDecoder.value, "nvidia")
		compare(selector.currentValue, "amd")
		verify(selector.model[2].label.indexOf("recommended") !== -1)
		draft.hardwareDecoderDevice = "automatic"
		compare(selector.currentValue, "automatic")
		controller.hardwareDecoderDevices = [
			{label: "AMD", value: "amd", available: true, recommended: true},
			{label: "NVIDIA", value: "nvidia", available: true, recommended: false}
		]
		compare(page.recommendedDecoder.value, "amd")
		compare(draft.hardwareDecoderDevice, "automatic")
		compare(selector.currentValue, "automatic")
		draft.hardwareDecoderDevice = "nvidia"
		controller.hardwareDecoderDevices = [
			{label: "AMD", value: "amd", available: true, recommended: false},
			{label: "NVIDIA", value: "nvidia", available: true, recommended: false}
		]
		compare(page.recommendedDecoder, null)
		compare(selector.currentValue, "nvidia")
		compare(draft.hardwareDecoderDevice, "nvidia")
	}
}
