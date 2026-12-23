#include "ViewerWindowState.hpp"

#include <QGuiApplication>
#include <QPoint>
#include <QQuickWindow>

namespace
{
	constexpr auto fullScreenExitSettleDelayMilliseconds = 250;
	constexpr auto surfaceResizeHoldMilliseconds = 34;
}

ViewerWindowState::ViewerWindowState(QObject *parent)
	: QObject(parent)
{
	_fullScreenExitSettleTimer.setInterval(
		fullScreenExitSettleDelayMilliseconds);
	_fullScreenExitSettleTimer.setSingleShot(true);
	connect(
		&_fullScreenExitSettleTimer,
		&QTimer::timeout,
		this,
		&ViewerWindowState::refreshXcbSurfaceAfterFullScreen);
	_surfaceSizeRestoreTimer.setInterval(surfaceResizeHoldMilliseconds);
	_surfaceSizeRestoreTimer.setSingleShot(true);
	connect(
		&_surfaceSizeRestoreTimer,
		&QTimer::timeout,
		this,
		&ViewerWindowState::restoreXcbSurfaceSize);
}

bool ViewerWindowState::minimalView() const
{
	return _minimalView;
}

void ViewerWindowState::setMinimalView(bool enabled)
{
	if (_minimalView == enabled)
	{
		return;
	}

	const auto framePosition = _window != nullptr
		? _window->framePosition()
		: QPoint {};
	if (enabled && _window != nullptr)
	{
		_decoratedFrameMargins = _window->frameMargins();
	}

	_minimalView = enabled;
	if (_window != nullptr)
	{
		_window->setFlag(Qt::FramelessWindowHint, enabled);
		const auto clientPosition = enabled
			? framePosition
			: framePosition + QPoint {
				_decoratedFrameMargins.left(),
				_decoratedFrameMargins.top()
			};
		_window->setPosition(clientPosition);
	}
	emit minimalViewChanged();
}

bool ViewerWindowState::fullScreen() const
{
	return _fullScreen;
}

void ViewerWindowState::setFullScreen(bool enabled)
{
	if (_window == nullptr || _fullScreen == enabled)
	{
		return;
	}
	if (enabled)
	{
		_fullScreenExitSettleTimer.stop();
		if (_surfaceSizeRestoreTimer.isActive())
		{
			_surfaceSizeRestoreTimer.stop();
			restoreXcbSurfaceSize();
		}
		_windowStatesBeforeFullScreen =
			_window->windowStates() & Qt::WindowMaximized;
		_window->setWindowStates(
			_windowStatesBeforeFullScreen | Qt::WindowFullScreen);
		return;
	}
	_window->setWindowStates(_windowStatesBeforeFullScreen);
}

void ViewerWindowState::setAlwaysOnTop(bool enabled)
{
	if (_alwaysOnTop == enabled)
	{
		return;
	}
	_alwaysOnTop = enabled;
	if (_window != nullptr)
	{
		_window->setFlag(Qt::WindowStaysOnTopHint, enabled);
	}
}

void ViewerWindowState::setWindow(QQuickWindow *window)
{
	if (_window != nullptr)
	{
		disconnect(_window, nullptr, this, nullptr);
	}
	_window = window;
	if (_window == nullptr)
	{
		return;
	}
	_decoratedFrameMargins = _window->frameMargins();
	_window->setFlag(Qt::FramelessWindowHint, _minimalView);
	_window->setFlag(Qt::WindowStaysOnTopHint, _alwaysOnTop);
	connect(
		_window,
		&QWindow::visibilityChanged,
		this,
		&ViewerWindowState::handleVisibilityChanged);
	handleVisibilityChanged(_window->visibility());
}

void ViewerWindowState::handleVisibilityChanged(
	QWindow::Visibility visibility)
{
	const auto fullScreen = visibility == QWindow::FullScreen;
	if (_fullScreen == fullScreen)
	{
		return;
	}
	_fullScreen = fullScreen;
	if (_fullScreen)
	{
		_fullScreenExitSettleTimer.stop();
		_surfaceSizeRestoreTimer.stop();
		_surfaceSizeBeforeRefresh = {};
		_temporarySurfaceSize = {};
	}
	else if (visibility == QWindow::Windowed
		&& QGuiApplication::platformName() == QStringLiteral("xcb"))
	{
		_fullScreenExitSettleTimer.start();
	}
	emit fullScreenChanged();
}

void ViewerWindowState::refreshXcbSurfaceAfterFullScreen()
{
	if (_window == nullptr
		|| _fullScreen
		|| _window->visibility() != QWindow::Windowed
		|| !_window->isExposed())
	{
		return;
	}

	_surfaceSizeBeforeRefresh = _window->size();
	_temporarySurfaceSize = _surfaceSizeBeforeRefresh;
	if (_surfaceSizeBeforeRefresh.height() < _window->maximumHeight())
	{
		_temporarySurfaceSize.rheight() += 1;
	}
	else if (_surfaceSizeBeforeRefresh.height() > _window->minimumHeight())
	{
		_temporarySurfaceSize.rheight() -= 1;
	}
	else
	{
		_surfaceSizeBeforeRefresh = {};
		_temporarySurfaceSize = {};
		return;
	}

	// Mutter can sporadically retain the fullscreen buffer offset after
	// restoring an XWayland decoration. A real configure event rebuilds the
	// Qt Quick swapchain mapping; assigning the existing geometry does not.
	_window->resize(_temporarySurfaceSize);
	_window->requestUpdate();
	_surfaceSizeRestoreTimer.start();
}

void ViewerWindowState::restoreXcbSurfaceSize()
{
	if (_window != nullptr
		&& !_fullScreen
		&& _window->visibility() == QWindow::Windowed
		&& _window->size() == _temporarySurfaceSize)
	{
		_window->resize(_surfaceSizeBeforeRefresh);
		_window->requestUpdate();
	}
	_surfaceSizeBeforeRefresh = {};
	_temporarySurfaceSize = {};
}
