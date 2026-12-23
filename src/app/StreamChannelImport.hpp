#pragma once

#include "StreamChannels.hpp"

#include <QObject>
#include <QString>
#include <QThread>
#include <QVariantList>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>

class AppController;
class QNetworkAccessManager;
class QNetworkReply;

// Imports stream channels from an Enigma2 receiver or a playlist file and
// scans each stream once, so playback can start with the stored PIDs. The
// AppController exposes it to QML as streamImport.
//
// An import reads the receiver's chosen bouquets through OpenWebif (or the
// playlist), then opens each stream in turn on a worker thread until its PMT
// (and SDT, where the stream has one) arrived. Streams that cannot be read
// are imported without PIDs; playback scans them when they are played. The
// channel list changes only when the import completes.
class StreamChannelImport final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool active READ active NOTIFY activeChanged)
	Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
	Q_PROPERTY(int total READ total NOTIFY progressChanged)
	Q_PROPERTY(QString status READ status NOTIFY statusChanged)
	// {name, type, scanned, video, audio, message} for each imported stream.
	Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
	// {id, name, kind ("enigma2" or "playlist"), host, webPort, streamPort,
	// bouquets, playlistPath, channelCount} for each source.
	Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
	// The receiver's bouquets after loadReceiverBouquets: {reference, name,
	// radio}.
	Q_PROPERTY(QVariantList receiverBouquets READ receiverBouquets NOTIFY receiverBouquetsChanged)
	// The receiver's model, when OpenWebif reports it.
	Q_PROPERTY(QString receiverName READ receiverName NOTIFY receiverBouquetsChanged)
	Q_PROPERTY(bool loadingBouquets READ loadingBouquets NOTIFY receiverBouquetsChanged)
	Q_PROPERTY(QString receiverError READ receiverError NOTIFY receiverBouquetsChanged)

public:
	// How long a stream may take to deliver its PMT.
	static constexpr int StreamTimeoutMilliseconds = 10000;
	// How long to wait for the SDT's name after the PMT.
	static constexpr int ServiceNameWaitMilliseconds = 700;

	explicit StreamChannelImport(AppController& appController, QObject *parent = nullptr);
	~StreamChannelImport() override;

	[[nodiscard]] bool active() const;
	[[nodiscard]] int progress() const;
	[[nodiscard]] int total() const;
	[[nodiscard]] QString status() const;
	[[nodiscard]] QVariantList results() const;
	[[nodiscard]] QVariantList sources() const;
	[[nodiscard]] QVariantList receiverBouquets() const;
	[[nodiscard]] QString receiverName() const;
	[[nodiscard]] bool loadingBouquets() const;
	[[nodiscard]] QString receiverError() const;

	// Reads the receiver's TV and radio bouquets.
	Q_INVOKABLE void loadReceiverBouquets(const QString& host, int webPort);
	// Imports the chosen bouquets ({reference, name}) of a receiver, as a new
	// source when sourceId is empty, or again for an existing one.
	Q_INVOKABLE bool importReceiver(
		const QString& sourceId,
		const QString& name,
		const QString& host,
		int webPort,
		int streamPort,
		const QVariantList& bouquets,
		bool createBouquets);
	// file is a path or a file: URL.
	Q_INVOKABLE bool importPlaylist(
		const QString& sourceId,
		const QString& name,
		const QString& file,
		bool createBouquet);
	// Imports a source again with its stored settings.
	Q_INVOKABLE bool updateSource(const QString& sourceId);
	Q_INVOKABLE bool removeSource(const QString& sourceId);
	Q_INVOKABLE void cancel();

signals:
	void activeChanged();
	void progressChanged();
	void statusChanged();
	void resultsChanged();
	void sourcesChanged();
	void receiverBouquetsChanged();

private:
	class Worker;
	struct Job;

	[[nodiscard]] bool canStart();
	[[nodiscard]] QString newSourceId(StreamSource::Kind kind) const;
	void begin(std::shared_ptr<Job> job, const QString& message);
	void fetchNextBouquet(std::shared_ptr<Job> job);
	void startScan(std::shared_ptr<Job> job);
	void scanned(int index, ChannelEntry entry, bool success, QString message);
	void finish(std::shared_ptr<Job> job, QVector<ChannelEntry> entries, bool cancelled);
	void fail(const QString& message);
	void setStatus(QString status);
	void setActive(bool active);
	[[nodiscard]] QNetworkReply *get(const QUrl& url);

	AppController& _appController;
	QNetworkAccessManager *_network {};
	QThread _thread;
	Worker *_worker {};
	std::shared_ptr<std::atomic_bool> _cancelled {std::make_shared<std::atomic_bool>(false)};
	std::shared_ptr<Job> _job;
	bool _active {};
	int _progress {};
	int _total {};
	QString _status;
	QVariantList _results;
	QVariantList _receiverBouquets;
	QString _receiverName;
	QString _receiverError;
	int _bouquetRequests {};
};
