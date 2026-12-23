#include "ViewerWindowManager.hpp"

#include "ViewerSession.hpp"
#include "ViewerWindowState.hpp"
#include "../app/AppController.hpp"
#include "../app/Logging.hpp"
#include "../app/QtPlatformSelection.hpp"
#include "../app/RenderingDevice.hpp"
#include "../playback/PlaybackController.hpp"
#include "../playback/PlaybackVideoOutput.hpp"
#include "../playback/TunerPool.hpp"
#include "../playback/VideotextImageProvider.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>
#include <QUrl>

#include <algorithm>

struct ViewerWindowManager::Window
{
	int viewerId {};
	std::unique_ptr<ViewerSession> session;
	std::unique_ptr<PlaybackVideoOutput> videoOutput;
	std::unique_ptr<PlaybackController> playback;
	std::unique_ptr<ViewerWindowState> windowState;
	QPointer<QQuickWindow> window;
	bool closing {};
};

ViewerWindowManager::ViewerWindowManager(
	AppController& appController,
	TunerPool& tunerPool,
	NetworkStreamPool& networkStreams,
	RecordingManager& recordingManager,
	QQmlApplicationEngine& engine,
	VideotextImageProvider& videotextImages,
	QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _tunerPool(tunerPool),
	  _networkStreams(networkStreams),
	  _recordingManager(recordingManager),
	  _engine(engine),
	  _videotextImages(videotextImages)
{
}

ViewerWindowManager::~ViewerWindowManager()
{
	closeAll();
}

int ViewerWindowManager::windowCount() const
{
	return static_cast<int>(std::ranges::count_if(
		_windows, [](const auto& window) { return !window->closing; }));
}

bool ViewerWindowManager::openWindow(int sourceViewerId, const QString& mediaFile)
{
	if (sourceViewerId == 0)
	{
		sourceViewerId = _lastActiveViewerId;
	}
	auto window = std::make_unique<Window>();
	window->viewerId = _nextViewerId++;
	window->session = std::make_unique<ViewerSession>(
		_appController, _tunerPool, window->viewerId);
	const auto source = std::ranges::find_if(_windows,
		[sourceViewerId](const auto& candidate)
		{
			return candidate->viewerId == sourceViewerId && !candidate->closing;
		});
	const auto sourceChannel = source != _windows.end()
		? (*source)->session->activeChannelIdentity()
		: _appController.activeChannelIdentity();
	window->session->setActiveChannel(source != _windows.end()
		? window->session->startChannelAfter(sourceChannel)
		: sourceChannel);
	window->videoOutput = std::make_unique<PlaybackVideoOutput>(_engine);
	window->playback = std::make_unique<PlaybackController>(
		_appController, *window->session, _tunerPool, _networkStreams, _recordingManager);
	window->playback->setVideotextImageProvider(&_videotextImages);
	window->playback->setVideoOutput(window->videoOutput.get());
	window->windowState = std::make_unique<ViewerWindowState>();
	auto *windowState = window->windowState.get();
	const auto synchronizeWindowFlags = [this, windowState]()
	{
		windowState->setAlwaysOnTop(
			_appController.viewerAlwaysOnTop()
				&& _appController.viewerAlwaysOnTopSupported());
	};
	synchronizeWindowFlags();
	connect(&_appController, &AppController::settingsChanged,
		windowState, synchronizeWindowFlags);

	QQmlComponent component {&_engine, QStringLiteral("OpenTVViewer.Viewer"),
		QStringLiteral("Viewer")};
	auto *object = component.createWithInitialProperties({
		{QStringLiteral("appController"), QVariant::fromValue(&_appController)},
		{QStringLiteral("playbackModel"), QVariant::fromValue(window->playback.get())},
		{QStringLiteral("videoOutput"), QVariant::fromValue(window->videoOutput.get())},
		{QStringLiteral("windowState"), QVariant::fromValue(windowState)},
		{QStringLiteral("session"), QVariant::fromValue(window->session.get())},
		{QStringLiteral("windowManager"), QVariant::fromValue(this)}
	});
	auto *quickWindow = qobject_cast<QQuickWindow *>(object);
	if (quickWindow == nullptr)
	{
		qCCritical(applicationLog).noquote()
			<< "Unable to create a viewer window:" << component.errorString();
		delete object;
		window->playback->shutdown();
		return false;
	}
	window->window = quickWindow;
	adoptApplicationPalette(quickWindow);
	if (activeQtWindowSystem() == QStringLiteral("XWayland"))
	{
		auto format = quickWindow->format();
		format.setSwapInterval(0);
		quickWindow->setFormat(format);
	}
	windowState->setWindow(quickWindow);
	observeRenderingDevice(*quickWindow, _appController);
	auto *playback = window->playback.get();
	connect(quickWindow, &QQuickWindow::sceneGraphInitialized, playback,
		[playback, mediaFile]()
		{
			if (mediaFile.isEmpty())
			{
				playback->playActiveChannel();
			}
			else
			{
				playback->openMediaFile(mediaFile);
			}
		},
		static_cast<Qt::ConnectionType>(
			Qt::QueuedConnection | Qt::SingleShotConnection));
	const auto viewerId = window->viewerId;
	connect(quickWindow, &QWindow::activeChanged, this,
		[this, quickWindow, viewerId]()
		{
			if (quickWindow->isActive())
			{
				_lastActiveViewerId = viewerId;
			}
		});
	if (source != _windows.end() && (*source)->window)
	{
		quickWindow->setPosition((*source)->window->position() + QPoint {40, 40});
	}
	qCInfo(applicationLog).noquote() << "Opened viewer window" << viewerId
		<< "on" << window->session->activeChannelName();
	_lastActiveViewerId = viewerId;
	_windows.push_back(std::move(window));
	quickWindow->show();
	emit windowCountChanged();
	return true;
}

void ViewerWindowManager::adoptApplicationPalette(QObject *window)
{
	// A window takes the application palette (the colour scheme setting) only
	// when it changes; windows created later must be told about it.
	if (window != nullptr)
	{
		QEvent paletteChange {QEvent::ApplicationPaletteChange};
		QCoreApplication::sendEvent(window, &paletteChange);
	}
}

void ViewerWindowManager::windowClosed(int viewerId)
{
	const auto found = std::ranges::find_if(_windows,
		[viewerId](const auto& window) { return window->viewerId == viewerId; });
	if (found == _windows.end() || (*found)->closing)
	{
		return;
	}
	if (windowCount() <= 1)
	{
		// The last window ends the viewer; main destroys it after the loop.
		QCoreApplication::quit();
		return;
	}
	(*found)->closing = true;
	rememberOpenChannel();
	emit windowCountChanged();
	qCInfo(applicationLog) << "Closing viewer window" << viewerId;
	// Destroy outside the close handler that is still running in QML.
	QTimer::singleShot(0, this, [this, viewerId]()
		{
			const auto window = std::ranges::find_if(_windows,
				[viewerId](const auto& candidate) { return candidate->viewerId == viewerId; });
			if (window != _windows.end())
			{
				destroyWindow(**window);
				_windows.erase(window);
			}
		});
}

void ViewerWindowManager::rememberOpenChannel()
{
	const Window *preferred = nullptr;
	for (const auto& window : _windows)
	{
		if (window->closing || window->playback->mediaFileMode())
		{
			continue;
		}
		const auto identity = window->session->activeChannelIdentity();
		if (!_appController.channel(identity).has_value())
		{
			continue;
		}
		if (identity == _appController.activeChannelIdentity())
		{
			return;
		}
		if (preferred == nullptr || window->viewerId == _lastActiveViewerId)
		{
			preferred = window.get();
		}
	}
	if (preferred != nullptr)
	{
		// Only the shared selection changes. Each window keeps playing its own channel.
		_appController.selectChannel(preferred->session->activeChannelIdentity());
	}
}

void ViewerWindowManager::destroyWindow(Window& window)
{
	window.playback->shutdown();
	delete window.window.data();
	_videotextImages.removeImage(window.viewerId);
	window.playback.reset();
	window.videoOutput.reset();
	window.session.reset();
	window.windowState.reset();
}

void ViewerWindowManager::closeAll()
{
	for (auto& window : _windows)
	{
		destroyWindow(*window);
	}
	_windows.clear();
}

PlaybackController *ViewerWindowManager::playback(int index) const
{
	return index >= 0 && index < static_cast<int>(_windows.size())
		? _windows[static_cast<std::size_t>(index)]->playback.get()
		: nullptr;
}

ViewerSession *ViewerWindowManager::session(int index) const
{
	return index >= 0 && index < static_cast<int>(_windows.size())
		? _windows[static_cast<std::size_t>(index)]->session.get()
		: nullptr;
}

void ViewerWindowManager::requestClose(int index)
{
	if (index >= 0 && index < static_cast<int>(_windows.size())
		&& _windows[static_cast<std::size_t>(index)]->window)
	{
		_windows[static_cast<std::size_t>(index)]->window->close();
	}
}

void ViewerWindowManager::triggerAction(int index, const QString& objectName)
{
	if (index < 0 || index >= static_cast<int>(_windows.size())
		|| !_windows[static_cast<std::size_t>(index)]->window)
	{
		return;
	}
	auto *action = _windows[static_cast<std::size_t>(index)]->window
		->findChild<QObject *>(objectName);
	if (action == nullptr || !QMetaObject::invokeMethod(action, "trigger"))
	{
		qCWarning(applicationLog) << "The window has no action" << objectName;
	}
}

bool ViewerWindowManager::grabWindow(int index, const QString& path) const
{
	if (index < 0 || index >= static_cast<int>(_windows.size())
		|| !_windows[static_cast<std::size_t>(index)]->window)
	{
		return false;
	}
	return _windows[static_cast<std::size_t>(index)]->window
		->grabWindow().save(path);
}

bool ViewerWindowManager::listenForLaunches(const QString& name)
{
	_launchServer = std::make_unique<QLocalServer>();
	_launchServer->setSocketOptions(QLocalServer::UserAccessOption);
	// A server file left by a crashed viewer would block listening.
	QLocalServer::removeServer(name);
	if (!_launchServer->listen(name))
	{
		qCWarning(applicationLog).noquote()
			<< "Unable to accept further viewer launches:"
			<< _launchServer->errorString();
		return false;
	}
	connect(_launchServer.get(), &QLocalServer::newConnection, this, [this]()
		{
			while (auto *socket = _launchServer->nextPendingConnection())
			{
				connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
				connect(socket, &QLocalSocket::readyRead, this, [this, socket]()
					{
						// One "open [<percent-encoded path>]" line per window;
						// the path may contain spaces and line breaks. An empty
						// line ends the request.
						while (socket->canReadLine())
						{
							const auto line = socket->readLine().trimmed();
							if (line.isEmpty())
							{
								socket->disconnectFromServer();
								return;
							}
							if (line == "open" || line.startsWith("open "))
							{
								openWindow(0, QUrl::fromPercentEncoding(line.mid(5)));
							}
						}
					});
			}
		});
	return true;
}

bool ViewerWindowManager::forwardLaunch(
	const QString& name, const QStringList& mediaFiles)
{
	QLocalSocket socket;
	socket.connectToServer(name);
	if (!socket.waitForConnected(2000))
	{
		return false;
	}
	QByteArray request;
	if (mediaFiles.isEmpty())
	{
		request += "open\n";
	}
	for (const auto& mediaFile : mediaFiles)
	{
		request += "open " + QUrl::toPercentEncoding(mediaFile) + '\n';
	}
	request += '\n';
	socket.write(request);
	return socket.waitForBytesWritten(2000);
}
