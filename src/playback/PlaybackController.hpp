#pragma once

#include "HardwareDecoderDevice.hpp"
#include "RecordingManager.hpp"
#include "LatestTaskDispatcher.hpp"
#include "SubtitleTrackSelection.hpp"

#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <atomic>
#include <optional>
#include <vector>

class AppController;
class NetworkStreamPool;
class TunerPool;
class ViewerSession;
class PlaybackVideoOutput;
class VideotextImageProvider;
class QThread;

namespace opentv
{
	struct EpgEventInformation;
	struct ProgramInformation;
}

class PlaybackController final : public QObject
{
	Q_OBJECT
	Q_PROPERTY(int viewerId READ viewerId CONSTANT)
	Q_PROPERTY(QString status READ status NOTIFY statusChanged)
	Q_PROPERTY(bool active READ active NOTIFY activeChanged)
	Q_PROPERTY(bool videoReady READ videoReady NOTIFY videoReadyChanged)
	Q_PROPERTY(qreal videoAspectRatio READ videoAspectRatio NOTIFY videoAspectRatioChanged)
	Q_PROPERTY(int volume READ volume NOTIFY volumeChanged)
	Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY audioTracksChanged)
	Q_PROPERTY(int selectedAudioPid READ selectedAudioPid NOTIFY audioSelectionChanged)
	Q_PROPERTY(bool automaticAudioSelection READ automaticAudioSelection NOTIFY audioSelectionChanged)
	Q_PROPERTY(QString automaticAudioLabel READ automaticAudioLabel NOTIFY audioSelectionChanged)
	Q_PROPERTY(QString currentAudioLabel READ currentAudioLabel NOTIFY audioSelectionChanged)
	Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY subtitleTracksChanged)
	Q_PROPERTY(int selectedSubtitleTrack READ selectedSubtitleTrack NOTIFY subtitleSelectionChanged)
	Q_PROPERTY(bool automaticSubtitleSelection READ automaticSubtitleSelection NOTIFY subtitleSelectionChanged)
	Q_PROPERTY(bool videotextAvailable READ videotextAvailable NOTIFY videotextChanged)
	Q_PROPERTY(int videotextPage READ videotextPage NOTIFY videotextChanged)
	Q_PROPERTY(bool videotextPageReady READ videotextPageReady NOTIFY videotextChanged)
	Q_PROPERTY(QVariantList videotextLinks READ videotextLinks NOTIFY videotextChanged)
	Q_PROPERTY(int videotextImageRevision READ videotextImageRevision NOTIFY videotextChanged)
	Q_PROPERTY(QVariantMap playbackDiagnostics READ playbackDiagnostics NOTIFY playbackDiagnosticsChanged)
	Q_PROPERTY(bool timeshiftAvailable READ timeshiftAvailable NOTIFY timeshiftChanged)
	Q_PROPERTY(qint64 timeshiftEarliestMilliseconds READ timeshiftEarliestMilliseconds NOTIFY timeshiftChanged)
	Q_PROPERTY(qint64 timeshiftLiveMilliseconds READ timeshiftLiveMilliseconds NOTIFY timeshiftChanged)
	Q_PROPERTY(qint64 timeshiftPositionMilliseconds READ timeshiftPositionMilliseconds NOTIFY timeshiftChanged)
	Q_PROPERTY(bool timeshiftAtLiveEdge READ timeshiftAtLiveEdge NOTIFY timeshiftChanged)
	Q_PROPERTY(bool timeshiftPaused READ timeshiftPaused NOTIFY timeshiftChanged)
	Q_PROPERTY(qulonglong timeshiftRetainedBytes READ timeshiftRetainedBytes NOTIFY timeshiftChanged)
	Q_PROPERTY(bool mediaFileMode READ mediaFileMode NOTIFY mediaChanged)
	Q_PROPERTY(QString mediaTitle READ mediaTitle NOTIFY mediaChanged)
	Q_PROPERTY(QString mediaPath READ mediaPath NOTIFY mediaChanged)
	// What is known about the playing file, from a recording's metadata
	// file where there is one: title, programmeTitle, subtitle,
	// description, channelName, channelIdentity, recordedAt and fileName.
	Q_PROPERTY(QVariantMap mediaInfo READ mediaInfo NOTIFY mediaChanged)
	Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
	Q_PROPERTY(qint64 recordingElapsedMilliseconds READ recordingElapsedMilliseconds NOTIFY recordingChanged)
	Q_PROPERTY(qulonglong recordingBytes READ recordingBytes NOTIFY recordingChanged)
	Q_PROPERTY(QString recordingPath READ recordingPath NOTIFY recordingChanged)
	// Any recording of the process, also of other channels.
	Q_PROPERTY(bool recordingsActive READ recordingsActive NOTIFY recordingChanged)
	Q_PROPERTY(bool timeshiftSaveActive READ timeshiftSaveActive NOTIFY timeshiftSaveChanged)
	Q_PROPERTY(double timeshiftSaveProgress READ timeshiftSaveProgress NOTIFY timeshiftSaveChanged)

public:
	// Plays the channel selected in session; the session's viewer id
	// identifies this viewer's tuner use in the shared pool.
	explicit PlaybackController(
		AppController& appController,
		ViewerSession& session,
		TunerPool& tunerPool,
		NetworkStreamPool& networkStreams,
		RecordingManager& recordingManager,
		QObject *parent = nullptr);
	~PlaybackController() override;

	[[nodiscard]] static QString initializeMultimedia();
	[[nodiscard]] int viewerId() const;
	[[nodiscard]] QString status() const;
	[[nodiscard]] bool active() const;
	[[nodiscard]] bool videoReady() const;
	[[nodiscard]] qreal videoAspectRatio() const;
	[[nodiscard]] int volume() const;
	[[nodiscard]] QVariantList audioTracks() const;
	[[nodiscard]] int selectedAudioPid() const;
	[[nodiscard]] bool automaticAudioSelection() const;
	[[nodiscard]] QString automaticAudioLabel() const;
	[[nodiscard]] QString currentAudioLabel() const;
	[[nodiscard]] QVariantList subtitleTracks() const;
	[[nodiscard]] int selectedSubtitleTrack() const;
	[[nodiscard]] bool automaticSubtitleSelection() const;
	[[nodiscard]] bool videotextAvailable() const;
	[[nodiscard]] int videotextPage() const;
	[[nodiscard]] bool videotextPageReady() const;
	[[nodiscard]] QVariantList videotextLinks() const;
	[[nodiscard]] int videotextImageRevision() const;
	[[nodiscard]] QVariantMap playbackDiagnostics() const;
	[[nodiscard]] bool timeshiftAvailable() const;
	[[nodiscard]] qint64 timeshiftEarliestMilliseconds() const;
	[[nodiscard]] qint64 timeshiftLiveMilliseconds() const;
	[[nodiscard]] qint64 timeshiftPositionMilliseconds() const;
	[[nodiscard]] bool timeshiftAtLiveEdge() const;
	[[nodiscard]] bool timeshiftPaused() const;
	[[nodiscard]] qulonglong timeshiftRetainedBytes() const;
	[[nodiscard]] bool mediaFileMode() const;
	[[nodiscard]] QString mediaTitle() const;
	[[nodiscard]] QString mediaPath() const;
	[[nodiscard]] QVariantMap mediaInfo() const;
	// Plays a transport-stream file, such as a recording, instead of live TV.
	Q_INVOKABLE void openMediaFile(const QString& path);
	[[nodiscard]] bool recording() const;
	[[nodiscard]] qint64 recordingElapsedMilliseconds() const;
	[[nodiscard]] qulonglong recordingBytes() const;
	[[nodiscard]] QString recordingPath() const;
	[[nodiscard]] bool recordingsActive() const;
	[[nodiscard]] bool timeshiftSaveActive() const;
	[[nodiscard]] double timeshiftSaveProgress() const;
	// Suggested file name, without folder and extension, for a recording of
	// the current channel that starts at the given time.
	Q_INVOKABLE QString suggestedRecordingName(const QDateTime& startTime) const;
	// Saves [start, end] of the timeshift cache (stream milliseconds) to the
	// recordings folder. Returns false if the request was rejected at once.
	Q_INVOKABLE bool saveTimeshiftRange(
		qint64 startMilliseconds,
		qint64 endMilliseconds,
		const QString& name);
	void setVolume(int volume);
	void setVideoOutput(PlaybackVideoOutput *videoOutput);
	void setVideotextImageProvider(VideotextImageProvider *provider);
	void playActiveChannel();
	void shutdown();

public slots:
	void stop();
	void restart();
	void adjustVolume(int steps);
	void selectAudioTrack(int pid);
	void selectAutomaticSubtitles();
	void selectSubtitleTrack(int trackIndex);
	void selectVideotextPage(int page);
	void setVideotextRenderingEnabled(bool enabled);
	void rememberAudioTrackForChannel();
	void seekTimeshift(qint64 milliseconds);
	void previewTimeshift(qint64 milliseconds);
	void jumpToLive();
	void pauseTimeshift();
	void resumeTimeshift();
	void toggleTimeshiftPause();
	void startRecording();
	void stopRecording();
	void toggleRecording();
	// Development hook for automation: "backend" reports a backend error,
	// "silence" drops tuner data until playback restarts, "audio" makes the
	// FFmpeg backend reopen its audio output.
	void injectPlaybackFault(const QString& kind);
	void cancelTimeshiftSave();

signals:
	void statusChanged();
	void activeChanged();
	void videoReadyChanged();
	void videoAspectRatioChanged();
	void volumeChanged();
	void audioTracksChanged();
	void audioSelectionChanged();
	void subtitleTracksChanged();
	void subtitleSelectionChanged();
	void videotextChanged();
	void playbackDiagnosticsChanged();
	void timeshiftChanged();
	void recordingChanged();
	void mediaChanged();
	void timeshiftSaveChanged();
	// A short message for an on-screen notice, such as a saved recording.
	void notice(const QString& message);
	void stopped();

private:
	class Impl;
	void requestTimeshiftSeek(qint64 milliseconds, bool previewOnly);
	void requestTimeshiftOperation(std::function<bool(Impl&)> operation);
	void requestPlayback();
	void finishStop(qulonglong generation);
	void reportChannelScanStops();
	void synchronizeVideoOutput();
	void updateStatus(QString status);
	void updateActive(bool active);
	void updateVideoReady(bool videoReady);
	void updateVideoAspectRatio(qreal videoAspectRatio);
	void updateVolume(int volume);
	void updateAudioTracks(QVariantList audioTracks);
	void updateAudioSelection(
		int selectedAudioPid,
		bool automaticAudioSelection,
		QString automaticAudioLabel,
		QString currentAudioLabel);
	void updateSubtitleTracks(QVariantList subtitleTracks);
	void updateSubtitleSelection(
		int selectedSubtitleTrack,
		bool automaticSubtitleSelection);
	void updateVideotext(
		std::optional<QImage> image,
		int page,
		bool available,
		std::optional<QVariantList> links);
	void updatePlaybackDiagnostics(QVariantMap playbackDiagnostics);
	void updateTimeshift(
		bool available,
		qint64 earliestMilliseconds,
		qint64 liveMilliseconds,
		qint64 positionMilliseconds,
		bool atLiveEdge,
		bool paused,
		bool mediaFile,
		qulonglong retainedBytes);
	void updateVideoRenderer();
	[[nodiscard]] QString uniqueRecordingPath(const QString& name) const;
	[[nodiscard]] static QVariantMap mediaInfoForFile(const QString& path);
	void clearMediaFile();
	// Shows the state of this window's channel's recording.
	void refreshRecording();
	void updateTimeshiftSaveProgress(double progress);
	void finishTimeshiftSave(
		quint64 id,
		const QString& path,
		bool written,
		const QString& error,
		quint64 bytes);
	void updateChannelMetadata(
		const QString& identity,
		const opentv::ProgramInformation& program);
	void cacheEpgEvents(
		const QString& identity,
		const std::vector<opentv::EpgEventInformation>& events);
	void rememberAudioTrack(const QString& identity, const QString& track);
	void rememberSubtitlePreference(
		const QString& identity,
		std::optional<SubtitlePreference> preference);

	AppController& _appController;
	ViewerSession& _session;
	std::unique_ptr<QThread> _playbackThread;
	RecordingManager& _recordingManager;
	std::unique_ptr<Impl> _impl;
	PlaybackVideoOutput *_videoOutput {};
	VideotextImageProvider *_videotextImageProvider {};
	QString _status {tr("Ready")};
	QVariantList _audioTracks;
	QVariantList _subtitleTracks;
	QVariantList _videotextLinks;
	QString _automaticAudioLabel {tr("Unknown")};
	QString _currentAudioLabel {tr("Unknown")};
	QVariantMap _playbackDiagnostics;
	QString _requestedChannelIdentity;
	QString _playbackBackend {QStringLiteral("ffmpeg")};
	bool _active {};
	bool _videoReady {};
	HardwareDecoderPreference _hardwareDecoderPreference;
	qreal _videoAspectRatio {16.0 / 9.0};
	int _volume {70};
	int _selectedAudioPid {-1};
	int _selectedSubtitleTrack {-1};
	int _videotextPage {100};
	int _videotextImageRevision {};
	bool _videotextAvailable {};
	bool _videotextPageReady {};
	bool _automaticAudioSelection {true};
	bool _automaticSubtitleSelection {true};
	bool _timeshiftAvailable {};
	bool _timeshiftAtLiveEdge {true};
	bool _timeshiftPaused {};
	qint64 _timeshiftEarliestMilliseconds {};
	qint64 _timeshiftLiveMilliseconds {};
	qint64 _timeshiftPositionMilliseconds {};
	qulonglong _timeshiftRetainedBytes {};
	bool _mediaFileMode {};
	// Stop requests from a channel search not yet answered.
	int _channelScanStopsPending {};
	QString _mediaTitle;
	QString _mediaPath;
	QVariantMap _mediaInfo;
	std::optional<RecordingManager::Status> _recordingStatus;
	bool _recordingsActive {};
	bool _timeshiftSaveActive {};
	double _timeshiftSaveProgress {};
	QHash<quint64, RecordingMetadata> _recordingMetadata;
	const std::shared_ptr<std::atomic_uint64_t> _timeshiftSeekRevision {
		std::make_shared<std::atomic_uint64_t>(0)
	};
	qulonglong _playbackGeneration {};
	LatestTaskDispatcher _channelRequests;
};
