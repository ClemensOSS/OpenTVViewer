#pragma once

#include <QLoggingCategory>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

Q_DECLARE_LOGGING_CATEGORY(applicationLog)
Q_DECLARE_LOGGING_CATEGORY(storageLog)
Q_DECLARE_LOGGING_CATEGORY(dvbLog)
Q_DECLARE_LOGGING_CATEGORY(inspectionLog)
Q_DECLARE_LOGGING_CATEGORY(playbackVideoLog)

enum class LoggingLevel
{
	Debug,
	Info,
	Warning,
	Critical,
	Off
};

struct LoggingOverride
{
	QString categoryPattern;
	bool includeChildren = false;
	LoggingLevel level = LoggingLevel::Warning;
};

struct LoggingConfiguration
{
	bool valid = true;
	bool categoryHelpRequested = false;
	QString error;
	QStringList arguments;
	QVector<LoggingOverride> overrides;
};

[[nodiscard]] LoggingConfiguration parseLoggingArguments(
	const QStringList& arguments);
[[nodiscard]] LoggingConfiguration configureLogging(
	int argumentCount,
	char *arguments[]);
[[nodiscard]] QString applicationLogFilePath();
void initializeLoggingOutput();
void setTerminalLoggingEnabled(bool enabled);
[[nodiscard]] QString loggingCategoryHelp();
[[nodiscard]] QVariantList loggingCategoryEntries();
[[nodiscard]] QVariantMap normalizedLoggingLevels(
	const QVariantMap& configuredLevels,
	const QStringList& legacyDebugCategories = {});
[[nodiscard]] bool isValidLoggingLevelSelection(
	const QVariantMap& configuredLevels);
void applyLoggingLevelSelection(const QVariantMap& configuredLevels);
void applyStoredLoggingLevelSelection();
