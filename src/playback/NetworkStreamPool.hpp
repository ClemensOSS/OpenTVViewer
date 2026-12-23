#pragma once

#include "LiveLease.hpp"
#include "TunerPool.hpp"

#include <QObject>
#include <QString>
#include <QThread>
#include <QUrl>

#include <memory>
#include <mutex>
#include <vector>

class QNetworkAccessManager;

// Network streams of stream channels, such as an Enigma2 receiver's stream
// of a service. Windows and recordings of the same stream share one
// connection, which closes when the last lease goes. Streams are read on the
// pool's own thread and delivered to subscribers there, with statistics of
// the stream's tables twice a second, like a tuner's.
// Thread-safe.
class NetworkStreamPool final : public QObject
{
	Q_OBJECT
	struct Entry;

public:
	using Subscriber = LiveSubscriber;

	class Lease final : public LiveLease
	{
	public:
		~Lease() override;
		Lease(const Lease&) = delete;
		Lease& operator=(const Lease&) = delete;

		[[nodiscard]] QString sourceName() const override;
		[[nodiscard]] bool active() const override;
		[[nodiscard]] bool shared() const override;
		[[nodiscard]] bool filtered() const override;

	private:
		friend class NetworkStreamPool;
		Lease(NetworkStreamPool& pool, std::shared_ptr<Entry> entry,
			std::shared_ptr<Subscriber> subscriber, QString sourceName);

		NetworkStreamPool& _pool;
		std::shared_ptr<Entry> _entry;
		std::shared_ptr<Subscriber> _subscriber;
		QString _sourceName;
	};

	explicit NetworkStreamPool(QObject *parent = nullptr);
	~NetworkStreamPool() override;

	// Connects, or joins the connection already open for url; returns at
	// once. The subscriber's status reports when the stream ends or fails;
	// the lease is no longer active then.
	[[nodiscard]] std::unique_ptr<Lease> acquire(const QUrl& url, QString sourceName, Subscriber subscriber);

private:
	void release(const std::shared_ptr<Entry>& entry, const std::shared_ptr<Subscriber>& subscriber);
	// Pool thread.
	void startEntry(const std::shared_ptr<Entry>& entry);
	void stopEntry(const std::shared_ptr<Entry>& entry);

	QThread _thread;
	QObject *_worker {};
	QNetworkAccessManager *_network {};
	std::mutex _mutex;
	std::vector<std::shared_ptr<Entry>> _entries;
};
