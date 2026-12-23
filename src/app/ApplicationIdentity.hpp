#pragma once

#include <QString>

class QGuiApplication;

void configureApplicationIdentity(
	QGuiApplication& application,
	const QString& desktopFileName = {});
