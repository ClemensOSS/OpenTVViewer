#include "ChannelSessionData.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>

#include <cassert>

namespace
{
	void waitForLoad(ChannelSessionData& data)
	{
		QEventLoop loop;
		bool loaded = false;
		QObject::connect(&data, &ChannelSessionData::changed, &loop, [&]()
			{
				loaded = true;
				loop.quit();
			});
		QTimer::singleShot(2000, &loop, &QEventLoop::quit);
		loop.exec();
		assert(loaded);
	}
}

int main(int argumentCount, char** arguments)
{
	QCoreApplication application(argumentCount, arguments);
	QTemporaryDir directory;
	assert(directory.isValid());
	const auto databasePath = directory.filePath(QStringLiteral("epg.sqlite"));
	const auto sessionPath = directory.filePath(QStringLiteral("session.ini"));
	const auto now = QDateTime::currentDateTimeUtc();
	const auto identity = QStringLiteral("channel");
	const EpgEvent past {identity, 1, now.addSecs(-20 * 3600),
		now.addSecs(-19 * 3600), QStringLiteral("Earlier programme"), {}, {}};
	const EpgEvent tomorrow {identity, 2, now.addDays(1),
		now.addDays(1).addSecs(3600), QStringLiteral("Tomorrow's programme"), {}, {}};
	const EpgEvent later {identity, 3, now.addDays(3),
		now.addDays(3).addSecs(3600), QStringLiteral("Later programme"), {}, {}};
	{
		EpgCache cache(databasePath);
		assert(cache.store({past, tomorrow, later}));
	}

	{
		ChannelSessionData data(databasePath, sessionPath);
		assert(data.events(identity, tomorrow.startTime, tomorrow.endTime).isEmpty());
		waitForLoad(data);
		assert(data.events(identity, tomorrow.startTime, tomorrow.endTime).size() == 1);

		assert(data.events(identity, past.startTime, past.endTime).isEmpty());
		waitForLoad(data);
		const auto earlier = data.events(identity, past.startTime, past.endTime);
		assert(earlier.size() == 1 && earlier.front().title == past.title);
		assert(data.events(identity, tomorrow.startTime, tomorrow.endTime).size() == 1);

		assert(data.events(identity, later.startTime, later.endTime).isEmpty());
		waitForLoad(data);
		assert(data.events(identity, later.startTime, later.endTime).size() == 1);
		assert(data.events(identity, past.startTime, past.endTime).size() == 1);
		assert(data.events(identity, tomorrow.startTime, tomorrow.endTime).size() == 1);
	}

	{
		ChannelSessionData data(databasePath, sessionPath);
		assert(data.events(identity, tomorrow.startTime, tomorrow.endTime).isEmpty());
		assert(data.store({{QStringLiteral("other channel"), 1, now,
			now.addSecs(3600), QStringLiteral("Unrelated broadcast update"), {}, {}}}));
		waitForLoad(data);
		const auto loaded = data.events(identity, tomorrow.startTime, tomorrow.endTime);
		assert(loaded.size() == 1 && loaded.front().title == tomorrow.title);
	}

	{
		ChannelSessionData data(databasePath, sessionPath);
		assert(data.events(identity, tomorrow.startTime, tomorrow.endTime).isEmpty());
		auto updated = tomorrow;
		updated.title = QStringLiteral("Updated during loading");
		assert(data.store({updated}));
		waitForLoad(data);
		auto loaded = data.events(identity, tomorrow.startTime, tomorrow.endTime);
		assert(loaded.size() == 1 && loaded.front().title == updated.title);
		waitForLoad(data);
		loaded = data.events(identity, tomorrow.startTime, tomorrow.endTime);
		assert(loaded.size() == 1 && loaded.front().title == updated.title);
	}
}
