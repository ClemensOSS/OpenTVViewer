#include "AppController.hpp"
#include "HardwareDecoderDevice.hpp"
#include "RenderingDevice.hpp"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <cassert>

namespace
{
	void checkSelection()
	{
		const QVector<HardwareDecoderDevice> devices {
			{.id = "pci:0000:10:00.0", .label = "AMD", .api = HardwareDecoderApi::Vaapi,
				.devicePath = "/dev/dri/renderD128"},
			{.id = "pci:0000:01:00.0", .label = "NVIDIA", .api = HardwareDecoderApi::Cuda,
				.devicePath = "/dev/dri/renderD129", .deviceIndex = 1},
			{.id = "pci:0000:02:00.0", .label = "NVIDIA", .api = HardwareDecoderApi::Cuda,
				.devicePath = "/dev/dri/renderD130", .deviceIndex = 0}
		};
		for (const auto& renderer : devices)
		{
			const auto selected = resolveHardwareDecoderPreference(devices, false, "automatic", renderer.id);
			assert(selected.mode == HardwareDecoderMode::Device && selected.device == renderer);
			assert(selected.requestedDeviceId == renderer.id);
			for (const auto& manual : devices)
			{
				const auto explicitChoice = resolveHardwareDecoderPreference(devices, false, manual.id, renderer.id);
				assert(explicitChoice.device == manual);
				const auto software = resolveHardwareDecoderPreference(devices, true, manual.id, renderer.id);
				assert(software.mode == HardwareDecoderMode::Software && !software.device);
			}
		}
		for (const auto* renderer : {"", "pci:0000:99:00.0"})
		{
			const auto unknown = resolveHardwareDecoderPreference(devices, false, "automatic", renderer);
			assert(unknown.mode == HardwareDecoderMode::Automatic && !unknown.device);
		}
		const auto unavailable = resolveHardwareDecoderPreference(devices, false, "pci:0000:99:00.0", devices[0].id);
		assert(unavailable.mode == HardwareDecoderMode::Device && !unavailable.device);
		assert(unavailable.requestedDeviceId == "pci:0000:99:00.0");
		assert(resolveHardwareDecoderPreference({}, false, "automatic", devices[0].id).mode
			== HardwareDecoderMode::Automatic);
	}

	void checkNotifications(AppController& controller)
	{
		QSignalSpy recommendations(&controller, &AppController::hardwareDecoderDevicesChanged);
		QSignalSpy settingsChanged(&controller, &AppController::settingsChanged);
		QSignalSpy playbackChanged(&controller, &AppController::playbackConfigurationChanged);
		assert(controller.hardwareDecoderDevice() == "automatic");
		controller.setRenderingDevice("pci:0000:99:00.0");
		assert(recommendations.isEmpty() && playbackChanged.isEmpty());
		const auto choices = controller.hardwareDecoderDevices();
		if (!choices.isEmpty())
		{
			const auto id = choices.front().toMap().value("value").toString();
			controller.setRenderingDevice(id);
			assert(recommendations.size() == 1 && playbackChanged.size() == 1);
			assert(controller.hardwareDecoderPreference().requestedDeviceId == id);
			assert(controller.hardwareDecoderDevices().front().toMap().value("recommended").toBool());
			controller.setRenderingDevice(id);
			assert(recommendations.size() == 1 && playbackChanged.size() == 1);
			assert(controller.hardwareDecoderDevice() == "automatic");
			controller.setRenderingDevice({});
			assert(recommendations.size() == 2 && playbackChanged.size() == 2);
		}
		assert(settingsChanged.isEmpty());
		QSettings settings(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
			+ "/settings.ini", QSettings::IniFormat);
		assert(!settings.contains("viewer/hardwareDecoderDevice"));
		if (!choices.isEmpty())
		{
			const auto id = choices.front().toMap().value("value").toString();
			for (const auto* mode : {"automatic", "software"})
			{
				settings.setValue("viewer/hardwareDecoderDevice", "pci:0000:99:00.0");
				settings.setValue("viewer/hardwareDecodingMode", mode);
				settings.sync();
				const auto explicitChoice = controller.hardwareDecoderPreference();
				const auto previousNotifications = playbackChanged.size();
				controller.setRenderingDevice(id);
				assert(controller.hardwareDecoderPreference() == explicitChoice);
				assert(controller.hardwareDecoderDevice() == "pci:0000:99:00.0");
				controller.setRenderingDevice({});
				assert(playbackChanged.size() == previousNotifications && settingsChanged.isEmpty());
			}
			settings.remove("viewer/hardwareDecoderDevice");
			settings.remove("viewer/hardwareDecodingMode");
			settings.sync();
		}
	}
}

int main(int argc, char** argv)
{
	QTemporaryDir temporary;
	assert(temporary.isValid());
	qputenv("XDG_CONFIG_HOME", (temporary.path() + "/config").toUtf8());
	qputenv("XDG_DATA_HOME", (temporary.path() + "/data").toUtf8());
	qputenv("XDG_STATE_HOME", (temporary.path() + "/state").toUtf8());
#ifdef Q_OS_WIN
	qputenv("APPDATA", (temporary.path() + "/config").toUtf8());
	qputenv("LOCALAPPDATA", (temporary.path() + "/data").toUtf8());
#endif
	QGuiApplication application(argc, argv);
	QCoreApplication::setApplicationName("OpenTVViewer");
	checkSelection();
	assert(currentRenderingDevice().hardwareDecoderId.isEmpty());
	AppController controller;
	checkNotifications(controller);
	const auto expectedRenderer = qEnvironmentVariable("OPENTV_TEST_RENDERING_DEVICE");
	if (!expectedRenderer.isEmpty())
	{
		QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
		QQuickWindow window;
		window.resize(160, 100);
		observeRenderingDevice(window, controller);
		bool observed = false;
		QObject::connect(&window, &QQuickWindow::sceneGraphInitialized, &window, [&]()
			{
				const auto device = currentRenderingDevice();
				QMetaObject::invokeMethod(&window, [&, device]()
					{
						qInfo() << "Active renderer:" << device.name << device.hardwareDecoderId;
						assert(device.hardwareDecoderId == expectedRenderer);
						// The recommendation must be applied before queued playback starts.
						assert(controller.hardwareDecoderPreference().requestedDeviceId == expectedRenderer);
						observed = true;
					}, Qt::QueuedConnection);
			}, Qt::DirectConnection);
		window.show();
		assert(QTest::qWaitForWindowExposed(&window));
		assert(QTest::qWaitFor([&] { return observed; }, 5000));
	}
}
