#pragma once

#include <QMargins>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QTimer>
#include <QWindow>

class QQuickWindow;

class ViewerWindowState final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool minimalView READ minimalView WRITE setMinimalView NOTIFY minimalViewChanged)
	Q_PROPERTY(bool fullScreen READ fullScreen WRITE setFullScreen NOTIFY fullScreenChanged)

public:
	explicit ViewerWindowState(QObject *parent = nullptr);

	[[nodiscard]] bool minimalView() const;
	void setMinimalView(bool enabled);
	[[nodiscard]] bool fullScreen() const;
	void setFullScreen(bool enabled);
	void setAlwaysOnTop(bool enabled);
	void setWindow(QQuickWindow *window);

signals:
	void minimalViewChanged();
	void fullScreenChanged();

private:
	void handleVisibilityChanged(QWindow::Visibility visibility);
	void refreshXcbSurfaceAfterFullScreen();
	void restoreXcbSurfaceSize();

	QPointer<QQuickWindow> _window;
	QMargins _decoratedFrameMargins;
	Qt::WindowStates _windowStatesBeforeFullScreen {Qt::WindowNoState};
	QTimer _fullScreenExitSettleTimer;
	QTimer _surfaceSizeRestoreTimer;
	QSize _surfaceSizeBeforeRefresh;
	QSize _temporarySurfaceSize;
	bool _minimalView {};
	bool _fullScreen {};
	bool _alwaysOnTop {};
};
