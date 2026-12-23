#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

class AppController;

class OscamManager final : public QObject
{
	Q_OBJECT

public:
	explicit OscamManager(
		AppController& appController,
		QObject *parent = nullptr);
	~OscamManager() override;

	[[nodiscard]] bool isRunning() const;

private:
	void synchronize();
	void start();
	void stop();
	void scheduleRestart();
	[[nodiscard]] QString resolvedExecutable() const;

	AppController& _appController;
	QProcess _process;
	QTimer _restartTimer;
	QTimer _stopTimer;
	QString _runningExecutable;
	bool _stopRequested {};
	bool _shuttingDown {};
};
