#pragma once

#include <QString>

class AppController;
class QQuickWindow;

struct RenderingDevice
{
	QString name;
	QString hardwareDecoderId;
};

// Called with the actual Qt scene graph context current, on its render thread.
[[nodiscard]] RenderingDevice currentRenderingDevice();
// Connect before the window's first show, including before queued playback.
void observeRenderingDevice(QQuickWindow& window, AppController& controller);
