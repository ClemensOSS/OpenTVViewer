#pragma once

#include "RecordingWriter.hpp"
#include "ServiceStream.hpp"
#include "NetworkStreamPool.hpp"
#include "TunerPool.hpp"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QThread>

#include <atomic>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

class AppController;
class QTimer;

// Creates the writer for a recording file: Matroska for .mkv, otherwise the
// unchanged transport stream.
[[nodiscard]] std::unique_ptr<RecordingWriter> createRecordingWriter(const QString& path);

struct RecordingMetadata
{
	QString kind;
	QString channelIdentity;
	QString channelName;
	QDateTime startUtc;
	QDateTime endUtc;
};

// Writes the JSON sidecar of a recording or saved range, when enabled in the
// settings. Uses the programme guide, so it runs on the GUI thread.
void writeRecordingMetadata(
	const AppController& appController,
	const QString& path,
	const RecordingMetadata& metadata,
	quint64 bytes);

// A service received through a tuner of the pool.
struct TunerServiceSource
{
	TunerTransponder transponder;
	std::vector<TunerCandidate> candidates;
	ServiceStream::Request service;
};

// A stream channel's stream, from its receiver or playlist.
struct NetworkServiceSource
{
	QUrl url;
	// The source's name, for messages.
	QString name;
	PlaybackServiceSelection service;
};

// What a viewer uses to receive a live service; a recording acquires its own
// lease of the same service with it.
using LiveServiceSource = std::variant<TunerServiceSource, NetworkServiceSource>;

[[nodiscard]] inline const PlaybackServiceSelection& serviceOf(const LiveServiceSource& source)
{
	if (const auto *tuner = std::get_if<TunerServiceSource>(&source))
	{
		return tuner->service.service;
	}
	return std::get<NetworkServiceSource>(source).service;
}

// The process's recordings. Each recording holds its own lease of the
// service, independent of any window: a window can change channel, play a
// file or close while it records. Recordings run on the manager's thread and
// start at the service's next random-access point, so the file begins with a
// decodable picture.
class RecordingManager final : public QObject
{
	Q_OBJECT

public:
	struct Status
	{
		quint64 id {};
		// The window that started the recording, which receives its notices.
		int viewerId {};
		QString channelIdentity;
		QString channelName;
		QString path;
		qint64 elapsedMilliseconds {};
		quint64 bytes {};
	};

	RecordingManager(AppController& appController, TunerPool& tunerPool,
		NetworkStreamPool& networkStreams, QObject *parent = nullptr);
	~RecordingManager() override;

	// Thread-safe.
	[[nodiscard]] quint64 nextId();
	// Thread-safe: records the service into path.
	void start(quint64 id, int viewerId, RecordingMetadata metadata, QString path,
		LiveServiceSource source);
	void stop(quint64 id);
	// Stops every recording and returns once their files and metadata are
	// written.
	void stopAll();

	// GUI thread: the last published state.
	[[nodiscard]] std::optional<Status> recordingOf(const QString& channelIdentity) const;
	[[nodiscard]] bool active() const;

signals:
	void recordingsChanged();
	// A message for the window that started a recording.
	void notice(int viewerId, const QString& message);

private:
	struct Recording;

	// Worker thread.
	void startRecording(quint64 id, int viewerId, RecordingMetadata metadata, QString path,
		LiveServiceSource source);
	void finishRecording(quint64 id, const QString& reason);
	void checkRecordings();
	void publishStatuses();
	// GUI thread.
	void completeRecording(int viewerId, RecordingMetadata metadata, QString path,
		bool written, QString error, quint64 bytes);

	AppController& _appController;
	TunerPool& _tunerPool;
	NetworkStreamPool& _networkStreams;
	QThread _thread;
	QObject *_worker {};
	QTimer *_timer {};
	std::vector<std::unique_ptr<Recording>> _recordings;
	std::vector<Status> _statuses;
	std::atomic<quint64> _nextId {};
};
