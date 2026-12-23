#include "ApplicationIdentity.hpp"

#include <QGuiApplication>
#include <QIcon>

void configureApplicationIdentity(
	QGuiApplication& application,
	const QString& desktopFileName)
{
	application.setWindowIcon(QIcon(QStringLiteral(
		":/icons/opentvviewer.png")));
	if (!desktopFileName.isEmpty())
	{
		application.setDesktopFileName(desktopFileName);
	}
}
