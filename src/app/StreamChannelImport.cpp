#include "StreamChannelImport.hpp"

#include "AppController.hpp"
#include "HttpTransportStream.hpp"
#include "Logging.hpp"
#include "opentv/core/TsInspector.hpp"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace
{
	constexpr int RequestTimeoutMilliseconds = 10000;
	constexpr int PollIntervalMilliseconds = 100;
}

struct StreamChannelImport::Job
{
	StreamSource source;
	bool createBouquets {};
	// Receiver bouquets still to read: {reference, name}.
	QVector<std::pair<QString, QString>> pendingBouquets;
	// Each imported list with the indexes of its channels in entries.
	struct List
	{
		QString key;
		QString name;
		QVector<int> entries;
	};
	QVector<List> lists;
	QVector<ChannelEntry> entries;
	QHash<QString, int> entryByUrl;

	void add(const QString& key, const QString& name, const QVector<StreamListItem>& items)
	{
		List list {.key = key, .name = name, .entries = {}};
		for (const auto& item : items)
		{
			const auto url = item.url.toString(QUrl::FullyEncoded);
			auto index = entryByUrl.value(url, -1);
			if (index < 0)
			{
				index = static_cast<int>(entries.size());
				entries.push_back(streamChannelEntry(item, source));
				entryByUrl.insert(url, index);
			}
			if (!list.entries.contains(index))
			{
				list.entries.push_back(index);
			}
		}
		lists.push_back(std::move(list));
	}
};

// Opens each stream in turn on the import's thread and reads it until the
// service's PMT, and its SDT name where there is one, arrived.
class StreamChannelImport::Worker final : public QObject
{
public:
	using Progress = std::function<void(int index, ChannelEntry entry, bool success, QString message)>;
	using Finished = std::function<void(QVector<ChannelEntry> entries, bool cancelled)>;

	void scan(
		QVector<ChannelEntry> entries,
		std::shared_ptr<std::atomic_bool> cancelled,
		Progress progress,
		Finished finished)
	{
		if (_network == nullptr)
		{
			_network = new QNetworkAccessManager(this);
			_timer = new QTimer(this);
			_timer->setInterval(PollIntervalMilliseconds);
			connect(_timer, &QTimer::timeout, this, [this]() { poll(); });
		}
		_entries = std::move(entries);
		_cancelled = std::move(cancelled);
		_progress = std::move(progress);
		_finished = std::move(finished);
		_index = -1;
		next();
	}

private:
	void next()
	{
		stopStream();
		++_index;
		if (_cancelled->load() || _index >= _entries.size())
		{
			_timer->stop();
			auto finished = std::move(_finished);
			finished(std::move(_entries), _cancelled->load());
			return;
		}
		_inspector.reset();
		_pmtAt = -1;
		_streamError.clear();
		_elapsed.start();
		_stream = new HttpTransportStream(
			*_network,
			QUrl {_entries[_index].streamUrl},
			[this](std::span<const std::byte> data) { _inspector.append(data); },
			[this](const QString& error)
			{
				_streamError = error.isEmpty() ? StreamChannelImport::tr("The stream ended") : error;
			},
			this);
		_stream->start();
		_timer->start();
	}

	void poll()
	{
		if (_index < 0 || _index >= _entries.size())
		{
			return;
		}
		auto& entry = _entries[_index];
		if (_cancelled->load())
		{
			next();
			return;
		}
		const auto result = _inspector.result();
		const opentv::ProgramInformation *program = nullptr;
		if (entry.serviceId > 0)
		{
			const auto found = std::ranges::find(
				result.programs, entry.serviceId, &opentv::ProgramInformation::programNumber);
			program = found != result.programs.end() ? &*found : nullptr;
		}
		else
		{
			program = opentv::selectPlayableProgram(result);
		}
		if (program != nullptr && !program->streams.empty())
		{
			if (_pmtAt < 0)
			{
				_pmtAt = _elapsed.elapsed();
			}
			if (!program->serviceName.empty()
				|| _elapsed.elapsed() - _pmtAt >= ServiceNameWaitMilliseconds
				|| !_streamError.isEmpty())
			{
				// The list's name stays; the receiver's list is what the user
				// knows the channel by.
				applyProgramInformation(entry, *program, false);
				if (entry.provider.isEmpty())
				{
					entry.provider = QString::fromStdString(program->providerName).trimmed();
				}
				if (entry.serviceId <= 0)
				{
					entry.serviceId = program->programNumber;
				}
				_progress(_index, entry, true, {});
				next();
			}
			return;
		}
		if (!_streamError.isEmpty() || _elapsed.elapsed() >= StreamTimeoutMilliseconds)
		{
			const auto message = !_streamError.isEmpty()
				? _streamError
				: result.packetCount == 0
					? StreamChannelImport::tr("No data within %1 s").arg(StreamTimeoutMilliseconds / 1000)
					: StreamChannelImport::tr("No programme table within %1 s").arg(StreamTimeoutMilliseconds / 1000);
			_progress(_index, entry, false, message);
			next();
		}
	}

	void stopStream()
	{
		if (_stream != nullptr)
		{
			_stream->stop();
			_stream->deleteLater();
			_stream = nullptr;
		}
	}

	QNetworkAccessManager *_network {};
	QTimer *_timer {};
	HttpTransportStream *_stream {};
	opentv::TsStreamInspector _inspector;
	QElapsedTimer _elapsed;
	qint64 _pmtAt {-1};
	QString _streamError;
	int _index {-1};
	QVector<ChannelEntry> _entries;
	std::shared_ptr<std::atomic_bool> _cancelled;
	Progress _progress;
	Finished _finished;
};

StreamChannelImport::StreamChannelImport(AppController& appController, QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _network(new QNetworkAccessManager(this))
{
	_thread.setObjectName(QStringLiteral("StreamImport"));
	_worker = new Worker;
	_worker->moveToThread(&_thread);
	connect(&_thread, &QThread::finished, _worker, &QObject::deleteLater);
	_thread.start();
	connect(&_appController, &AppController::streamSourcesChanged, this, &StreamChannelImport::sourcesChanged);
}

StreamChannelImport::~StreamChannelImport()
{
	_cancelled->store(true);
	_thread.quit();
	_thread.wait();
}

bool StreamChannelImport::active() const
{
	return _active;
}

int StreamChannelImport::progress() const
{
	return _progress;
}

int StreamChannelImport::total() const
{
	return _total;
}

QString StreamChannelImport::status() const
{
	return _status;
}

QVariantList StreamChannelImport::results() const
{
	return _results;
}

QVariantList StreamChannelImport::sources() const
{
	QHash<QString, int> counts;
	for (const auto& entry : _appController.streamChannels())
	{
		if (isStreamChannel(entry))
		{
			++counts[entry.sourceId];
		}
	}
	QVariantList result;
	for (const auto& source : _appController.streamSources())
	{
		result.push_back(QVariantMap {
			{QStringLiteral("id"), source.id},
			{QStringLiteral("name"), source.name},
			{QStringLiteral("kind"), source.kind == StreamSource::Kind::Playlist
				? QStringLiteral("playlist") : QStringLiteral("enigma2")},
			{QStringLiteral("host"), source.host},
			{QStringLiteral("webPort"), source.webPort},
			{QStringLiteral("streamPort"), source.streamPort},
			{QStringLiteral("bouquets"), source.bouquets},
			{QStringLiteral("playlistPath"), source.playlistPath},
			{QStringLiteral("createsBouquets"), !source.bouquetIds.isEmpty()},
			{QStringLiteral("channelCount"), counts.value(source.id)}
		});
	}
	return result;
}

QVariantList StreamChannelImport::receiverBouquets() const
{
	return _receiverBouquets;
}

QString StreamChannelImport::receiverName() const
{
	return _receiverName;
}

bool StreamChannelImport::loadingBouquets() const
{
	return _bouquetRequests > 0;
}

QString StreamChannelImport::receiverError() const
{
	return _receiverError;
}

QNetworkReply *StreamChannelImport::get(const QUrl& url)
{
	QNetworkRequest request {url};
	request.setTransferTimeout(RequestTimeoutMilliseconds);
	request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpenTVViewer"));
	return _network->get(request);
}

void StreamChannelImport::loadReceiverBouquets(const QString& host, int webPort)
{
	const auto receiver = host.trimmed();
	_receiverBouquets.clear();
	_receiverName.clear();
	_receiverError.clear();
	if (receiver.isEmpty())
	{
		emit receiverBouquetsChanged();
		return;
	}
	qCInfo(storageLog).noquote() << "Reading the bouquets of" << receiver;
	const auto lists = {
		std::pair {enigma2TvBouquetsReference(), false},
		std::pair {enigma2RadioBouquetsReference(), true}
	};
	for (const auto& [reference, radio] : lists)
	{
		++_bouquetRequests;
		auto *reply = get(openWebifServicesUrl(receiver, webPort, reference));
		connect(reply, &QNetworkReply::finished, this, [this, reply, radio]()
			{
				reply->deleteLater();
				--_bouquetRequests;
				if (reply->error() != QNetworkReply::NoError)
				{
					_receiverError = reply->errorString();
				}
				else
				{
					for (const auto& bouquet : parseOpenWebifBouquets(reply->readAll()))
					{
						_receiverBouquets.push_back(QVariantMap {
							{QStringLiteral("reference"), bouquet.reference},
							{QStringLiteral("name"), bouquet.name},
							{QStringLiteral("radio"), radio}
						});
					}
				}
				emit receiverBouquetsChanged();
			});
	}
	++_bouquetRequests;
	QUrl about = openWebifServicesUrl(receiver, webPort);
	about.setPath(QStringLiteral("/api/about"));
	auto *reply = get(about);
	connect(reply, &QNetworkReply::finished, this, [this, reply]()
		{
			reply->deleteLater();
			--_bouquetRequests;
			const auto info = QJsonDocument::fromJson(reply->readAll()).object()
				.value(QStringLiteral("info")).toObject();
			const auto brand = info.value(QStringLiteral("brand")).toString().trimmed();
			const auto model = info.value(QStringLiteral("model")).toString().trimmed();
			_receiverName = brand.isEmpty() || model.startsWith(brand)
				? model
				: brand + QLatin1Char {' '} + model;
			emit receiverBouquetsChanged();
		});
	emit receiverBouquetsChanged();
}

bool StreamChannelImport::canStart()
{
	if (_active)
	{
		return false;
	}
	if (_appController.channelListHasPendingChanges())
	{
		setStatus(tr("Apply or discard the pending channel-list changes before importing"));
		return false;
	}
	return true;
}

QString StreamChannelImport::newSourceId(StreamSource::Kind kind) const
{
	const auto prefix = kind == StreamSource::Kind::Playlist ? QStringLiteral("p") : QStringLiteral("r");
	for (int number = 1;; ++number)
	{
		const auto id = prefix + QString::number(number);
		if (std::ranges::none_of(_appController.streamSources(),
			[&id](const StreamSource& source) { return source.id == id; }))
		{
			return id;
		}
	}
}

bool StreamChannelImport::importReceiver(
	const QString& sourceId,
	const QString& name,
	const QString& host,
	int webPort,
	int streamPort,
	const QVariantList& bouquets,
	bool createBouquets)
{
	if (!canStart())
	{
		return false;
	}
	const auto receiver = host.trimmed();
	if (receiver.isEmpty() || bouquets.isEmpty())
	{
		setStatus(tr("Enter the receiver's address and choose at least one bouquet"));
		return false;
	}
	auto job = std::make_shared<Job>();
	StreamSource source;
	for (const auto& candidate : _appController.streamSources())
	{
		if (candidate.id == sourceId)
		{
			source = candidate;
		}
	}
	source.id = source.id.isEmpty() ? newSourceId(StreamSource::Kind::Enigma2) : source.id;
	source.kind = StreamSource::Kind::Enigma2;
	source.name = !name.trimmed().isEmpty() ? name.trimmed()
		: !_receiverName.isEmpty() ? _receiverName
		: receiver;
	source.host = receiver;
	source.webPort = webPort;
	source.streamPort = streamPort;
	source.bouquets.clear();
	source.playlistPath.clear();
	for (const auto& value : bouquets)
	{
		const auto bouquet = value.toMap();
		const auto reference = bouquet.value(QStringLiteral("reference")).toString();
		source.bouquets.push_back(reference);
		job->pendingBouquets.push_back({reference, bouquet.value(QStringLiteral("name")).toString()});
	}
	job->source = std::move(source);
	job->createBouquets = createBouquets;
	begin(job, tr("Reading the bouquets of %1…").arg(job->source.name));
	fetchNextBouquet(job);
	return true;
}

bool StreamChannelImport::importPlaylist(
	const QString& sourceId,
	const QString& name,
	const QString& file,
	bool createBouquet)
{
	if (!canStart())
	{
		return false;
	}
	const auto path = file.startsWith(QStringLiteral("file:")) ? QUrl {file}.toLocalFile() : file;
	QFile playlist {path};
	if (!playlist.open(QIODevice::ReadOnly))
	{
		setStatus(tr("Unable to read %1: %2").arg(path, playlist.errorString()));
		return false;
	}
	const auto items = parseM3uPlaylist(playlist.readAll());
	if (items.isEmpty())
	{
		setStatus(tr("%1 contains no streams").arg(QFileInfo {path}.fileName()));
		return false;
	}
	auto job = std::make_shared<Job>();
	StreamSource source;
	for (const auto& candidate : _appController.streamSources())
	{
		if (candidate.id == sourceId)
		{
			source = candidate;
		}
	}
	source.id = source.id.isEmpty() ? newSourceId(StreamSource::Kind::Playlist) : source.id;
	source.kind = StreamSource::Kind::Playlist;
	source.name = name.trimmed().isEmpty() ? QFileInfo {path}.completeBaseName() : name.trimmed();
	source.playlistPath = QFileInfo {path}.absoluteFilePath();
	source.host.clear();
	source.bouquets.clear();
	job->source = std::move(source);
	job->createBouquets = createBouquet;
	job->add(playlistImportKey(), job->source.name, items);
	begin(job, tr("Scanning the streams of %1…").arg(job->source.name));
	startScan(job);
	return true;
}

bool StreamChannelImport::updateSource(const QString& sourceId)
{
	for (const auto& source : _appController.streamSources())
	{
		if (source.id != sourceId)
		{
			continue;
		}
		if (source.kind == StreamSource::Kind::Playlist)
		{
			return importPlaylist(source.id, source.name, source.playlistPath,
				!source.bouquetIds.isEmpty());
		}
		QVariantList bouquets;
		for (const auto& reference : source.bouquets)
		{
			// The bouquet's name from an earlier import, or its file name.
			QString name;
			const auto id = source.bouquetIds.value(reference);
			for (const auto& bouquet : _appController.bouquetEditor()->bouquets())
			{
				if (!id.isEmpty() && bouquet.toMap().value(QStringLiteral("id")).toString() == id)
				{
					name = bouquet.toMap().value(QStringLiteral("name")).toString();
				}
			}
			if (name.isEmpty())
			{
				name = reference.section(QLatin1Char {'"'}, 1, 1);
			}
			bouquets.push_back(QVariantMap {
				{QStringLiteral("reference"), reference},
				{QStringLiteral("name"), name}
			});
		}
		return importReceiver(source.id, source.name, source.host, source.webPort, source.streamPort,
			bouquets, !source.bouquetIds.isEmpty());
	}
	return false;
}

bool StreamChannelImport::removeSource(const QString& sourceId)
{
	if (_active)
	{
		return false;
	}
	const auto error = _appController.removeStreamSource(sourceId);
	if (!error.isEmpty())
	{
		setStatus(error);
		return false;
	}
	setStatus(tr("Source removed with its channels"));
	return true;
}

void StreamChannelImport::cancel()
{
	if (!_active)
	{
		return;
	}
	_cancelled->store(true);
	setStatus(tr("Stopping the import…"));
	if (_job && !_job->pendingBouquets.isEmpty())
	{
		// Still reading bouquets: nothing runs on the worker yet.
		_job->pendingBouquets.clear();
	}
}

void StreamChannelImport::begin(std::shared_ptr<Job> job, const QString& message)
{
	_job = std::move(job);
	_cancelled->store(false);
	_results.clear();
	_progress = 0;
	_total = 0;
	emit resultsChanged();
	emit progressChanged();
	setActive(true);
	setStatus(message);
}

void StreamChannelImport::fetchNextBouquet(std::shared_ptr<Job> job)
{
	if (job != _job)
	{
		return;
	}
	if (_cancelled->load())
	{
		finish(job, {}, true);
		return;
	}
	if (job->pendingBouquets.isEmpty())
	{
		if (job->entries.isEmpty())
		{
			fail(tr("The chosen bouquets contain no channels"));
			return;
		}
		startScan(job);
		return;
	}
	const auto [reference, name] = job->pendingBouquets.takeFirst();
	auto *reply = get(openWebifServicesUrl(job->source.host, job->source.webPort, reference));
	connect(reply, &QNetworkReply::finished, this, [this, reply, job, reference, name]()
		{
			reply->deleteLater();
			if (job != _job)
			{
				return;
			}
			if (reply->error() != QNetworkReply::NoError)
			{
				fail(tr("Unable to read the bouquet %1: %2").arg(name, reply->errorString()));
				return;
			}
			job->add(reference, name,
				parseOpenWebifServices(reply->readAll(), job->source.host, job->source.streamPort));
			fetchNextBouquet(job);
		});
}

void StreamChannelImport::startScan(std::shared_ptr<Job> job)
{
	_total = static_cast<int>(job->entries.size());
	_progress = 0;
	emit progressChanged();
	setStatus(tr("Scanning %1 streams of %2…").arg(_total).arg(job->source.name));
	qCInfo(storageLog).noquote() << "Scanning" << _total << "streams of" << job->source.name;
	QMetaObject::invokeMethod(_worker,
		[this, job, worker = _worker, entries = job->entries, cancelled = _cancelled]() mutable
		{
			worker->scan(
				std::move(entries),
				cancelled,
				[this](int index, ChannelEntry entry, bool success, QString message)
				{
					QMetaObject::invokeMethod(this,
						[this, index, entry = std::move(entry), success, message = std::move(message)]() mutable
						{
							scanned(index, std::move(entry), success, std::move(message));
						});
				},
				[this, job](QVector<ChannelEntry> entries, bool cancelled)
				{
					QMetaObject::invokeMethod(this,
						[this, job, entries = std::move(entries), cancelled]() mutable
						{
							finish(job, std::move(entries), cancelled);
						});
				});
		});
}

void StreamChannelImport::scanned(int index, ChannelEntry entry, bool success, QString message)
{
	auto audio = 0;
	for (const auto& stream : entry.streams)
	{
		audio += stream.kind == QStringLiteral("audio") ? 1 : 0;
	}
	if (!success)
	{
		qCInfo(storageLog).noquote() << "Unable to scan" << entry.name << ":" << message;
	}
	_results.push_back(QVariantMap {
		{QStringLiteral("index"), index},
		{QStringLiteral("name"), entry.name},
		{QStringLiteral("type"), entry.type},
		{QStringLiteral("scanned"), success},
		{QStringLiteral("video"), entry.videoPid >= 0},
		{QStringLiteral("audio"), audio},
		{QStringLiteral("message"), message}
	});
	_progress = index + 1;
	emit resultsChanged();
	emit progressChanged();
}

void StreamChannelImport::finish(std::shared_ptr<Job> job, QVector<ChannelEntry> entries, bool cancelled)
{
	if (job != _job)
	{
		return;
	}
	_job.reset();
	setActive(false);
	if (cancelled)
	{
		setStatus(tr("Import stopped; the channel list was not changed"));
		return;
	}
	QVector<StreamImportList> lists;
	for (const auto& list : job->lists)
	{
		StreamImportList imported {.key = list.key, .name = list.name, .identities = {}};
		for (const auto index : list.entries)
		{
			const auto identity = channelIdentity(entries[index]);
			if (!imported.identities.contains(identity))
			{
				imported.identities.push_back(identity);
			}
		}
		lists.push_back(std::move(imported));
	}
	// The same service in two lists of the receiver is one channel.
	QSet<QString> identities;
	entries.removeIf([&identities](const ChannelEntry& entry)
		{
			const auto identity = channelIdentity(entry);
			const auto duplicate = identities.contains(identity);
			identities.insert(identity);
			return duplicate;
		});
	const auto failed = std::ranges::count_if(_results, [](const QVariant& result)
		{
			return !result.toMap().value(QStringLiteral("scanned")).toBool();
		});
	const auto name = job->source.name;
	const auto error = _appController.applyStreamImport(
		std::move(job->source), entries, lists, job->createBouquets);
	if (!error.isEmpty())
	{
		setStatus(error);
		return;
	}
	qCInfo(storageLog).noquote() << "Imported" << entries.size() << "stream channels from" << name
		<< "," << failed << "not scanned";
	setStatus(failed == 0
		? tr("Imported %1 channel(s) from %2").arg(entries.size()).arg(name)
		: tr("Imported %1 channel(s) from %2; %3 could not be scanned and are scanned when played")
			.arg(entries.size()).arg(name).arg(failed));
}

void StreamChannelImport::fail(const QString& message)
{
	_job.reset();
	setActive(false);
	setStatus(message);
}

void StreamChannelImport::setStatus(QString status)
{
	if (_status == status)
	{
		return;
	}
	_status = std::move(status);
	emit statusChanged();
}

void StreamChannelImport::setActive(bool active)
{
	if (_active == active)
	{
		return;
	}
	_active = active;
	emit activeChanged();
}
