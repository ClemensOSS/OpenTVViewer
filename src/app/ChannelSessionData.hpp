#pragma once

#include "EpgCache.hpp"

#include <QObject>
#include <QHash>
#include <QThread>
#include <memory>

// The GUI owns snapshots only. Database and session-file access belongs to
// the worker, including destruction of its database connection.
class ChannelSessionData final : public QObject
{
	Q_OBJECT
public:
	ChannelSessionData(QString databasePath, QString sessionPath);
	~ChannelSessionData() override;
	QVector<EpgEvent> events(const QString& identity, const QDateTime& from,
		const QDateTime& until);
	bool store(const QVector<EpgEvent>& events);
	void rememberChannel(QString identity);
	static QString rememberedChannel(const QString& path, const QString& fallback);

signals:
	void changed();

private:
	struct WorkerState;
	struct Snapshot
	{
		QVector<EpgEvent> events;
		QDateTime loadedFrom;
		QDateTime loadedUntil;
		quint64 revision {};
		bool loading {};
	};

	QThread _thread;
	QObject* _worker;
	std::shared_ptr<WorkerState> _state;
	QHash<QString, Snapshot> _snapshots;
};
