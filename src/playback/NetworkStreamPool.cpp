#include "NetworkStreamPool.hpp"

#include "HttpTransportStream.hpp"
#include "opentv/core/TsInspector.hpp"

#include <QNetworkAccessManager>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <utility>

namespace
{
	constexpr std::chrono::milliseconds StatisticsInterval {500};
}

struct NetworkStreamPool::Entry
{
	QUrl url;
	// False once the stream ended or failed; a later acquire opens a new
	// connection.
	std::atomic_bool active {true};
	// Guarded by fanoutMutex, which the pool thread holds while it calls
	// subscribers, so a released subscriber is never called afterwards.
	mutable std::mutex fanoutMutex;
	std::vector<std::shared_ptr<Subscriber>> subscribers;
	// Pool thread only.
	HttpTransportStream *stream {};
	opentv::TsStreamInspector inspector;
	std::chrono::steady_clock::time_point startedAt;
	std::chrono::steady_clock::time_point lastStatistics;
};

NetworkStreamPool::Lease::Lease(
	NetworkStreamPool& pool,
	std::shared_ptr<Entry> entry,
	std::shared_ptr<Subscriber> subscriber,
	QString sourceName)
	: _pool(pool),
	  _entry(std::move(entry)),
	  _subscriber(std::move(subscriber)),
	  _sourceName(std::move(sourceName))
{
}

NetworkStreamPool::Lease::~Lease()
{
	_pool.release(_entry, _subscriber);
}

QString NetworkStreamPool::Lease::sourceName() const
{
	return _sourceName;
}

bool NetworkStreamPool::Lease::active() const
{
	return _entry->active.load();
}

bool NetworkStreamPool::Lease::shared() const
{
	const std::scoped_lock lock {_entry->fanoutMutex};
	return _entry->subscribers.size() > 1;
}

bool NetworkStreamPool::Lease::filtered() const
{
	// The receiver streams the service alone.
	return true;
}

NetworkStreamPool::NetworkStreamPool(QObject *parent)
	: QObject(parent)
{
	_thread.setObjectName(QStringLiteral("NetworkStreams"));
	_worker = new QObject;
	_worker->moveToThread(&_thread);
	connect(&_thread, &QThread::finished, _worker, &QObject::deleteLater);
	_thread.start();
	QMetaObject::invokeMethod(_worker, [this]()
		{
			_network = new QNetworkAccessManager(_worker);
		}, Qt::BlockingQueuedConnection);
}

NetworkStreamPool::~NetworkStreamPool()
{
	QMetaObject::invokeMethod(_worker, [this]()
		{
			const std::scoped_lock lock {_mutex};
			for (const auto& entry : _entries)
			{
				stopEntry(entry);
			}
			_entries.clear();
		}, Qt::BlockingQueuedConnection);
	_thread.quit();
	_thread.wait();
}

std::unique_ptr<NetworkStreamPool::Lease> NetworkStreamPool::acquire(
	const QUrl& url,
	QString sourceName,
	Subscriber subscriber)
{
	auto shared = std::make_shared<Subscriber>(std::move(subscriber));
	std::shared_ptr<Entry> entry;
	{
		const std::scoped_lock lock {_mutex};
		const auto existing = std::ranges::find_if(_entries, [&url](const auto& candidate)
			{
				return candidate->url == url && candidate->active.load();
			});
		if (existing != _entries.end())
		{
			entry = *existing;
		}
		else
		{
			entry = std::make_shared<Entry>();
			entry->url = url;
			_entries.push_back(entry);
			QMetaObject::invokeMethod(_worker, [this, entry]() { startEntry(entry); });
		}
		const std::scoped_lock fanout {entry->fanoutMutex};
		entry->subscribers.push_back(shared);
	}
	return std::unique_ptr<Lease> {new Lease(*this, std::move(entry), std::move(shared), std::move(sourceName))};
}

void NetworkStreamPool::release(
	const std::shared_ptr<Entry>& entry,
	const std::shared_ptr<Subscriber>& subscriber)
{
	const std::scoped_lock lock {_mutex};
	bool unused = false;
	{
		const std::scoped_lock fanout {entry->fanoutMutex};
		std::erase(entry->subscribers, subscriber);
		unused = entry->subscribers.empty();
	}
	if (!unused)
	{
		return;
	}
	entry->active = false;
	std::erase(_entries, entry);
	QMetaObject::invokeMethod(_worker, [this, entry]() { stopEntry(entry); });
}

void NetworkStreamPool::startEntry(const std::shared_ptr<Entry>& entry)
{
	if (!entry->active.load() || entry->stream != nullptr)
	{
		return;
	}
	const std::weak_ptr<Entry> weakEntry {entry};
	entry->startedAt = std::chrono::steady_clock::now();
	entry->lastStatistics = entry->startedAt - StatisticsInterval;
	entry->stream = new HttpTransportStream(
		*_network,
		entry->url,
		[weakEntry](std::span<const std::byte> transportStream)
		{
			const auto target = weakEntry.lock();
			if (!target)
			{
				return;
			}
			target->inspector.append(transportStream);
			const auto now = std::chrono::steady_clock::now();
			std::optional<opentv::TsInspectionResult> statistics;
			if (now - target->lastStatistics >= StatisticsInterval)
			{
				statistics = target->inspector.result();
				statistics->epgEvents = target->inspector.takeEpgEvents();
				statistics->durationSeconds = std::chrono::duration<double>(now - target->startedAt).count();
				target->lastStatistics = now;
			}
			const std::scoped_lock fanout {target->fanoutMutex};
			for (const auto& subscriber : target->subscribers)
			{
				if (subscriber->transportStream)
				{
					subscriber->transportStream(transportStream);
				}
				if (statistics.has_value() && subscriber->statistics)
				{
					subscriber->statistics(*statistics);
				}
			}
		},
		[this, weakEntry](const QString& error)
		{
			const auto target = weakEntry.lock();
			if (!target)
			{
				return;
			}
			target->active = false;
			{
				const std::scoped_lock lock {_mutex};
				std::erase(_entries, target);
			}
			const auto message = error.isEmpty()
				? tr("The stream ended")
				: tr("The stream failed: %1").arg(error);
			const std::scoped_lock fanout {target->fanoutMutex};
			for (const auto& subscriber : target->subscribers)
			{
				if (subscriber->status)
				{
					subscriber->status(message.toStdString());
				}
			}
		},
		_worker);
	entry->stream->start();
}

void NetworkStreamPool::stopEntry(const std::shared_ptr<Entry>& entry)
{
	if (entry->stream != nullptr)
	{
		entry->stream->stop();
		entry->stream->deleteLater();
		entry->stream = nullptr;
	}
}
