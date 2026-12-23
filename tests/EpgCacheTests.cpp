#include "EpgCache.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>

#include <cassert>

namespace
{
	EpgEvent makeEvent(
		const QString& channelIdentity,
		quint16 eventId,
		const QDateTime& startTime,
		const QDateTime& endTime,
		const QString& title)
	{
		return {
			channelIdentity,
			eventId,
			startTime,
			endTime,
			title,
			QStringLiteral("Subtitle"),
			QStringLiteral("Description")
		};
	}
}

int main(int argumentCount, char *arguments[])
{
	QCoreApplication application(argumentCount, arguments);
	QTemporaryDir temporaryDirectory;
	assert(temporaryDirectory.isValid());
	const auto cachePath = QDir(temporaryDirectory.path()).filePath(
		QStringLiteral("cache/epg.sqlite"));
	const auto now = QDateTime::currentDateTimeUtc();
	const auto channelIdentity = QStringLiteral("satellite:192:1:101");

	{
		EpgCache cache(cachePath);
		assert(cache.isOpen());
		assert(cache.databasePath() == cachePath);

		const QVector<EpgEvent> events {
			makeEvent(
				channelIdentity,
				1,
				now.addSecs(-27 * 60 * 60),
				now.addSecs(-25 * 60 * 60),
				QStringLiteral("Expired")),
			makeEvent(
				channelIdentity,
				2,
				now.addSecs(-24 * 60 * 60),
				now.addSecs(-23 * 60 * 60),
				QStringLiteral("Recent")),
			makeEvent(
				channelIdentity,
				3,
				now.addSecs(60 * 60),
				now.addSecs(2 * 60 * 60),
				QStringLiteral("Future"))
		};
		assert(cache.store(events, now));
		assert(cache.pruneExpired(now) == 1);

		auto cachedEvents = cache.events(
			channelIdentity,
			now.addSecs(-30 * 60 * 60),
			now.addSecs(4 * 60 * 60));
		assert(cachedEvents.size() == 2);
		assert(cachedEvents[0].eventId == 2);
		assert(cachedEvents[0].title == QStringLiteral("Recent"));
		assert(cachedEvents[1].eventId == 3);

		auto updatedEvent = events[1];
		updatedEvent.title = QStringLiteral("Updated recent programme");
		assert(cache.store({updatedEvent}, now));
		cachedEvents = cache.events(
			channelIdentity,
			now.addSecs(-30 * 60 * 60),
			now.addSecs(4 * 60 * 60));
		assert(cachedEvents.size() == 2);
		assert(cachedEvents[0].title
			== QStringLiteral("Updated recent programme"));
		updatedEvent.startTime = updatedEvent.startTime.addSecs(5 * 60);
		updatedEvent.endTime = updatedEvent.endTime.addSecs(5 * 60);
		assert(cache.store({updatedEvent}, now));
		cachedEvents = cache.events(
			channelIdentity,
			now.addSecs(-30 * 60 * 60),
			now.addSecs(4 * 60 * 60));
		assert(cachedEvents.size() == 2);
		assert(cachedEvents[0].startTime.toSecsSinceEpoch()
			== updatedEvent.startTime.toSecsSinceEpoch());
		assert(cache.store({events[0]}, now));
	}

	{
		EpgCache reopenedCache(cachePath);
		assert(reopenedCache.isOpen());
		const auto cachedEvents = reopenedCache.events(
			channelIdentity,
			now.addSecs(-30 * 60 * 60),
			now.addSecs(4 * 60 * 60));
		assert(cachedEvents.size() == 2);
		assert(cachedEvents[0].title
			== QStringLiteral("Updated recent programme"));
	}

	const auto optionalTextPath = temporaryDirectory.filePath(QStringLiteral("optional-text.sqlite"));
	{
		EpgCache cache(optionalTextPath);
		auto event = makeEvent(channelIdentity, 1, now, now.addSecs(3600),
			QStringLiteral("Programme without a description"));
		event.subtitle = {};
		event.description = {};
		assert(cache.store({event}, now));
		auto cachedEvents = cache.events(channelIdentity, now, now.addSecs(3600));
		assert(cachedEvents.size() == 1);
		assert(cachedEvents.front().title == event.title);
		assert(cachedEvents.front().subtitle.isEmpty());
		assert(cachedEvents.front().description.isEmpty());

		event.title = {};
		assert(cache.store({event}, now));
		cachedEvents = cache.events(channelIdentity, now, now.addSecs(3600));
		assert(cachedEvents.size() == 1);
		assert(cachedEvents.front().title.isEmpty());
	}
	{
		EpgCache cache(optionalTextPath);
		const auto cachedEvents = cache.events(channelIdentity, now, now.addSecs(3600));
		assert(cachedEvents.size() == 1);
		assert(cachedEvents.front().title.isEmpty());
		assert(cachedEvents.front().subtitle.isEmpty());
		assert(cachedEvents.front().description.isEmpty());
	}
}
