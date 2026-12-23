#pragma once

#include <QDateTime>
#include <QSqlDatabase>
#include <QString>
#include <QVector>

struct EpgEvent
{
	QString channelIdentity;
	quint16 eventId {};
	QDateTime startTime;
	QDateTime endTime;
	QString title;
	QString subtitle;
	QString description;
};

class EpgCache final
{
public:
	explicit EpgCache(QString databasePath);
	~EpgCache();

	EpgCache(const EpgCache&) = delete;
	EpgCache& operator=(const EpgCache&) = delete;

	[[nodiscard]] bool isOpen() const;
	[[nodiscard]] QString databasePath() const;
	bool store(
		const QVector<EpgEvent>& events,
		const QDateTime& now = QDateTime::currentDateTimeUtc());
	[[nodiscard]] QVector<EpgEvent> events(
		const QString& channelIdentity,
		const QDateTime& from,
		const QDateTime& until) const;
	int pruneExpired(
		const QDateTime& now = QDateTime::currentDateTimeUtc());

private:
	bool initialize();
	bool execute(const QString& statement, const QString& context);

	QString _databasePath;
	QString _connectionName;
	QSqlDatabase _database;
	qint64 _lastCleanupSeconds {};
};
