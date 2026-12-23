#include "QtPlatformSelection.hpp"

#include <QDir>
#include <QSettings>
#include <QTemporaryDir>

#include <cassert>

int main()
{
	QTemporaryDir configDirectory;
	assert(configDirectory.isValid());
	qputenv(
		"XDG_CONFIG_HOME",
		configDirectory.path().toUtf8());
	const auto settingsPath = QDir(configDirectory.path()).filePath(
		QStringLiteral("OpenTVViewer/settings.ini"));
	QSettings settings(settingsPath, QSettings::IniFormat);

	qunsetenv("QT_QPA_PLATFORM");
	configureQtPlatformFromSettings();
#ifdef Q_OS_LINUX
	assert(qgetenv("QT_QPA_PLATFORM") == QByteArrayLiteral("xcb"));

	qunsetenv("QT_QPA_PLATFORM");
	settings.setValue(
		QStringLiteral("interface/qtPlatformMode"),
		QStringLiteral("wayland"));
	settings.sync();
	configureQtPlatformFromSettings();
	assert(qgetenv("QT_QPA_PLATFORM") == QByteArrayLiteral("wayland"));

	qunsetenv("QT_QPA_PLATFORM");
	settings.setValue(
		QStringLiteral("interface/qtPlatformMode"),
		QStringLiteral("automatic"));
	settings.sync();
	configureQtPlatformFromSettings();
	assert(!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"));

	qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("minimal"));
	settings.setValue(
		QStringLiteral("interface/qtPlatformMode"),
		QStringLiteral("xwayland"));
	settings.sync();
	configureQtPlatformFromSettings();
	assert(qgetenv("QT_QPA_PLATFORM") == QByteArrayLiteral("minimal"));
#else
	assert(!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"));
#endif
}
