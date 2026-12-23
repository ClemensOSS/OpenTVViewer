#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QVariant>

#include "AppController.hpp"
#include "InspectorController.hpp"
#include "ApplicationIdentity.hpp"
#include "Logging.hpp"
#include "LocalizationManager.hpp"
#include "QtPlatformSelection.hpp"
#include "RenderingDevice.hpp"
#include "SingleInstanceGuard.hpp"
#include "../cli/InspectorCli.hpp"

#include <cstdio>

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
	if (logging.arguments.contains(QStringLiteral("--cli")))
	{
		QCoreApplication::setApplicationName("OpenTVViewer");
		initializeLoggingOutput();
		QCoreApplication application(argumentCount, arguments);
		applyStoredLoggingLevelSelection();
		qCInfo(applicationLog) << "Starting inspector command-line interface";
		return runInspectorCli(logging.arguments);
	}

	QCoreApplication::setApplicationName("OpenTVViewer");
	configureQtPlatformFromSettings();
	initializeLoggingOutput();
	QGuiApplication application(argumentCount, arguments);
	configureApplicationIdentity(application);
	LocalizationManager localization;
	localization.setLanguage(LocalizationManager::configuredLanguage());
	applyStoredLoggingLevelSelection();
	qCInfo(applicationLog) << "Starting OpenTV Inspector";
	SingleInstanceGuard singleInstance {
		QStringLiteral("opentv-inspector")
	};
	if (!singleInstance.tryAcquire())
	{
		qCWarning(applicationLog) << "OpenTV Inspector is already running";
		return 0;
	}
	AppController controller;
	InspectorController inspector(controller);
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
	engine.setInitialProperties({
		{QStringLiteral("appController"), QVariant::fromValue(&controller)},
		{QStringLiteral("inspector"), QVariant::fromValue(&inspector)}
	});
	engine.loadFromModule("OpenTVViewer", "Main");

	if (engine.rootObjects().isEmpty())
	{
		qCCritical(applicationLog) << "Unable to load the inspector QML root object";
		return 1;
	}

	auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
	if (!window)
	{
		qCCritical(applicationLog) << "The inspector root object is not a window";
		return 1;
	}
	observeRenderingDevice(*window, controller);
	window->show();
	const auto result = application.exec();
	qCInfo(applicationLog) << "OpenTV Inspector stopped with code" << result;
	return result;
}
