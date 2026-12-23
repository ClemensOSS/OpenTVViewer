#include "ChannelSessionData.hpp"

#include <QSettings>
#include <algorithm>
#include <atomic>
#include <utility>

struct ChannelSessionData::WorkerState
{
	std::unique_ptr<EpgCache> cache;
	QString sessionPath;
	std::atomic<quint64> selectionRevision {};
};

ChannelSessionData::ChannelSessionData(QString databasePath, QString sessionPath)
	: _worker(new QObject), _state(std::make_shared<WorkerState>())
{
	_state->sessionPath = std::move(sessionPath);
	_worker->moveToThread(&_thread);
	connect(&_thread, &QThread::finished, _worker, &QObject::deleteLater);
	_thread.setObjectName(QStringLiteral("Channel session storage"));
	_thread.start();
	QMetaObject::invokeMethod(_worker, [state = _state, path = std::move(databasePath)]()
		{ state->cache = std::make_unique<EpgCache>(path); }, Qt::QueuedConnection);
}

ChannelSessionData::~ChannelSessionData()
{
	// Drain accepted writes at application shutdown, never during selection.
	QMetaObject::invokeMethod(_worker, [state = _state]()
		{
			state->cache.reset();
			QThread::currentThread()->quit();
		}, Qt::QueuedConnection);
	_thread.wait();
}

QVector<EpgEvent> ChannelSessionData::events(const QString& identity,
	const QDateTime& from, const QDateTime& until)
{
	Q_ASSERT(QThread::currentThread() == thread());
	if (identity.isEmpty() || !from.isValid() || !until.isValid() || until <= from)
	{
		return {};
	}
	auto& snapshot = _snapshots[identity];
	if (!snapshot.loading && (!snapshot.loadedFrom.isValid()
		|| from < snapshot.loadedFrom || until > snapshot.loadedUntil))
	{
		snapshot.loading = true;
		const auto revision = snapshot.revision;
		const auto loadFrom = snapshot.loadedFrom.isValid()
			? std::min(snapshot.loadedFrom, from.addDays(-1)) : from.addDays(-1);
		const auto loadUntil = snapshot.loadedUntil.isValid()
			? std::max(snapshot.loadedUntil, until.addDays(1)) : until.addDays(1);
		QMetaObject::invokeMethod(_worker,
			[this, state = _state, identity, loadFrom, loadUntil, revision]()
			{
				auto result = state->cache->events(identity, loadFrom, loadUntil);
				QMetaObject::invokeMethod(this,
					[this, identity, loadFrom, loadUntil, revision, result = std::move(result)]() mutable
					{
						auto& snapshot = _snapshots[identity];
						snapshot.loading = false;
						if (revision == snapshot.revision)
						{
							snapshot.events = std::move(result);
							snapshot.loadedFrom = loadFrom;
							snapshot.loadedUntil = loadUntil;
						}
						emit changed();
					}, Qt::QueuedConnection);
			}, Qt::QueuedConnection);
	}
	QVector<EpgEvent> result;
	for (const auto& event : std::as_const(snapshot.events))
	{
		if (event.endTime > from && event.startTime < until)
		{
			result.push_back(event);
		}
	}
	std::sort(result.begin(), result.end(), [](const EpgEvent& left, const EpgEvent& right)
		{ return left.startTime < right.startTime; });
	return result;
}

bool ChannelSessionData::store(const QVector<EpgEvent>& events)
{
	Q_ASSERT(QThread::currentThread() == thread());
	if (events.isEmpty())
	{
		return true;
	}
	const auto oldest = QDateTime::currentDateTimeUtc().addDays(-1);
	for (const auto& event : events)
	{
		// Broadcast EPG may cover thousands of other services. Keep GUI
		// snapshots only for channels that the UI has actually requested.
		const auto found = _snapshots.find(event.channelIdentity);
		if (found == _snapshots.end())
		{
			continue;
		}
		auto& snapshot = found.value();
		++snapshot.revision;
		snapshot.events.removeIf([&](const EpgEvent& old)
			{ return old.eventId == event.eventId || old.endTime < oldest; });
		snapshot.events.push_back(event);
	}
	QMetaObject::invokeMethod(_worker, [state = _state, events]()
		{ state->cache->store(events); }, Qt::QueuedConnection);
	return true;
}

void ChannelSessionData::rememberChannel(QString identity)
{
	const auto revision = ++_state->selectionRevision;
	QMetaObject::invokeMethod(_worker, [state = _state, revision, identity = std::move(identity)]()
		{
			if (revision != state->selectionRevision.load())
			{
				return;
			}
			QSettings settings(state->sessionPath, QSettings::IniFormat);
			settings.setValue(QStringLiteral("lastChannelIdentity"), identity);
			settings.sync();
		}, Qt::QueuedConnection);
}

QString ChannelSessionData::rememberedChannel(const QString& path, const QString& fallback)
{
	QSettings settings(path, QSettings::IniFormat);
	return settings.value(QStringLiteral("lastChannelIdentity"), fallback).toString();
}
