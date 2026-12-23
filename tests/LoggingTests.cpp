#include "Logging.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <cassert>

namespace
{
	void parsesRepeatedOverrides()
	{
		const auto configuration = parseLoggingArguments({
			QStringLiteral("opentv-viewer"),
			QStringLiteral("--log"),
			QStringLiteral("playback=info"),
			QStringLiteral("--log=playback.ffmpeg=debug"),
			QStringLiteral("--platform"),
			QStringLiteral("xcb")
		});

		assert(configuration.valid);
		assert(configuration.overrides.size() == 2);
		assert(configuration.overrides[0].categoryPattern
			== QStringLiteral("opentv.playback"));
		assert(configuration.overrides[0].includeChildren);
		assert(configuration.overrides[0].level == LoggingLevel::Info);
		assert(configuration.overrides[1].categoryPattern
			== QStringLiteral("opentv.playback.ffmpeg"));
		assert(configuration.overrides[1].includeChildren);
		assert(configuration.overrides[1].level == LoggingLevel::Debug);
		assert(configuration.arguments == QStringList({
			QStringLiteral("opentv-viewer"),
			QStringLiteral("--platform"),
			QStringLiteral("xcb")
		}));
	}

	void parsesGlobalLevelAndAliases()
	{
		const auto configuration = parseLoggingArguments({
			QStringLiteral("opentv-inspector"),
			QStringLiteral("--log=error"),
			QStringLiteral("--log"),
			QStringLiteral("oscam=none")
		});

		assert(configuration.valid);
		assert(configuration.overrides.size() == 2);
		assert(configuration.overrides[0].categoryPattern
			== QStringLiteral("opentv"));
		assert(configuration.overrides[0].level == LoggingLevel::Critical);
		assert(configuration.overrides[1].categoryPattern
			== QStringLiteral("opentv.oscam"));
		assert(configuration.overrides[1].level == LoggingLevel::Off);

		const auto qtMultimedia = parseLoggingArguments({
			QStringLiteral("opentv-viewer"),
			QStringLiteral("--log=qt.multimedia=info")
		});
		assert(qtMultimedia.valid);
		assert(qtMultimedia.overrides.size() == 1);
		assert(qtMultimedia.overrides[0].categoryPattern
			== QStringLiteral("qt.multimedia"));
		assert(qtMultimedia.overrides[0].includeChildren);
	}

	void rejectsInvalidSelections()
	{
		const auto category = parseLoggingArguments({
			QStringLiteral("app"),
			QStringLiteral("--log"),
			QStringLiteral("decoder=debug")
		});
		assert(!category.valid);
		assert(category.error.contains(QStringLiteral("decoder")));

		const auto level = parseLoggingArguments({
			QStringLiteral("app"),
			QStringLiteral("--log=playback=trace")
		});
		assert(!level.valid);
		assert(level.error.contains(QStringLiteral("trace")));

		const auto missing = parseLoggingArguments({
			QStringLiteral("app"),
			QStringLiteral("--log")
		});
		assert(!missing.valid);
	}

	void recognizesCategoryHelp()
	{
		const auto configuration = parseLoggingArguments({
			QStringLiteral("app"),
			QStringLiteral("--log-categories")
		});
		assert(configuration.valid);
		assert(configuration.categoryHelpRequested);
		assert(configuration.arguments == QStringList {QStringLiteral("app")});
		assert(loggingCategoryHelp().contains(QStringLiteral("playback.ffmpeg")));
	}

	void appliesOrderedThresholds()
	{
		qunsetenv("QT_LOGGING_CONF");
		qunsetenv("QT_LOGGING_RULES");
		char executable[] = "app";
		char global[] = "--log=off";
		char application[] = "--log=application=debug";
		char storage[] = "--log=storage=info";
		char dvb[] = "--log=dvb=warning";
		char inspection[] = "--log=inspection=critical";
		char playback[] = "--log=playback=info";
		char ffmpegLibrarySelection[] = "--log=playback.ffmpeg.library=off";
		char qtMultimediaSelection[] = "--log=qt.multimedia=info";
		char *arguments[] {
			executable,
			global,
			application,
			storage,
			dvb,
			inspection,
			playback,
			ffmpegLibrarySelection,
			qtMultimediaSelection
		};
		const auto configuration = configureLogging(9, arguments);

		assert(configuration.valid);
		assert(applicationLog().isDebugEnabled());
		assert(applicationLog().isInfoEnabled());
		assert(applicationLog().isWarningEnabled());
		assert(applicationLog().isCriticalEnabled());
		assert(!storageLog().isDebugEnabled());
		assert(storageLog().isInfoEnabled());
		assert(storageLog().isWarningEnabled());
		assert(storageLog().isCriticalEnabled());
		assert(!dvbLog().isDebugEnabled());
		assert(!dvbLog().isInfoEnabled());
		assert(dvbLog().isWarningEnabled());
		assert(dvbLog().isCriticalEnabled());
		assert(!inspectionLog().isDebugEnabled());
		assert(!inspectionLog().isInfoEnabled());
		assert(!inspectionLog().isWarningEnabled());
		assert(inspectionLog().isCriticalEnabled());

		const QLoggingCategory playbackController {
			"opentv.playback.controller"
		};
		assert(!playbackController.isDebugEnabled());
		assert(playbackController.isInfoEnabled());
		assert(playbackController.isWarningEnabled());
		assert(playbackController.isCriticalEnabled());
		const QLoggingCategory ffmpegLibrary {
			"opentv.playback.ffmpeg.library"
		};
		assert(!ffmpegLibrary.isDebugEnabled());
		assert(!ffmpegLibrary.isInfoEnabled());
		assert(!ffmpegLibrary.isWarningEnabled());
		assert(!ffmpegLibrary.isCriticalEnabled());

		const QLoggingCategory qtMultimedia {
			"qt.multimedia.ffmpeg"
		};
		assert(!qtMultimedia.isDebugEnabled());
		assert(qtMultimedia.isInfoEnabled());
		assert(qtMultimedia.isWarningEnabled());
		assert(qtMultimedia.isCriticalEnabled());
		const QLoggingCategory qtQml {
			"qt.qml.binding.removal"
		};
		assert(!qtQml.isDebugEnabled());
		assert(!qtQml.isInfoEnabled());
		assert(qtQml.isWarningEnabled());
		assert(qtQml.isCriticalEnabled());
	}

	void supportsRepeatedConfiguration()
	{
		char executable[] = "app";
		char application[] = "--log=application=critical";
		char *arguments[] {executable, application};
		const auto configuration = configureLogging(2, arguments);

		assert(configuration.valid);
		const QLoggingCategory categoryCreatedAfterReconfiguration {
			"opentv.application"
		};
		assert(!categoryCreatedAfterReconfiguration.isDebugEnabled());
		assert(!categoryCreatedAfterReconfiguration.isInfoEnabled());
		assert(!categoryCreatedAfterReconfiguration.isWarningEnabled());
		assert(categoryCreatedAfterReconfiguration.isCriticalEnabled());
	}

	void appliesLiveCategoryLevels()
	{
		const auto entries = loggingCategoryEntries();
		assert(entries.size() == 15);
		assert(entries.front().toMap().value(QStringLiteral("alias")).toString()
			== QStringLiteral("application"));
		assert(entries.front().toMap().value(
			QStringLiteral("defaultLevel")).toString()
			== QStringLiteral("warning"));
		assert(entries.at(7).toMap().value(
			QStringLiteral("defaultLevel")).toString()
			== QStringLiteral("critical"));
		assert(isValidLoggingLevelSelection({
			{QStringLiteral("application"), QStringLiteral("info")},
			{QStringLiteral("oscam.process"), QStringLiteral("off")}
		}));
		assert(!isValidLoggingLevelSelection({
			{QStringLiteral("all"), QStringLiteral("debug")}
		}));
		assert(!isValidLoggingLevelSelection({
			{QStringLiteral("missing"), QStringLiteral("info")}
		}));
		assert(!isValidLoggingLevelSelection({
			{QStringLiteral("Application"), QStringLiteral("info")}
		}));
		assert(!isValidLoggingLevelSelection({
			{QStringLiteral("storage"), QStringLiteral("trace")}
		}));

		char executable[] = "app";
		char *defaultArguments[] {executable};
		assert(configureLogging(1, defaultArguments).valid);
		applyLoggingLevelSelection({
			{QStringLiteral("application"), QStringLiteral("info")},
			{QStringLiteral("storage"), QStringLiteral("off")}
		});
		assert(!applicationLog().isDebugEnabled());
		assert(applicationLog().isInfoEnabled());
		assert(!storageLog().isDebugEnabled());
		assert(!storageLog().isInfoEnabled());
		assert(!storageLog().isWarningEnabled());
		assert(!storageLog().isCriticalEnabled());
		assert(!dvbLog().isDebugEnabled());
		assert(!dvbLog().isInfoEnabled());
		assert(dvbLog().isWarningEnabled());

		char applicationCritical[] = "--log=application=critical";
		char *criticalArguments[] {executable, applicationCritical};
		assert(configureLogging(2, criticalArguments).valid);
		assert(!applicationLog().isDebugEnabled());
		assert(!applicationLog().isInfoEnabled());
		assert(!applicationLog().isWarningEnabled());
		assert(applicationLog().isCriticalEnabled());

		assert(configureLogging(1, defaultArguments).valid);
		applyLoggingLevelSelection({});
		assert(!applicationLog().isDebugEnabled());
		assert(!applicationLog().isInfoEnabled());
		assert(applicationLog().isWarningEnabled());
	}

	void appliesStoredCategoryLevels()
	{
		const auto settingsPath = QDir(
			QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
			.filePath(QStringLiteral("settings.ini"));
		QSettings settings(settingsPath, QSettings::IniFormat);
		settings.setValue(
			QStringLiteral("logging/categoryLevels"),
			QVariantMap {
				{QStringLiteral("dvb"), QStringLiteral("info")}
			});
		settings.setValue(
			QStringLiteral("logging/enabledCategories"),
			QStringList {QStringLiteral("application")});
		settings.sync();
		applyStoredLoggingLevelSelection();
		assert(!dvbLog().isDebugEnabled());
		assert(dvbLog().isInfoEnabled());
		assert(applicationLog().isDebugEnabled());

		settings.remove(QStringLiteral("logging/categoryLevels"));
		settings.remove(QStringLiteral("logging/enabledCategories"));
		settings.sync();
		applyStoredLoggingLevelSelection();
		assert(!dvbLog().isDebugEnabled());
		assert(!dvbLog().isInfoEnabled());
		assert(dvbLog().isWarningEnabled());
	}

	void writesToPerUserStateFile(const QString& temporaryDirectory)
	{
		const auto expectedPath = temporaryDirectory
			+ QStringLiteral("/state/OpenTVViewer/OpenTVViewer.log");
		assert(applicationLogFilePath() == expectedPath);
		initializeLoggingOutput();
		setTerminalLoggingEnabled(false);
		qCWarning(applicationLog) << "Persistent file logging test";

		QFile logFile(expectedPath);
		assert(logFile.open(QIODevice::ReadOnly | QIODevice::Text));
		const auto contents = logFile.readAll();
		assert(contents.contains("[warning] opentv.application:"));
		assert(contents.contains("Persistent file logging test"));
	}
}

int main(int argumentCount, char *arguments[])
{
	QTemporaryDir temporaryDirectory;
	assert(temporaryDirectory.isValid());
	qputenv(
		"XDG_CONFIG_HOME",
		(temporaryDirectory.path() + QStringLiteral("/config")).toUtf8());
	qputenv(
		"XDG_STATE_HOME",
		(temporaryDirectory.path() + QStringLiteral("/state")).toUtf8());
	QCoreApplication application(argumentCount, arguments);
	QCoreApplication::setApplicationName(QStringLiteral("OpenTVViewer"));

	parsesRepeatedOverrides();
	parsesGlobalLevelAndAliases();
	rejectsInvalidSelections();
	recognizesCategoryHelp();
	appliesOrderedThresholds();
	supportsRepeatedConfiguration();
	appliesLiveCategoryLevels();
	appliesStoredCategoryLevels();
	writesToPerUserStateFile(temporaryDirectory.path());
	return 0;
}
