#pragma once

#include <QObject>
#include <QString>

#include <memory>
#include <vector>

class AppController;
class PlaybackController;
class QLocalServer;
class QQmlApplicationEngine;
class QQuickWindow;
class RecordingManager;
class NetworkStreamPool;
class TunerPool;
class VideotextImageProvider;
class ViewerSession;

// Owns the viewer windows of the process. Each window has its own channel
// session, playback controller and video output; channel data, settings,
// tuners and OSCam are shared. Closing the last window quits the viewer.
class ViewerWindowManager final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(int windowCount READ windowCount NOTIFY windowCountChanged)

public:
	ViewerWindowManager(
		AppController& appController,
		TunerPool& tunerPool,
		NetworkStreamPool& networkStreams,
		RecordingManager& recordingManager,
		QQmlApplicationEngine& engine,
		VideotextImageProvider& videotextImages,
		QObject *parent = nullptr);
	~ViewerWindowManager() override;

	[[nodiscard]] int windowCount() const;
	// Opens a window. Without a source window it plays the remembered
	// channel; otherwise it starts on the first favourite after the source
	// window's channel that a tuner can receive, or that same channel. A
	// media file is played instead when given.
	Q_INVOKABLE bool openWindow(int sourceViewerId = 0, const QString& mediaFile = {});
	// Called by a window that accepted its close request.
	Q_INVOKABLE void windowClosed(int viewerId);
	// Gives a window created after the colour scheme was applied the
	// application palette.
	Q_INVOKABLE static void adoptApplicationPalette(QObject *window);
	// Lets later launches of the viewer open windows in this process.
	[[nodiscard]] bool listenForLaunches(const QString& name);
	// Asks a running viewer to open a window, or one window per media file.
	// Returns false if none answers.
	[[nodiscard]] static bool forwardLaunch(
		const QString& name, const QStringList& mediaFiles);
	[[nodiscard]] PlaybackController *playback(int index) const;
	[[nodiscard]] ViewerSession *session(int index) const;
	// Asks a window to close, as its close button does.
	void requestClose(int index);
	// Triggers the action with that object name in a window, as its menu
	// item does.
	void triggerAction(int index, const QString& objectName);
	// Saves what a window shows to an image file, for automated checks.
	bool grabWindow(int index, const QString& path) const;
	// Stops playback and destroys all windows, for application shutdown.
	void closeAll();

signals:
	void windowCountChanged();

private:
	struct Window;
	void rememberOpenChannel();
	void destroyWindow(Window& window);

	AppController& _appController;
	TunerPool& _tunerPool;
	NetworkStreamPool& _networkStreams;
	RecordingManager& _recordingManager;
	QQmlApplicationEngine& _engine;
	VideotextImageProvider& _videotextImages;
	std::vector<std::unique_ptr<Window>> _windows;
	std::unique_ptr<QLocalServer> _launchServer;
	int _nextViewerId {1};
	int _lastActiveViewerId {};
};
