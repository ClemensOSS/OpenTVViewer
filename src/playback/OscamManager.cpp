#include "OscamManager.hpp"

#include "AppController.hpp"

#include <QFileInfo>
#include <QLoggingCategory>
#include <QStandardPaths>
#include <QTimer>

Q_LOGGING_CATEGORY(oscamManagerLog, "opentv.oscam.process", QtWarningMsg)

OscamManager::OscamManager(
	AppController& appController,
	QObject *parent)
	: QObject(parent),
	  _appController(appController)
{
	_restartTimer.setSingleShot(true);
	_restartTimer.setInterval(2000);
	_stopTimer.setSingleShot(true);
	_stopTimer.setInterval(1500);
	QObject::connect(&_restartTimer, &QTimer::timeout,
		this, &OscamManager::synchronize);
	QObject::connect(&_stopTimer, &QTimer::timeout,
		&_process, &QProcess::kill);
	QObject::connect(&_process, &QProcess::started, this, [this]()
		{
			if (_stopRequested)
			{
				_process.terminate();
			}
		});
	_process.setProcessChannelMode(QProcess::MergedChannels);
	QObject::connect(
		&_process,
		&QProcess::readyReadStandardOutput,
		this,
		[this]()
		{
			const auto output = _process.readAllStandardOutput().trimmed();
			if (!output.isEmpty())
			{
				qCInfo(oscamManagerLog).noquote() << output;
			}
		});
	QObject::connect(
		&_process,
		&QProcess::errorOccurred,
		this,
		[this](QProcess::ProcessError error)
		{
			if (_stopRequested && error == QProcess::Crashed)
			{
				return;
			}
			qCWarning(oscamManagerLog)
				<< "OSCam process error" << static_cast<int>(error);
			if (error == QProcess::FailedToStart)
			{
				_stopTimer.stop();
				_stopRequested = false;
				_runningExecutable.clear();
				scheduleRestart();
			}
		});
	QObject::connect(
		&_process,
		qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
		this,
		[this](int exitCode, QProcess::ExitStatus exitStatus)
		{
			_stopTimer.stop();
			const auto expectedStop = _stopRequested;
			_stopRequested = false;
			if (expectedStop)
			{
				qCInfo(oscamManagerLog)
					<< "OSCam stopped with code" << exitCode
					<< "and status" << static_cast<int>(exitStatus);
			}
			else if (exitCode == 0 && exitStatus == QProcess::NormalExit)
			{
				qCInfo(oscamManagerLog) << "OSCam exited normally";
			}
			else
			{
				qCWarning(oscamManagerLog)
					<< "OSCam exited with code" << exitCode
					<< "and status" << static_cast<int>(exitStatus);
			}
			_runningExecutable.clear();
			if (expectedStop && !_shuttingDown)
			{
				QTimer::singleShot(0, this, &OscamManager::synchronize);
			}
			else if (!expectedStop)
			{
				scheduleRestart();
			}
		});
	QObject::connect(
		&_appController,
		&AppController::conditionalAccessSettingsChanged,
		this,
		&OscamManager::synchronize);
	QObject::connect(
		&_appController,
		&AppController::oscamConfigurationChanged,
		this,
		[this]()
		{
			stop();
			synchronize();
		});
	synchronize();
}

OscamManager::~OscamManager()
{
	_shuttingDown = true;
	_restartTimer.stop();
	stop();
	if (isRunning() && !_process.waitForFinished(1500))
	{
		_process.kill();
		_process.waitForFinished(1500);
	}
}

bool OscamManager::isRunning() const
{
	return _process.state() != QProcess::NotRunning;
}

void OscamManager::synchronize()
{
	if (!_appController.oscamAutoStartEnabled())
	{
		_restartTimer.stop();
		stop();
		return;
	}

	const auto executable = resolvedExecutable();
	if (isRunning())
	{
		if (executable != _runningExecutable)
		{
			stop();
		}
		return;
	}
	start();
}

void OscamManager::start()
{
	_restartTimer.stop();
	_stopRequested = false;
	const auto executable = resolvedExecutable();
	if (executable.isEmpty())
	{
		qCWarning(oscamManagerLog)
			<< "Unable to resolve OSCam executable"
			<< _appController.oscamExecutable();
		scheduleRestart();
		return;
	}

	_runningExecutable = executable;
	_process.setProgram(executable);
	_process.setArguments({
		QStringLiteral("-c"),
		_appController.oscamConfigDirectory(),
		QStringLiteral("-t"),
		_appController.oscamConfigDirectory() + QStringLiteral("/runtime")
	});
	qCInfo(oscamManagerLog)
		<< "Starting OSCam from" << executable
		<< "with configuration" << _appController.oscamConfigDirectory();
	_process.start();
}

void OscamManager::stop()
{
	if (!isRunning())
	{
		_stopTimer.stop();
		_runningExecutable.clear();
		_stopRequested = false;
		return;
	}
	if (_stopRequested)
	{
		return;
	}

	qCInfo(oscamManagerLog) << "Stopping viewer-owned OSCam process";
	_stopRequested = true;
	_process.terminate();
	_stopTimer.start();
}

void OscamManager::scheduleRestart()
{
	if (_shuttingDown || _restartTimer.isActive()
		|| !_appController.oscamAutoStartEnabled())
	{
		return;
	}
	_restartTimer.start();
}

QString OscamManager::resolvedExecutable() const
{
	const auto executable = _appController.oscamExecutable();
	if (executable.contains(QLatin1Char {'/'})
		|| executable.contains(QLatin1Char {'\\'}))
	{
		const QFileInfo information(executable);
		return information.isFile() && information.isExecutable()
			? information.absoluteFilePath()
			: QString {};
	}
	return QStandardPaths::findExecutable(executable);
}
