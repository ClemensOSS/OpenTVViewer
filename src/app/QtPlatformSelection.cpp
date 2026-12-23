#include "QtPlatformSelection.hpp"
#include "Logging.hpp"

#include <QByteArray>
#include <QDir>
#include <QGuiApplication>
#include <QSettings>
#include <QString>

void configureQtPlatformFromSettings()
{
#ifdef Q_OS_LINUX
	if (qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
	{
		qCDebug(applicationLog)
			<< "Using QT_QPA_PLATFORM from the environment:"
			<< qEnvironmentVariable("QT_QPA_PLATFORM");
		return;
	}

	auto configRoot = qEnvironmentVariable("XDG_CONFIG_HOME");
	if (configRoot.isEmpty())
	{
		configRoot = QDir::home().filePath(QStringLiteral(".config"));
	}
	const auto settingsPath = QDir(configRoot).filePath(
		QStringLiteral("OpenTVViewer/settings.ini"));
	const QSettings settings(settingsPath, QSettings::IniFormat);
	const auto mode = settings.value(
		QStringLiteral("interface/qtPlatformMode"),
		QStringLiteral("xwayland")).toString();
	if (mode == QStringLiteral("wayland"))
	{
		qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("wayland"));
	}
	else if (mode != QStringLiteral("automatic"))
	{
		qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("xcb"));
	}
	qCDebug(applicationLog) << "Configured Qt platform mode" << mode
		<< "as" << qEnvironmentVariable("QT_QPA_PLATFORM");
#endif
}

QString activeQtWindowSystem()
{
	const auto platform = QGuiApplication::platformName().toLower();
	if (platform.startsWith(QStringLiteral("wayland")))
	{
		return QStringLiteral("Native Wayland");
	}
	if (platform == QStringLiteral("xcb"))
	{
		return qEnvironmentVariable("XDG_SESSION_TYPE").compare(
			QStringLiteral("wayland"),
			Qt::CaseInsensitive) == 0
			? QStringLiteral("XWayland")
			: QStringLiteral("X11");
	}
	return platform.isEmpty() ? QStringLiteral("Unknown") : platform;
}
