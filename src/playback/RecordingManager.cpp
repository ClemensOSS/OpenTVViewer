#include "RecordingManager.hpp"

#include "MatroskaRecordingWriter.hpp"
#include "TransportStreamFileWriter.hpp"
#include "TransportStreamPidFilter.hpp"
#include "../app/AppController.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QTimer>

#include <algorithm>
#include <mutex>
#include <utility>

// Recording messages share the playback controller's category.
Q_LOGGING_CATEGORY(recordingManagerLog, "opentv.playback.controller", QtWarningMsg)

std::unique_ptr<RecordingWriter> createRecordingWriter(const QString& path)
{
	if (path.endsWith(QStringLiteral(".mkv"), Qt::CaseInsensitive))
	{
		return std::make_unique<MatroskaRecordingWriter>(QFileInfo {path}.completeBaseName());
	}
	return std::make_unique<TransportStreamFileWriter>();
}

void writeRecordingMetadata(
	const AppController& appController,
	const QString& path,
	const RecordingMetadata& metadata,
	quint64 bytes)
{
	if (!appController.recordingWriteMetadata())
	{
		return;
	}
	QJsonArray programmes;
	for (const auto& entry : appController.programmesBetween(
		metadata.channelIdentity, metadata.startUtc, metadata.endUtc))
	{
		const auto programme = entry.toMap();
		programmes.push_back(QJsonObject {
			{QStringLiteral("title"), programme.value(QStringLiteral("title")).toString()},
			{QStringLiteral("subtitle"), programme.value(QStringLiteral("subtitle")).toString()},
			{QStringLiteral("description"), programme.value(QStringLiteral("description")).toString()},
			{QStringLiteral("start"), programme.value(QStringLiteral("startTime"))
				.toDateTime().toUTC().toString(Qt::ISODate)},
			{QStringLiteral("end"), programme.value(QStringLiteral("endTime"))
				.toDateTime().toUTC().toString(Qt::ISODate)}
		});
	}
	const QJsonObject document {
		{QStringLiteral("format"), QStringLiteral("OpenTVViewer recording")},
		{QStringLiteral("version"), 1},
		{QStringLiteral("kind"), metadata.kind},
		{QStringLiteral("file"), QFileInfo {path}.fileName()},
		{QStringLiteral("sizeBytes"), static_cast<qint64>(bytes)},
		{QStringLiteral("channel"), QJsonObject {
			{QStringLiteral("name"), metadata.channelName},
			{QStringLiteral("identity"), metadata.channelIdentity}
		}},
		{QStringLiteral("start"), metadata.startUtc.toString(Qt::ISODate)},
		{QStringLiteral("end"), metadata.endUtc.toString(Qt::ISODate)},
		{QStringLiteral("durationSeconds"), metadata.startUtc.secsTo(metadata.endUtc)},
		{QStringLiteral("programmes"), programmes}
	};
	const auto metadataPath = QFileInfo {path}.path() + QLatin1Char {'/'}
		+ QFileInfo {path}.completeBaseName() + QStringLiteral(".json");
	QSaveFile file {metadataPath};
	if (!file.open(QIODevice::WriteOnly)
		|| file.write(QJsonDocument {document}.toJson()) < 0
		|| !file.commit())
	{
		qCWarning(recordingManagerLog).noquote()
			<< "Unable to write recording metadata" << metadataPath << file.errorString();
	}
}

namespace
{
	// Receives the service's stream on its thread. Until the first
	// random-access point, a filter holds the stream back and then starts it
	// with the programme tables, so the file begins with a decodable picture.
	struct RecordingSink
	{
		std::unique_ptr<RecordingWriter> writer;
		TransportStreamPidFilter startFilter;
		bool started {};

		void deliver(std::span<const std::byte> data)
		{
			if (started)
			{
				writer->write(data);
				return;
			}
			auto aligned = startFilter.filter(data);
			if (!startFilter.waitingForVideoStart())
			{
				// From here on the shared stream is written unchanged, so PIDs
				// the live PMT adds later are recorded too.
				started = true;
				auto pending = startFilter.takePendingBytes();
				aligned.insert(aligned.end(), pending.begin(), pending.end());
			}
			if (!aligned.empty())
			{
				writer->write(std::move(aligned));
			}
		}
	};
}

struct RecordingManager::Recording
{
	quint64 id {};
	int viewerId {};
	RecordingMetadata metadata;
	std::shared_ptr<RecordingSink> sink;
	std::unique_ptr<LiveLease> lease;
	// Received as a network stream rather than through a tuner.
	bool stream {};
	QElapsedTimer elapsed;
};

RecordingManager::RecordingManager(AppController& appController, TunerPool& tunerPool,
	NetworkStreamPool& networkStreams, QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _tunerPool(tunerPool),
	  _networkStreams(networkStreams)
{
	_thread.setObjectName(QStringLiteral("Recordings"));
	_worker = new QObject;
	_worker->moveToThread(&_thread);
	connect(&_thread, &QThread::finished, _worker, &QObject::deleteLater);
	_thread.start();
	QMetaObject::invokeMethod(_worker, [this]()
		{
			_timer = new QTimer(_worker);
			_timer->setInterval(500);
			connect(_timer, &QTimer::timeout, _worker, [this]() { checkRecordings(); });
			_timer->start();
		}, Qt::BlockingQueuedConnection);
}

RecordingManager::~RecordingManager()
{
	stopAll();
	_thread.quit();
	_thread.wait();
}

quint64 RecordingManager::nextId()
{
	return ++_nextId;
}

void RecordingManager::start(quint64 id, int viewerId, RecordingMetadata metadata, QString path,
	LiveServiceSource source)
{
	QMetaObject::invokeMethod(_worker,
		[this, id, viewerId, metadata = std::move(metadata), path = std::move(path),
		 source = std::move(source)]() mutable
		{
			startRecording(id, viewerId, std::move(metadata), std::move(path), std::move(source));
		}, Qt::QueuedConnection);
}

void RecordingManager::stop(quint64 id)
{
	QMetaObject::invokeMethod(_worker, [this, id]() { finishRecording(id, {}); },
		Qt::QueuedConnection);
}

void RecordingManager::stopAll()
{
	if (!_thread.isRunning())
	{
		return;
	}
	QMetaObject::invokeMethod(_worker, [this]()
		{
			while (!_recordings.empty())
			{
				finishRecording(_recordings.front()->id, {});
			}
		}, Qt::BlockingQueuedConnection);
	// Write the metadata of the recordings just finished, and publish that
	// nothing records any more, so a closing window does not ask again.
	QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
}

std::optional<RecordingManager::Status> RecordingManager::recordingOf(
	const QString& channelIdentity) const
{
	const auto status = std::ranges::find(_statuses, channelIdentity, &Status::channelIdentity);
	return status != _statuses.end() ? std::optional {*status} : std::nullopt;
}

bool RecordingManager::active() const
{
	return !_statuses.empty();
}

void RecordingManager::startRecording(quint64 id, int viewerId, RecordingMetadata metadata,
	QString path, LiveServiceSource source)
{
	const auto fail = [&](const QString& error)
	{
		QMetaObject::invokeMethod(this, [this, viewerId, error]()
			{
				emit notice(viewerId, tr("Recording failed: %1").arg(error));
			}, Qt::QueuedConnection);
	};
	if (std::ranges::any_of(_recordings, [&metadata](const auto& recording)
		{
			return recording->metadata.channelIdentity == metadata.channelIdentity;
		}))
	{
		return;
	}
	auto sink = std::make_shared<RecordingSink>();
	sink->writer = createRecordingWriter(path);
	if (!sink->writer->open(path))
	{
		fail(sink->writer->error());
		return;
	}
	const auto service = serviceOf(source);
	sink->startFilter.reset(service, service.expectsVideo
		? TransportStreamStartMode::VideoRandomAccess
		: TransportStreamStartMode::Immediate);
	// The recording owns its lease, under an owner id no window uses.
	LiveSubscriber subscriber {
		.owner = -static_cast<int>(id),
		.statistics = {},
		.status = {},
		.transportStream = [sink](std::span<const std::byte> data) { sink->deliver(data); }
	};
	std::unique_ptr<LiveLease> lease;
	const auto stream = std::holds_alternative<NetworkServiceSource>(source);
	if (const auto *network = std::get_if<NetworkServiceSource>(&source))
	{
		// A stream channel: its own or a shared connection to the stream.
		lease = _networkStreams.acquire(network->url, network->name, std::move(subscriber));
	}
	else
	{
		auto& tuner = std::get<TunerServiceSource>(source);
		auto acquired = _tunerPool.acquire(tuner.transponder, tuner.candidates,
			std::move(tuner.service), std::move(subscriber));
		if (!acquired.lease)
		{
			sink->writer->discard();
			fail(acquired.noFreeTuner ? tr("No tuner is free") : acquired.error);
			return;
		}
		lease = std::move(acquired.lease);
	}
	qCInfo(recordingManagerLog).noquote()
		<< "Recording" << metadata.channelIdentity << "to" << path
		<< (lease->filtered() ? "" : "(whole transponder)");
	if (!lease->filtered())
	{
		// Without the service's stream list the filter is off, and the file
		// grows at the full transponder rate.
		QMetaObject::invokeMethod(this, [this, viewerId]()
			{
				emit notice(viewerId, tr(
					"The channel's streams are unknown, so the recording contains the whole transponder"));
			}, Qt::QueuedConnection);
	}
	metadata.startUtc = QDateTime::currentDateTimeUtc();
	auto recording = std::make_unique<Recording>();
	recording->id = id;
	recording->viewerId = viewerId;
	recording->metadata = std::move(metadata);
	recording->sink = std::move(sink);
	recording->lease = std::move(lease);
	recording->stream = stream;
	recording->elapsed.start();
	_recordings.push_back(std::move(recording));
	publishStatuses();
}

void RecordingManager::finishRecording(quint64 id, const QString& reason)
{
	const auto found = std::ranges::find(_recordings, id, [](const auto& recording)
		{
			return recording->id;
		});
	if (found == _recordings.end())
	{
		return;
	}
	auto recording = std::move(*found);
	_recordings.erase(found);
	// No delivery reaches the writer after the lease is gone.
	recording->lease.reset();
	auto& writer = *recording->sink->writer;
	const auto written = writer.finish();
	const auto error = written ? reason : writer.error();
	recording->metadata.endUtc = QDateTime::currentDateTimeUtc();
	qCInfo(recordingManagerLog).noquote()
		<< "Recording finished:" << writer.path() << writer.writtenBytes() << "bytes" << error;
	QMetaObject::invokeMethod(this,
		[this, viewerId = recording->viewerId, metadata = recording->metadata,
		 path = writer.path(), written, error, bytes = writer.writtenBytes()]()
		{
			completeRecording(viewerId, metadata, path, written, error, bytes);
		}, Qt::QueuedConnection);
	publishStatuses();
}

void RecordingManager::checkRecordings()
{
	std::vector<std::pair<quint64, QString>> failed;
	for (const auto& recording : _recordings)
	{
		if (recording->sink->writer->failed())
		{
			failed.emplace_back(recording->id, recording->sink->writer->error());
		}
		else if (!recording->lease->active())
		{
			failed.emplace_back(recording->id, recording->stream
				? tr("Recording stopped because the stream ended")
				: tr("Recording stopped because the tuner stopped"));
		}
	}
	for (const auto& [id, reason] : failed)
	{
		finishRecording(id, reason);
	}
	publishStatuses();
}

void RecordingManager::publishStatuses()
{
	std::vector<Status> statuses;
	statuses.reserve(_recordings.size());
	for (const auto& recording : _recordings)
	{
		statuses.push_back(Status {
			.id = recording->id,
			.viewerId = recording->viewerId,
			.channelIdentity = recording->metadata.channelIdentity,
			.channelName = recording->metadata.channelName,
			.path = recording->sink->writer->path(),
			.elapsedMilliseconds = recording->elapsed.elapsed() / 1000 * 1000,
			.bytes = recording->sink->writer->writtenBytes()
		});
	}
	QMetaObject::invokeMethod(this, [this, statuses = std::move(statuses)]() mutable
		{
			if (statuses.size() == _statuses.size()
				&& std::ranges::equal(statuses, _statuses, [](const Status& left, const Status& right)
					{
						return left.id == right.id && left.elapsedMilliseconds == right.elapsedMilliseconds
							&& left.bytes == right.bytes;
					}))
			{
				return;
			}
			_statuses = std::move(statuses);
			emit recordingsChanged();
		}, Qt::QueuedConnection);
}

void RecordingManager::completeRecording(int viewerId, RecordingMetadata metadata, QString path,
	bool written, QString error, quint64 bytes)
{
	const auto fileName = QFileInfo {path}.fileName();
	if (!written)
	{
		emit notice(viewerId, tr("Recording failed: %1").arg(error));
		return;
	}
	writeRecordingMetadata(_appController, path, metadata, bytes);
	emit notice(viewerId, error.isEmpty()
		? tr("Recording saved: %1").arg(fileName)
		: tr("%1. Saved: %2").arg(error, fileName));
}
