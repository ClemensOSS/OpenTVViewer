#include "EpgCache.hpp"

#include "Logging.hpp"

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>
#include <QUuid>

#include <utility>

namespace
{
	constexpr qint64 RetentionSeconds = 24 * 60 * 60;
	constexpr qint64 CleanupIntervalSeconds = 6 * 60 * 60;
}

EpgCache::EpgCache(QString databasePath)
	: _databasePath(std::move(databasePath)),
	  _connectionName(
		QStringLiteral("opentv-epg-%1").arg(
			QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
	if (initialize())
	{
		pruneExpired();
	}
}

EpgCache::~EpgCache()
{
	if (_database.isValid())
	{
		_database.close();
		_database = QSqlDatabase {};
	}
	QSqlDatabase::removeDatabase(_connectionName);
}

bool EpgCache::isOpen() const
{
	return _database.isOpen();
}

QString EpgCache::databasePath() const
{
	return _databasePath;
}

bool EpgCache::store(
	const QVector<EpgEvent>& events,
	const QDateTime& now)
{
	if (!_database.isOpen())
	{
		return false;
	}
	if (events.isEmpty())
	{
		return true;
	}
	if (!_database.transaction())
	{
		qCWarning(storageLog).noquote()
			<< "Unable to begin EPG cache transaction:"
			<< _database.lastError().text();
		return false;
	}

	QSqlQuery query(_database);
	QSqlQuery removeMovedEvent(_database);
	removeMovedEvent.prepare(QStringLiteral(
		"DELETE FROM epg_events "
		"WHERE channel_identity = ? AND event_id = ? AND start_time <> ?"));
	query.prepare(QStringLiteral(
		"INSERT INTO epg_events ("
		"channel_identity, event_id, start_time, end_time, title, subtitle, "
		"description, updated_at) "
		"VALUES (?, ?, ?, ?, COALESCE(?, ''), COALESCE(?, ''), COALESCE(?, ''), ?) "
		"ON CONFLICT(channel_identity, event_id, start_time) DO UPDATE SET "
		"end_time = excluded.end_time, title = excluded.title, "
		"subtitle = excluded.subtitle, description = excluded.description, "
		"updated_at = excluded.updated_at"));
	const auto updatedAt = now.toUTC().toSecsSinceEpoch();
	for (const auto& event : events)
	{
		if (event.channelIdentity.isEmpty()
			|| !event.startTime.isValid()
			|| !event.endTime.isValid()
			|| event.endTime <= event.startTime)
		{
			qCWarning(storageLog)
				<< "Refusing to cache an invalid EPG event for"
				<< event.channelIdentity;
			_database.rollback();
			return false;
		}
		const auto startTime = event.startTime.toUTC().toSecsSinceEpoch();
		removeMovedEvent.bindValue(0, event.channelIdentity);
		removeMovedEvent.bindValue(1, event.eventId);
		removeMovedEvent.bindValue(2, startTime);
		if (!removeMovedEvent.exec())
		{
			qCWarning(storageLog).noquote()
				<< "Unable to replace moved EPG event:"
				<< removeMovedEvent.lastError().text();
			_database.rollback();
			return false;
		}

		query.bindValue(0, event.channelIdentity);
		query.bindValue(1, event.eventId);
		query.bindValue(2, startTime);
		query.bindValue(3, event.endTime.toUTC().toSecsSinceEpoch());
		query.bindValue(4, event.title);
		query.bindValue(5, event.subtitle);
		query.bindValue(6, event.description);
		query.bindValue(7, updatedAt);
		if (!query.exec())
		{
			qCWarning(storageLog).noquote()
				<< "Unable to store EPG event:"
				<< query.lastError().text();
			_database.rollback();
			return false;
		}
	}

	if (!_database.commit())
	{
		qCWarning(storageLog).noquote()
			<< "Unable to commit EPG cache transaction:"
			<< _database.lastError().text();
		return false;
	}

	if (_lastCleanupSeconds == 0
		|| updatedAt - _lastCleanupSeconds >= CleanupIntervalSeconds)
	{
		pruneExpired(now);
	}
	return true;
}

QVector<EpgEvent> EpgCache::events(
	const QString& channelIdentity,
	const QDateTime& from,
	const QDateTime& until) const
{
	QVector<EpgEvent> result;
	if (!_database.isOpen()
		|| channelIdentity.isEmpty()
		|| !from.isValid()
		|| !until.isValid()
		|| until <= from)
	{
		return result;
	}

	QSqlQuery query(_database);
	query.prepare(QStringLiteral(
		"SELECT event_id, start_time, end_time, title, subtitle, description "
		"FROM epg_events "
		"WHERE channel_identity = ? AND end_time > ? AND start_time < ? "
		"ORDER BY start_time, event_id"));
	query.addBindValue(channelIdentity);
	query.addBindValue(from.toUTC().toSecsSinceEpoch());
	query.addBindValue(until.toUTC().toSecsSinceEpoch());
	if (!query.exec())
	{
		qCWarning(storageLog).noquote()
			<< "Unable to read EPG cache:"
			<< query.lastError().text();
		return result;
	}

	while (query.next())
	{
		result.push_back({
			channelIdentity,
			static_cast<quint16>(query.value(0).toUInt()),
			QDateTime::fromSecsSinceEpoch(
				query.value(1).toLongLong(), QTimeZone::UTC),
			QDateTime::fromSecsSinceEpoch(
				query.value(2).toLongLong(), QTimeZone::UTC),
			query.value(3).toString(),
			query.value(4).toString(),
			query.value(5).toString()
		});
	}
	return result;
}

int EpgCache::pruneExpired(const QDateTime& now)
{
	if (!_database.isOpen() || !now.isValid())
	{
		return -1;
	}

	const auto nowSeconds = now.toUTC().toSecsSinceEpoch();
	QSqlQuery query(_database);
	query.prepare(QStringLiteral("DELETE FROM epg_events WHERE end_time < ?"));
	query.addBindValue(nowSeconds - RetentionSeconds);
	if (!query.exec())
	{
		qCWarning(storageLog).noquote()
			<< "Unable to remove expired EPG events:"
			<< query.lastError().text();
		return -1;
	}
	_lastCleanupSeconds = nowSeconds;
	if (query.numRowsAffected() > 0)
	{
		qCInfo(storageLog)
			<< "Removed" << query.numRowsAffected()
			<< "expired EPG events";
	}
	return static_cast<int>(query.numRowsAffected());
}

bool EpgCache::initialize()
{
	if (_databasePath.isEmpty())
	{
		qCWarning(storageLog) << "Unable to open EPG cache without a path";
		return false;
	}

	const QFileInfo databaseInfo(_databasePath);
	if (!QDir {}.mkpath(databaseInfo.absolutePath()))
	{
		qCWarning(storageLog)
			<< "Unable to create EPG cache directory"
			<< databaseInfo.absolutePath();
		return false;
	}

	_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), _connectionName);
	_database.setDatabaseName(_databasePath);
	_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
	if (!_database.open())
	{
		qCWarning(storageLog).noquote()
			<< "Unable to open EPG cache" << _databasePath + QStringLiteral(":")
			<< _database.lastError().text();
		return false;
	}

	const auto initialized = execute(
		QStringLiteral("PRAGMA journal_mode = WAL"),
		QStringLiteral("configure EPG cache journal"))
		&& execute(
			QStringLiteral(
				"CREATE TABLE IF NOT EXISTS epg_events ("
				"channel_identity TEXT NOT NULL, "
				"event_id INTEGER NOT NULL, "
				"start_time INTEGER NOT NULL, "
				"end_time INTEGER NOT NULL, "
				"title TEXT NOT NULL DEFAULT '', "
				"subtitle TEXT NOT NULL DEFAULT '', "
				"description TEXT NOT NULL DEFAULT '', "
				"updated_at INTEGER NOT NULL, "
				"PRIMARY KEY(channel_identity, event_id, start_time))"),
			QStringLiteral("create EPG cache schema"))
		&& execute(
			QStringLiteral(
				"CREATE INDEX IF NOT EXISTS epg_events_end_time "
				"ON epg_events(end_time)"),
			QStringLiteral("create EPG expiry index"))
		&& execute(
			QStringLiteral("PRAGMA user_version = 1"),
			QStringLiteral("set EPG cache schema version"));
	if (!initialized)
	{
		_database.close();
	}
	return initialized;
}

bool EpgCache::execute(const QString& statement, const QString& context)
{
	QSqlQuery query(_database);
	if (query.exec(statement))
	{
		return true;
	}
	qCWarning(storageLog).noquote()
		<< "Unable to" << context + QStringLiteral(":")
		<< query.lastError().text();
	return false;
}
