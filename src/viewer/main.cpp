#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QVariant>

#include "../app/AppController.hpp"
#include "../app/ApplicationIdentity.hpp"
#include "../app/Logging.hpp"
#include "../app/LocalizationManager.hpp"
#include "../app/QtPlatformSelection.hpp"
#include "../app/RenderingDevice.hpp"
#include "../app/SingleInstanceGuard.hpp"
#include "../playback/OscamManager.hpp"
#include "../playback/PlaybackController.hpp"
#include "../playback/NetworkStreamPool.hpp"
#include "../playback/TunerPool.hpp"
#include "../playback/PlaybackVideoOutput.hpp"
#include "../playback/RecordingManager.hpp"
#include "../playback/VideotextImageProvider.hpp"
#include "ViewerSession.hpp"
#include "ViewerWindowManager.hpp"
#include "ViewerWindowState.hpp"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <memory>
#include <optional>
#include <cstdio>

namespace
{
	// Development hook: OPENTV_AUTOMATION runs a ';'-separated script after
	// startup, e.g. "channel:<identity>;wait:60;channel:<identity>;wait:20;quit".
	// Steps: channel:<identity> selects a channel, wait:<seconds> pauses,
	// seek:<seconds> seeks that far behind live in timeshift, live returns to
	// the live edge, pause and resume control timeshift playback, record
	// toggles recording, save:<from>:<to> saves that range (seconds behind
	// live) of the timeshift cache, audio:<pid> selects an audio track (the
	// n-th audio stream in a non-TS file), open:<path> plays a file, window
	// opens a new window from the current one and makes it the target,
	// target:<index> directs later steps to a window, close closes the target
	// window (later steps go to window 0), stop stops playback, volume:<percent>
	// sets the volume, backend:<name>
	// applies a playback backend, timeshift:on|off applies the timeshift
	// setting, fault:backend|silence|audio injects a playback failure,
	// scan:<tuner>:<position>:<kHz> searches one transponder,
	// import:<playlist> imports and scans a playlist's streams as a new source,
	// import:enigma2:<host> the first TV bouquet of an Enigma2 receiver,
	// action:<objectName> triggers an action of the target window (e.g.
	// settingsAction), exit triggers its Exit menu item, which closes it
	// (later steps go to window 0), and quit closes the viewer. backend and timeshift change the
	// stored settings like the settings window does.
	void runAutomation(
		AppController& controller,
		ViewerWindowManager& windows,
		RecordingManager& recordings,
		int targetWindow,
		QStringList steps)
	{
		if (steps.isEmpty())
		{
			return;
		}
		auto *targetPlayback = windows.playback(targetWindow);
		auto *targetSession = windows.session(targetWindow);
		if (targetPlayback == nullptr || targetSession == nullptr)
		{
			qCWarning(applicationLog) << "Automation has no window" << targetWindow;
			return;
		}
		auto& playback = *targetPlayback;
		const auto step = steps.takeFirst().trimmed();
		const auto separator = step.indexOf(QLatin1Char {':'});
		const auto command = step.left(separator).trimmed();
		const auto argument = separator >= 0 ? step.sliced(separator + 1).trimmed() : QString {};
		auto delayMilliseconds = 0;
		if (command == QStringLiteral("channel"))
		{
			const auto selected = targetSession->selectChannel(argument);
			qCInfo(applicationLog).noquote() << "Automation selects channel" << argument
				<< "in window" << targetWindow
				<< (selected ? "" : "(unavailable)");
		}
		else if (command == QStringLiteral("window"))
		{
			windows.openWindow(targetSession->viewerId());
			targetWindow = windows.windowCount() - 1;
			qCInfo(applicationLog).noquote() << "Automation opened window" << targetWindow
				<< "on" << windows.session(targetWindow)->activeChannelName();
		}
		else if (command == QStringLiteral("target"))
		{
			targetWindow = argument.toInt();
		}
		else if (command == QStringLiteral("exit") || command == QStringLiteral("action"))
		{
			const auto name = command == QStringLiteral("exit")
				? QStringLiteral("exitAction")
				: argument;
			qCInfo(applicationLog).noquote() << "Automation triggers" << name
				<< "in window" << targetWindow;
			windows.triggerAction(targetWindow, name);
			if (command == QStringLiteral("exit"))
			{
				// Exit closes the window, like close.
				targetWindow = 0;
			}
		}
		else if (command == QStringLiteral("grab"))
		{
			qCInfo(applicationLog).noquote() << "Automation grabs window" << targetWindow
				<< "to" << argument << ":" << windows.grabWindow(targetWindow, argument);
		}
		else if (command == QStringLiteral("close"))
		{
			qCInfo(applicationLog) << "Automation closes window" << targetWindow;
			windows.requestClose(targetWindow);
			targetWindow = 0;
		}
		else if (command == QStringLiteral("seek"))
		{
			const auto target = playback.timeshiftLiveMilliseconds()
				- static_cast<qint64>(argument.toDouble() * 1000.0);
			qCInfo(applicationLog) << "Automation seeks timeshift to" << target
				<< "ms; available" << playback.timeshiftAvailable();
			playback.seekTimeshift(target);
		}
		else if (command == QStringLiteral("pause"))
		{
			qCInfo(applicationLog) << "Automation pauses timeshift at"
				<< playback.timeshiftPositionMilliseconds() << "ms";
			playback.pauseTimeshift();
		}
		else if (command == QStringLiteral("resume"))
		{
			qCInfo(applicationLog) << "Automation resumes timeshift at"
				<< playback.timeshiftPositionMilliseconds() << "ms";
			playback.resumeTimeshift();
		}
		else if (command == QStringLiteral("audio"))
		{
			qCInfo(applicationLog) << "Automation selects audio track" << argument;
			playback.selectAudioTrack(argument.toInt());
		}
		else if (command == QStringLiteral("open"))
		{
			qCInfo(applicationLog).noquote() << "Automation opens" << argument;
			playback.openMediaFile(argument);
		}
		else if (command == QStringLiteral("record"))
		{
			qCInfo(applicationLog) << "Automation toggles recording";
			playback.toggleRecording();
		}
		else if (command == QStringLiteral("save"))
		{
			const auto bounds = argument.split(QLatin1Char {':'});
			const auto live = playback.timeshiftLiveMilliseconds();
			const auto from = live - static_cast<qint64>(bounds.value(0).toDouble() * 1000.0);
			const auto to = live - static_cast<qint64>(bounds.value(1).toDouble() * 1000.0);
			qCInfo(applicationLog) << "Automation saves timeshift" << from << "to" << to << "ms:"
				<< playback.saveTimeshiftRange(from, to,
					playback.suggestedRecordingName(QDateTime::currentDateTime()));
		}
		else if (command == QStringLiteral("live"))
		{
			qCInfo(applicationLog) << "Automation returns to live";
			playback.jumpToLive();
		}
		else if (command == QStringLiteral("volume"))
		{
			qCInfo(applicationLog) << "Automation sets the volume to" << argument.toInt();
			playback.setVolume(argument.toInt());
		}
		else if (command == QStringLiteral("stop"))
		{
			qCInfo(applicationLog) << "Automation stops playback";
			playback.stop();
		}
		else if (command == QStringLiteral("backend"))
		{
			qCInfo(applicationLog).noquote() << "Automation applies playback backend" << argument
				<< (controller.applyViewerSettings(controller.favouritesSearchMode(), argument,
					controller.hardwareDecodingMode(), controller.hardwareDecoderDevice(),
					controller.rememberLastChannel(), controller.qtPlatformMode(),
					controller.automaticallyUpdateChannelMetadata(),
					controller.audioPreferenceOrder()) ? "" : "(rejected)");
		}
		else if (command == QStringLiteral("timeshift"))
		{
			qCInfo(applicationLog).noquote() << "Automation applies timeshift" << argument
				<< (controller.applyTimeshiftSettings(argument == QStringLiteral("on"),
					controller.timeshiftStorageMode(), controller.timeshiftStoragePath(),
					controller.timeshiftMemoryReserveMiB(),
					controller.timeshiftMaximumMemorySizeMiB(),
					controller.timeshiftMaximumFileSizeMiB(),
					controller.timeshiftDiskReserveMiB()) ? "" : "(rejected)");
		}
		else if (command == QStringLiteral("fault"))
		{
			qCInfo(applicationLog).noquote() << "Automation injects playback fault" << argument;
			playback.injectPlaybackFault(argument);
		}
		else if (command == QStringLiteral("scan"))
		{
			// scan:<tuner>:<satellite position>:<frequency kHz> searches one
			// transponder and logs the search status.
			const auto parts = argument.split(QLatin1Char {':'});
			const auto tunerIndex = parts.value(0).toInt();
			const auto position = parts.value(1).toInt();
			const auto frequency = parts.value(2).toUInt();
			QVariantList indices;
			const auto transponders = controller.satelliteTransponders(position);
			for (int index = 0; index < transponders.size(); ++index)
			{
				if (transponders[index].toMap().value(QStringLiteral("frequencyKhz")).toUInt() == frequency)
				{
					indices.push_back(index);
				}
			}
			auto *search = controller.channelSearch();
			QObject::connect(search, &ChannelSearch::statusChanged, &controller, [search]()
				{
					qCInfo(applicationLog).noquote() << "Channel search:" << search->status();
				});
			qCInfo(applicationLog).noquote() << "Automation searches transponder" << frequency
				<< "on" << position << "with tuner" << tunerIndex << ":"
				<< search->start(tunerIndex, position, indices, false);
		}
		else if (command == QStringLiteral("import"))
		{
			auto *import = controller.streamImport();
			QObject::connect(import, &StreamChannelImport::statusChanged, &controller, [import]()
				{
					qCInfo(applicationLog).noquote() << "Stream import:" << import->status();
				});
			const auto receiver = QStringLiteral("enigma2:");
			if (!argument.startsWith(receiver))
			{
				qCInfo(applicationLog).noquote() << "Automation imports" << argument << ":"
					<< import->importPlaylist({}, {}, argument, true);
			}
			else
			{
				const auto host = argument.mid(receiver.size());
				auto connection = std::make_shared<QMetaObject::Connection>();
				*connection = QObject::connect(import, &StreamChannelImport::receiverBouquetsChanged, &controller,
					[import, host, connection]()
					{
						if (import->loadingBouquets())
						{
							return;
						}
						QObject::disconnect(*connection);
						const auto bouquets = import->receiverBouquets();
						qCInfo(applicationLog).noquote() << "Automation imports the first of"
							<< bouquets.size() << "bouquets of" << host << ":"
							<< (!bouquets.isEmpty() && import->importReceiver({}, {}, host, 80, 8001,
								{bouquets.front()}, true));
					});
				import->loadReceiverBouquets(host, 80);
			}
		}
		else if (command == QStringLiteral("wait"))
		{
			delayMilliseconds = static_cast<int>(argument.toDouble() * 1000.0);
		}
		else if (command == QStringLiteral("quit"))
		{
			// Quitting while recording asks for confirmation; stop first.
			if (recordings.active())
			{
				qCInfo(applicationLog) << "Automation stops recordings before quitting";
				recordings.stopAll();
			}
			qCInfo(applicationLog) << "Automation quits the viewer";
			QCoreApplication::quit();
			return;
		}
		else if (!command.isEmpty())
		{
			qCWarning(applicationLog).noquote() << "Unknown automation step" << step;
		}
		QTimer::singleShot(delayMilliseconds, &controller,
			[&controller, &windows, &recordings, targetWindow, steps = std::move(steps)]() mutable
			{
				runAutomation(controller, windows, recordings, targetWindow, std::move(steps));
			});
	}
}

int main(int argumentCount, char *arguments[])
{
	const auto logging = configureLogging(argumentCount, arguments);
	if (!logging.valid)
	{
		std::fprintf(stderr, "%s\nUse --log-categories to list valid values.\n",
			qUtf8Printable(logging.error));
		return 2;
	}
	if (logging.categoryHelpRequested)
	{
		std::fputs(qUtf8Printable(loggingCategoryHelp()), stdout);
		return 0;
	}
	QCoreApplication::setApplicationName("OpenTVViewer");
	configureQtPlatformFromSettings();
	initializeLoggingOutput();
	QGuiApplication application(argumentCount, arguments);
	configureApplicationIdentity(
		application,
		QStringLiteral("opentvviewer"));
	LocalizationManager localization;
	localization.setLanguage(LocalizationManager::configuredLanguage());
	applyStoredLoggingLevelSelection();
	qCInfo(applicationLog) << "Starting OpenTV Viewer";
	// The viewer title includes the application name before the active channel.
	// Prevent platform plugins from appending the display name a second time.
	QGuiApplication::setApplicationDisplayName(QString{});
	// Transport-stream or media files given on the command line, as paths or
	// file URLs (from "Open With" in a file manager), are played instead of
	// the remembered channel, each in its own window.
	QStringList mediaFiles;
	const auto applicationArguments = QCoreApplication::arguments();
	for (qsizetype index = 1; index < applicationArguments.size(); ++index)
	{
		const auto& argument = applicationArguments[index];
		if (argument == QStringLiteral("--log"))
		{
			++index;
			continue;
		}
		if (argument.startsWith(QLatin1Char {'-'}))
		{
			continue;
		}
		const QUrl url {argument};
		const QFileInfo file {url.isLocalFile() ? url.toLocalFile() : argument};
		if (file.isFile())
		{
			mediaFiles.append(file.absoluteFilePath());
		}
		else
		{
			qCWarning(applicationLog).noquote()
				<< "Ignoring" << argument << "because it is not a file";
		}
	}
	// One process serves all viewer windows: a further launch asks the
	// running viewer to open a window and exits.
	// The socket lives in the user's private runtime directory; in the shared
	// temporary directory another user could create it first and receive the
	// forwarded file paths.
	const auto runtimeDirectory =
		QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
	const auto launchServerName = runtimeDirectory.isEmpty()
		? QStringLiteral("opentv-viewer-%1").arg(qEnvironmentVariable("USER"))
		: QDir {runtimeDirectory}.filePath(QStringLiteral("opentv-viewer.socket"));
	SingleInstanceGuard singleInstance {
		QStringLiteral("opentv-viewer")
	};
	if (!singleInstance.tryAcquire())
	{
		if (ViewerWindowManager::forwardLaunch(launchServerName, mediaFiles))
		{
			qCInfo(applicationLog) << "Opened a window in the running OpenTV Viewer";
			return 0;
		}
		qCWarning(applicationLog) << "OpenTV Viewer is already running";
		return 0;
	}
	const auto multimediaError = PlaybackController::initializeMultimedia();
	if (!multimediaError.isEmpty())
	{
		qCCritical(applicationLog).noquote() << multimediaError;
		return 1;
	}

	AppController controller;
	QQmlApplicationEngine engine;
	QObject::connect(
		&controller,
		&AppController::languageChangeRequested,
		&localization,
		&LocalizationManager::setLanguage);
	QObject::connect(
		&localization,
		&LocalizationManager::languageChanged,
		&engine,
		&QQmlApplicationEngine::retranslate);
	auto *videotextImageProvider = new VideotextImageProvider;
	engine.addImageProvider(
		QStringLiteral("videotext"),
		videotextImageProvider);
	OscamManager oscamManager(controller);
	TunerPool tunerPool;
	NetworkStreamPool networkStreams;
	// Outlives the windows, which only show and control its recordings.
	RecordingManager recordingManager(controller, tunerPool, networkStreams);
	ViewerWindowManager windows(
		controller, tunerPool, networkStreams, recordingManager, engine, *videotextImageProvider);
	if (!windows.openWindow(0, mediaFiles.value(0)))
	{
		qCCritical(applicationLog) << "Unable to load the viewer window";
		return 1;
	}
	for (qsizetype index = 1; index < mediaFiles.size(); ++index)
	{
		static_cast<void>(windows.openWindow(0, mediaFiles[index]));
	}
	static_cast<void>(windows.listenForLaunches(launchServerName));
	if (const auto automation = qEnvironmentVariable("OPENTV_AUTOMATION"); !automation.isEmpty())
	{
		// Starts once the first window has a scene graph, like playback.
		QTimer::singleShot(1000, &controller,
			[&controller, &windows, &recordingManager, automation]()
			{
				runAutomation(controller, windows, recordingManager, 0,
					automation.split(QLatin1Char {';'}, Qt::SkipEmptyParts));
			});
	}

	const auto result = application.exec();
	windows.closeAll();
	qCInfo(applicationLog) << "OpenTV Viewer stopped with code" << result;
	return result;
}
