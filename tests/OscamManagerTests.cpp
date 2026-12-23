#include "AppController.hpp"
#include "OscamManager.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cassert>

namespace
{
	QStringList warningMessages;

	void captureMessages(
		QtMsgType type,
		const QMessageLogContext&,
		const QString& message)
	{
		if (type == QtWarningMsg)
		{
			warningMessages.push_back(message);
		}
	}

	void writeExecutable(const QString& path, const QByteArray& script)
	{
		QFile executable(path);
		assert(executable.open(QIODevice::WriteOnly));
		assert(executable.write(script) == script.size());
		executable.close();
		assert(executable.setPermissions(
			QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
	}

	template<typename Predicate>
	bool waitFor(Predicate predicate, int timeoutMilliseconds)
	{
		QElapsedTimer timer;
		timer.start();
		while (!predicate() && timer.elapsed() < timeoutMilliseconds)
		{
			QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
			QThread::msleep(10);
		}
		return predicate();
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
		"XDG_DATA_HOME",
		(temporaryDirectory.path() + QStringLiteral("/data")).toUtf8());

	QCoreApplication application(argumentCount, arguments);
	QCoreApplication::setApplicationName(QStringLiteral("OpenTVViewer"));

	const auto markerPath = temporaryDirectory.path()
		+ QStringLiteral("/oscam-started");
	const auto executablePath = temporaryDirectory.path()
		+ QStringLiteral("/fake-oscam");
	const auto script = QStringLiteral(
		"#!/bin/sh\n"
		"trap 'exit 15' TERM\n"
		"touch '%1'\n"
		"while :; do sleep 1; done\n").arg(markerPath).toUtf8();
	writeExecutable(executablePath, script);

	AppController controller;
	assert(controller.applyConditionalAccessSettings(
		false,
		QStringLiteral("127.0.0.1"),
		17992,
		true,
		false,
		true,
		executablePath));

	const auto previousHandler = qInstallMessageHandler(captureMessages);
	{
		OscamManager manager(controller);
		assert(waitFor(
			[&markerPath]()
			{
				return QFile::exists(markerPath);
			},
			2000));
		warningMessages.clear();
		assert(controller.applyConditionalAccessSettings(
			false,
			QStringLiteral("127.0.0.1"),
			17992,
			false,
			false,
			false,
			executablePath));
		assert(waitFor(
			[&manager]()
			{
				return !manager.isRunning();
			},
			2000));
	}
	for (const auto& message : warningMessages)
	{
		assert(!message.contains(QStringLiteral("OSCam exited")));
		assert(!message.contains(QStringLiteral("OSCam process error")));
	}

	const auto setAutoStart = [&controller, &executablePath](bool enabled)
	{
		assert(controller.applyConditionalAccessSettings(
			false, QStringLiteral("127.0.0.1"), 17992,
			enabled, false, enabled, executablePath));
	};
	const auto started = [&markerPath]() { return QFile::exists(markerPath); };
	assert(QFile::remove(markerPath));
	writeExecutable(executablePath, QStringLiteral(
		"#!/bin/sh\n"
		"trap '' TERM\n"
		"touch '%1'\n"
		"exec sleep 30\n").arg(markerPath).toUtf8());
	setAutoStart(true);
	{
		OscamManager manager(controller);
		assert(waitFor(started, 2000));
		QElapsedTimer timer;
		timer.start();
		setAutoStart(false);
		assert(timer.elapsed() < 500);
		bool heartbeat = false;
		QTimer::singleShot(50, &application, [&heartbeat]() { heartbeat = true; });
		assert(waitFor([&heartbeat]() { return heartbeat; }, 500));
		assert(manager.isRunning());
		assert(waitFor([&manager]() { return !manager.isRunning(); }, 2500));
	}

	assert(QFile::remove(markerPath));
	writeExecutable(executablePath, "#!/nonexistent/opentv-test-interpreter\n");
	warningMessages.clear();
	setAutoStart(true);
	{
		OscamManager manager(controller);
		assert(waitFor([]()
			{
				return warningMessages.join(QLatin1Char {'\n'}).contains(
					QStringLiteral("OSCam process error"));
			}, 2000));
		writeExecutable(executablePath, QStringLiteral(
			"#!/bin/sh\n"
			"touch '%1'\n"
			"exec sleep 30\n").arg(markerPath).toUtf8());
		assert(waitFor(started, 4000));
		assert(QFile::remove(markerPath));
		setAutoStart(false);
		setAutoStart(true);
		assert(waitFor(started, 2500));
		setAutoStart(false);
		assert(waitFor([&manager]() { return !manager.isRunning(); }, 2500));
	}
	qInstallMessageHandler(previousHandler);
	return 0;
}
