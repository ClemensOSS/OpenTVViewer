#include "Logging.hpp"

#include <QByteArrayView>
#include <QDateTime>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSettings>
#include <QStandardPaths>
#include <QVariantMap>

#include <array>
#include <cstdio>
#include <memory>
#include <utility>

Q_LOGGING_CATEGORY(applicationLog, "opentv.application", QtWarningMsg)
Q_LOGGING_CATEGORY(storageLog, "opentv.storage", QtWarningMsg)
Q_LOGGING_CATEGORY(dvbLog, "opentv.dvb", QtWarningMsg)
Q_LOGGING_CATEGORY(inspectionLog, "opentv.inspection", QtWarningMsg)
Q_LOGGING_CATEGORY(playbackVideoLog, "opentv.playback.video", QtWarningMsg)

namespace
{
	struct CategoryDefinition
	{
		const char *alias;
		const char *categoryPattern;
		bool includeChildren;
		LoggingLevel defaultLevel;
		const char *description;
	};

	constexpr std::array CategoryDefinitions {
		CategoryDefinition {"all", "opentv", true, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "all OpenTVViewer logs")},
		CategoryDefinition {"application", "opentv.application", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "application startup and shutdown")},
		CategoryDefinition {"storage", "opentv.storage", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "settings and channel databases")},
		CategoryDefinition {"dvb", "opentv.dvb", true, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "tuner discovery, tuning, and scanning")},
		CategoryDefinition {"inspection", "opentv.inspection", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "transport-stream analysis")},
		CategoryDefinition {"playback", "opentv.playback", true, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "all playback components")},
		CategoryDefinition {"playback.controller", "opentv.playback.controller", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "playback and tuner coordination")},
		CategoryDefinition {"playback.ffmpeg", "opentv.playback.ffmpeg", true, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "native FFmpeg backend and library")},
		CategoryDefinition {"playback.ffmpeg.library", "opentv.playback.ffmpeg.library", false, LoggingLevel::Critical, QT_TRANSLATE_NOOP("Logging", "FFmpeg codec and filter internals")},
		CategoryDefinition {"playback.gstreamer", "opentv.playback.gstreamer", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "GStreamer backend")},
		CategoryDefinition {"playback.video", "opentv.playback.video", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "Qt Quick video output")},
		CategoryDefinition {"oscam", "opentv.oscam", true, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "all OSCam integration")},
		CategoryDefinition {"oscam.process", "opentv.oscam.process", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "viewer-owned OSCam process")},
		CategoryDefinition {"oscam.dvbapi", "opentv.oscam.dvbapi", false, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "OSCam DVBAPI protocol")},
		CategoryDefinition {"qt", "qt", true, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "all Qt framework logs")},
		CategoryDefinition {"qt.multimedia", "qt.multimedia", true, LoggingLevel::Warning, QT_TRANSLATE_NOOP("Logging", "Qt Multimedia internals")}
	};

	QVector<LoggingOverride> activeOverrides;
	QVector<LoggingOverride> commandLineOverrides;
	QVector<LoggingOverride> settingsOverrides;
	QLoggingCategory::CategoryFilter previousFilter = nullptr;
	QMutex loggingFilterMutex;

	struct LoggingOutputState
	{
		QMutex mutex;
		std::unique_ptr<QFile> file;
		QtMessageHandler previousHandler = nullptr;
		bool terminalEnabled = false;
		bool installed = false;
	};

	[[nodiscard]] LoggingOutputState& loggingOutputState()
	{
		static auto *state = new LoggingOutputState;
		return *state;
	}

	void writeToTerminal(
		QtMessageHandler previousHandler,
		QtMsgType type,
		const QMessageLogContext& context,
		const QString& message,
		const QString& formattedMessage)
	{
		if (previousHandler != nullptr)
		{
			previousHandler(type, context, message);
			return;
		}
		const auto encodedMessage = formattedMessage.toLocal8Bit();
		std::fwrite(
			encodedMessage.constData(),
			1,
			static_cast<std::size_t>(encodedMessage.size()),
			stderr);
		std::fputc('\n', stderr);
		std::fflush(stderr);
	}

	void loggingMessageHandler(
		QtMsgType type,
		const QMessageLogContext& context,
		const QString& message)
	{
		const auto formattedMessage = qFormatLogMessage(type, context, message);
		const auto fileMessage = QStringLiteral("%1 %2\n")
			.arg(
				QDateTime::currentDateTime().toString(Qt::ISODateWithMs),
				formattedMessage)
			.toUtf8();
		auto terminalEnabled = false;
		auto fileWriteFailed = false;
		QtMessageHandler previousHandler = nullptr;
		{
			auto& state = loggingOutputState();
			const QMutexLocker lock(&state.mutex);
			if (state.file == nullptr
				|| state.file->write(fileMessage) != fileMessage.size()
				|| !state.file->flush())
			{
				fileWriteFailed = true;
			}
			terminalEnabled = state.terminalEnabled;
			previousHandler = state.previousHandler;
		}
		if (terminalEnabled || fileWriteFailed)
		{
			writeToTerminal(
				previousHandler,
				type,
				context,
				message,
				formattedMessage);
		}
	}

	[[nodiscard]] const CategoryDefinition *categoryDefinition(
		const QString& alias)
	{
		for (const auto& definition : CategoryDefinitions)
		{
			if (alias == QLatin1StringView {definition.alias})
			{
				return &definition;
			}
		}
		return nullptr;
	}

	[[nodiscard]] bool parseLevel(
		const QString& value,
		LoggingLevel& level)
	{
		const auto normalized = value.trimmed().toLower();
		if (normalized == QStringLiteral("debug"))
		{
			level = LoggingLevel::Debug;
		}
		else if (normalized == QStringLiteral("info"))
		{
			level = LoggingLevel::Info;
		}
		else if (normalized == QStringLiteral("warning")
			|| normalized == QStringLiteral("warn"))
		{
			level = LoggingLevel::Warning;
		}
		else if (normalized == QStringLiteral("critical")
			|| normalized == QStringLiteral("error"))
		{
			level = LoggingLevel::Critical;
		}
		else if (normalized == QStringLiteral("off")
			|| normalized == QStringLiteral("none"))
		{
			level = LoggingLevel::Off;
		}
		else
		{
			return false;
		}
		return true;
	}

	[[nodiscard]] QString levelName(LoggingLevel level)
	{
		switch (level)
		{
		case LoggingLevel::Debug:
			return QStringLiteral("debug");
		case LoggingLevel::Info:
			return QStringLiteral("info");
		case LoggingLevel::Warning:
			return QStringLiteral("warning");
		case LoggingLevel::Critical:
			return QStringLiteral("critical");
		case LoggingLevel::Off:
			return QStringLiteral("off");
		}
		return QStringLiteral("warning");
	}

	[[nodiscard]] bool matches(
		QByteArrayView category,
		const LoggingOverride& override)
	{
		const auto pattern = override.categoryPattern.toUtf8();
		return category == pattern
			|| (override.includeChildren
				&& category.startsWith(pattern)
				&& category.size() > pattern.size()
				&& category[pattern.size()] == '.');
	}

	void loggingFilter(QLoggingCategory *category)
	{
		QLoggingCategory::CategoryFilter inheritedFilter;
		QVector<LoggingOverride> overrides;
		{
			const QMutexLocker lock(&loggingFilterMutex);
			inheritedFilter = previousFilter;
			overrides = activeOverrides;
		}
		if (inheritedFilter != nullptr)
		{
			inheritedFilter(category);
		}

		const QByteArrayView name {category->categoryName()};
		for (const auto& override : overrides)
		{
			if (!matches(name, override))
			{
				continue;
			}
			category->setEnabled(
				QtDebugMsg,
				override.level == LoggingLevel::Debug);
			category->setEnabled(
				QtInfoMsg,
				override.level == LoggingLevel::Debug
					|| override.level == LoggingLevel::Info);
			category->setEnabled(
				QtWarningMsg,
				override.level != LoggingLevel::Critical
					&& override.level != LoggingLevel::Off);
			category->setEnabled(
				QtCriticalMsg,
				override.level != LoggingLevel::Off);
		}
	}

	void refreshLoggingFilter()
	{
		{
			const QMutexLocker lock(&loggingFilterMutex);
			activeOverrides = settingsOverrides;
			activeOverrides.append(commandLineOverrides);
		}
		const auto replacedFilter =
			QLoggingCategory::installFilter(loggingFilter);
		if (replacedFilter != loggingFilter)
		{
			const QMutexLocker lock(&loggingFilterMutex);
			previousFilter = replacedFilter;
		}
	}

	[[nodiscard]] LoggingConfiguration invalidConfiguration(
		LoggingConfiguration configuration,
		QString error)
	{
		configuration.valid = false;
		configuration.error = std::move(error);
		return configuration;
	}
}

LoggingConfiguration parseLoggingArguments(const QStringList& arguments)
{
	LoggingConfiguration configuration;
	if (!arguments.isEmpty())
	{
		configuration.arguments.push_back(arguments.front());
	}

	auto optionsEnded = false;
	for (qsizetype index = 1; index < arguments.size(); ++index)
	{
		const auto& argument = arguments[index];
		if (optionsEnded)
		{
			configuration.arguments.push_back(argument);
			continue;
		}
		if (argument == QStringLiteral("--"))
		{
			optionsEnded = true;
			configuration.arguments.push_back(argument);
			continue;
		}
		if (argument == QStringLiteral("--log-categories"))
		{
			configuration.categoryHelpRequested = true;
			continue;
		}

		QString selection;
		if (argument == QStringLiteral("--log"))
		{
			if (index + 1 >= arguments.size())
			{
				return invalidConfiguration(
					std::move(configuration),
					QStringLiteral("--log requires <category>=<level> or <level>"));
			}
			selection = arguments[++index];
		}
		else if (argument.startsWith(QStringLiteral("--log=")))
		{
			selection = argument.sliced(6);
		}
		else
		{
			configuration.arguments.push_back(argument);
			continue;
		}

		auto alias = QStringLiteral("all");
		auto levelName = selection;
		const auto separator = selection.indexOf(QLatin1Char {'='});
		if (separator >= 0)
		{
			alias = selection.left(separator).trimmed().toLower();
			levelName = selection.sliced(separator + 1);
		}
		const auto *definition = categoryDefinition(alias);
		if (definition == nullptr)
		{
			return invalidConfiguration(
				std::move(configuration),
				QStringLiteral("Unknown log category '%1'").arg(alias));
		}
		LoggingLevel level;
		if (!parseLevel(levelName, level))
		{
			return invalidConfiguration(
				std::move(configuration),
				QStringLiteral("Unknown log level '%1'").arg(levelName));
		}
		configuration.overrides.push_back({
			.categoryPattern = QLatin1StringView {definition->categoryPattern},
			.includeChildren = definition->includeChildren,
			.level = level
		});
	}
	return configuration;
}

LoggingConfiguration configureLogging(
	int argumentCount,
	char *arguments[])
{
	if (!qEnvironmentVariableIsSet("QT_MESSAGE_PATTERN"))
	{
		qSetMessagePattern(QStringLiteral("[%{type}] %{category}: %{message}"));
	}
	QLoggingCategory::setFilterRules(QStringLiteral(
		"qt.*.debug=false\n"
		"qt.*.info=false"));
	QStringList decodedArguments;
	decodedArguments.reserve(argumentCount);
	for (int index = 0; index < argumentCount; ++index)
	{
		decodedArguments.push_back(QString::fromLocal8Bit(arguments[index]));
	}

	auto configuration = parseLoggingArguments(decodedArguments);
	if (configuration.valid)
	{
		commandLineOverrides = configuration.overrides;
		refreshLoggingFilter();
	}
	return configuration;
}

QString applicationLogFilePath()
{
	return QDir(
		QStandardPaths::writableLocation(QStandardPaths::StateLocation))
		.filePath(QStringLiteral("OpenTVViewer.log"));
}

void initializeLoggingOutput()
{
	const auto filePath = applicationLogFilePath();
	const auto directoryPath = QFileInfo(filePath).absolutePath();
	auto file = std::make_unique<QFile>(filePath);
	const auto fileAvailable = QDir {}.mkpath(directoryPath)
		&& file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
	const auto settingsPath = QDir(
		QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
		.filePath(QStringLiteral("settings.ini"));
	const QSettings settings(settingsPath, QSettings::IniFormat);
	{
		auto& state = loggingOutputState();
		const QMutexLocker lock(&state.mutex);
		state.file = fileAvailable ? std::move(file) : nullptr;
		state.terminalEnabled = settings.value(
			QStringLiteral("logging/terminalOutputEnabled"), false).toBool();
		if (!state.installed)
		{
			state.previousHandler = qInstallMessageHandler(loggingMessageHandler);
			state.installed = true;
		}
	}
	if (!fileAvailable)
	{
		qCritical().noquote() << "Unable to open log file" << filePath;
	}
}

void setTerminalLoggingEnabled(bool enabled)
{
	auto& state = loggingOutputState();
	const QMutexLocker lock(&state.mutex);
	state.terminalEnabled = enabled;
}

QString loggingCategoryHelp()
{
	QString help = QStringLiteral(
		"Logging is minimal by default. Use --log <category>=<level> more than once;\n"
		"later options override earlier ones. A level without a category applies to all.\n\n"
		"Levels: debug, info, warning, critical, off\n\n"
		"Categories:\n");
	for (const auto& definition : CategoryDefinitions)
	{
		help += QStringLiteral("  %1  %2\n")
			.arg(QLatin1StringView {definition.alias}, -22)
			.arg(QLatin1StringView {definition.description});
	}
	help += QStringLiteral(
		"\nExamples:\n"
		"  --log info\n"
		"  --log playback=info --log playback.ffmpeg=debug\n"
		"  --log all=critical --log dvb=debug\n");
	return help;
}

QVariantList loggingCategoryEntries()
{
	QVariantList entries;
	entries.reserve(CategoryDefinitions.size() - 1);
	for (const auto& definition : CategoryDefinitions)
	{
		if (QLatin1StringView {definition.alias} == QLatin1StringView {"all"})
		{
			continue;
		}
		entries.push_back(QVariantMap {
			{QStringLiteral("alias"), QLatin1StringView {definition.alias}},
			{QStringLiteral("defaultLevel"), levelName(definition.defaultLevel)},
			{QStringLiteral("description"),
				QCoreApplication::translate("Logging", definition.description)}
		});
	}
	return entries;
}

QVariantMap normalizedLoggingLevels(
	const QVariantMap& configuredLevels,
	const QStringList& legacyDebugCategories)
{
	QVariantMap levels;
	for (const auto& definition : CategoryDefinitions)
	{
		const auto alias = QString::fromLatin1(definition.alias);
		if (alias == QStringLiteral("all"))
		{
			continue;
		}
		const auto configured = configuredLevels.constFind(alias);
		if (configured == configuredLevels.cend())
		{
			if (legacyDebugCategories.contains(alias, Qt::CaseInsensitive))
			{
				levels.insert(alias, QStringLiteral("debug"));
			}
			continue;
		}
		const auto configuredName = configured->toString().trimmed().toLower();
		if (configuredName == QStringLiteral("default"))
		{
			continue;
		}
		LoggingLevel level;
		if (parseLevel(configuredName, level))
		{
			levels.insert(alias, levelName(level));
		}
	}
	return levels;
}

bool isValidLoggingLevelSelection(const QVariantMap& configuredLevels)
{
	for (auto entry = configuredLevels.cbegin();
		entry != configuredLevels.cend();
		++entry)
	{
		const auto alias = entry.key().trimmed().toLower();
		if (entry.key() != alias
			|| alias == QStringLiteral("all")
			|| categoryDefinition(alias) == nullptr)
		{
			return false;
		}
		const auto configuredName = entry->toString().trimmed().toLower();
		LoggingLevel level;
		if (configuredName != QStringLiteral("default")
			&& !parseLevel(configuredName, level))
		{
			return false;
		}
	}
	return true;
}

void applyLoggingLevelSelection(const QVariantMap& configuredLevels)
{
	settingsOverrides.clear();
	const auto levels = normalizedLoggingLevels(configuredLevels);
	for (auto entry = levels.cbegin(); entry != levels.cend(); ++entry)
	{
		const auto *definition = categoryDefinition(entry.key());
		LoggingLevel level;
		if (definition == nullptr || !parseLevel(entry->toString(), level))
		{
			continue;
		}
		settingsOverrides.push_back({
			.categoryPattern = QLatin1StringView {definition->categoryPattern},
			.includeChildren = definition->includeChildren,
			.level = level
		});
	}
	refreshLoggingFilter();
}

void applyStoredLoggingLevelSelection()
{
	const auto settingsPath = QDir(
		QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
		.filePath(QStringLiteral("settings.ini"));
	const QSettings settings(settingsPath, QSettings::IniFormat);
	applyLoggingLevelSelection(normalizedLoggingLevels(
		settings.value(QStringLiteral("logging/categoryLevels")).toMap(),
		settings.value(
			QStringLiteral("logging/enabledCategories")).toStringList()));
}
