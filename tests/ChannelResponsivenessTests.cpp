#include "ChannelSessionData.hpp"
#include "LatestTaskDispatcher.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <cassert>
#include <future>

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	QThread backend;
	auto* target = new QObject;
	target->moveToThread(&backend);
	QObject::connect(&backend, &QThread::finished, target, &QObject::deleteLater);
	backend.start();
	LatestTaskDispatcher requests;
	std::promise<void> entered;
	std::promise<void> release;
	auto releaseFuture = release.get_future();
	requests.submit(target, [&]()
		{
			assert(QThread::currentThread() == &backend);
			entered.set_value();
			releaseFuture.wait();
		});
	assert(entered.get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready);
	QEventLoop loop;
	QTimer timer;
	int selections = 0;
	int executed = 0;
	QObject::connect(&timer, &QTimer::timeout, &loop, [&]()
		{
			const auto selection = ++selections;
			requests.submit(target, [&, selection]()
				{
					++executed;
					assert(selection == 100);
					QMetaObject::invokeMethod(&loop, &QEventLoop::quit, Qt::QueuedConnection);
				});
			if (selection == 100)
			{
				timer.stop();
				release.set_value();
			}
		});
	QTimer timeout;
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, []() { assert(false); });
	timeout.start(5000);
	timer.start(0);
	loop.exec();
	backend.quit();
	backend.wait();
	assert(selections == 100 && executed == 1);

	QTemporaryDir directory;
	assert(directory.isValid());
	const auto databasePath = directory.filePath(QStringLiteral("epg.sqlite"));
	const auto sessionPath = directory.filePath(QStringLiteral("session.ini"));
	{
		ChannelSessionData data(databasePath, sessionPath);
		QEventLoop loaded;
		QObject::connect(&data, &ChannelSessionData::changed, &loaded, &QEventLoop::quit);
		const auto now = QDateTime::currentDateTimeUtc();
		assert(data.events(QStringLiteral("channel"), now, now.addDays(1)).isEmpty());
		QTimer::singleShot(5000, &loaded, []() { assert(false); });
		loaded.exec();
		auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("test-lock"));
		database.setDatabaseName(databasePath);
		assert(database.open());
		{
			QSqlQuery lock(database);
			assert(lock.exec(QStringLiteral("BEGIN IMMEDIATE")));
			assert(data.store({{QStringLiteral("channel"), 1, now, now.addSecs(3600),
				QStringLiteral("Live title"), {}, {}}}));
			QEventLoop responsive;
			int ticks = 0;
			QTimer heartbeat;
			QObject::connect(&heartbeat, &QTimer::timeout, &responsive, [&]()
				{
					++ticks;
					data.rememberChannel(QString::number(ticks));
					const auto events = data.events(QStringLiteral("channel"), now, now.addDays(1));
					assert(events.size() == 1 && events[0].title == QStringLiteral("Live title"));
					if (ticks == 20)
					{
						assert(lock.exec(QStringLiteral("COMMIT")));
						responsive.quit();
					}
				});
			QTimer::singleShot(2000, &responsive, []() { assert(false); });
			heartbeat.start(5);
			responsive.exec();
			assert(ticks == 20);
		}
		database.close();
		database = {};
		QSqlDatabase::removeDatabase(QStringLiteral("test-lock"));
	}
	assert(ChannelSessionData::rememberedChannel(sessionPath, {}) == QStringLiteral("20"));
}
