#include "PlaybackController.hpp"

#include "AppController.hpp"
#include "FFmpegPlaybackBackend.hpp"
#include "GStreamerPlaybackBackend.hpp"
#include "MediaFileProbe.hpp"
#include "PlaybackBackend.hpp"
#include "PlaybackBackendTypes.hpp"
#include "PlaybackVideoOutput.hpp"
#include "PlaybackResourceMonitor.hpp"
#include "RecordingManager.hpp"
#include "SubtitleItem.hpp"
#include "SubtitleTrackSelection.hpp"
#include "LiveRecoveryPolicy.hpp"
#include "TimeshiftSave.hpp"
#include "VideotextSession.hpp"
#include "QtPlatformSelection.hpp"
#include "TimeshiftBuffer.hpp"
#include "TunerCandidates.hpp"
#include "LiveInput.hpp"
#include "PlaybackDiagnosticsReport.hpp"
#include "NetworkStreamPool.hpp"
#include "TunerPool.hpp"
#include "../viewer/ViewerSession.hpp"
#include "TransportStreamSubtitleExtractor.hpp"
#include "TransportStreamInbox.hpp"
#include "VideotextImageProvider.hpp"
#ifdef OPENTV_HAS_LINUX_DVB
#endif

#include "opentv/core/TsInspector.hpp"

#ifdef OPENTV_HAS_LINUX_DVB
#include "opentv/dvb/LinuxDvbTuner.hpp"
#endif

#include <QDateTime>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <variant>

Q_LOGGING_CATEGORY(
	playbackControllerLog,
	"opentv.playback.controller",
	QtWarningMsg)

namespace
{
	[[nodiscard]] QString streamKindName(opentv::ElementaryStreamKind kind)
	{
		switch (kind)
		{
			case opentv::ElementaryStreamKind::Video: return QStringLiteral("video");
			case opentv::ElementaryStreamKind::Audio: return QStringLiteral("audio");
			case opentv::ElementaryStreamKind::Teletext: return QStringLiteral("teletext");
			case opentv::ElementaryStreamKind::Subtitle: return QStringLiteral("subtitle");
			case opentv::ElementaryStreamKind::Data: return QStringLiteral("data");
			default: return QStringLiteral("unknown");
		}
	}

	[[nodiscard]] QVector<ChannelStream> channelStreams(
		const opentv::ProgramInformation& program)
	{
		QVector<ChannelStream> streams;
		streams.reserve(static_cast<qsizetype>(program.streams.size()));
		for (const auto& stream : program.streams)
		{
			streams.push_back(ChannelStream {
				.pid = stream.pid,
				.streamType = stream.streamType,
				.kind = streamKindName(stream.kind),
				.description = QString::fromStdString(stream.description),
				.language = QString::fromStdString(stream.language),
				.subtitleType = stream.subtitleType,
				.compositionPageId = stream.compositionPageId,
				.ancillaryPageId = stream.ancillaryPageId,
				.teletextType = stream.teletextType,
				.teletextMagazine = stream.teletextMagazine,
				.teletextPage = stream.teletextPage
			});
		}
		return streams;
	}

	// The PMT stream type of a service's video stream, or 0 when unknown.
	[[nodiscard]] int videoStreamType(
		const QVector<ChannelStream>& streams,
		int videoPid)
	{
		const auto stream = std::ranges::find(streams, videoPid, &ChannelStream::pid);
		return stream != streams.end() ? stream->streamType : 0;
	}

	[[nodiscard]] PlaybackSubtitleSelection subtitleSelection(
		const ChannelStream& stream)
	{
		const auto teletext = stream.kind.compare(
			QStringLiteral("teletext"),
			Qt::CaseInsensitive) == 0;
		const auto magazine = stream.teletextMagazine == 0
			? 8
			: stream.teletextMagazine;
		return {
			.pid = stream.pid,
			.compositionPageId = stream.compositionPageId,
			.ancillaryPageId = stream.ancillaryPageId,
			.teletext = teletext,
			.teletextPage = teletext
				? magazine * 100
					+ ((stream.teletextPage >> 4) & 0x0f) * 10
					+ (stream.teletextPage & 0x0f)
				: 0
		};
	}

	struct PlaybackChannelRequest
	{
		QString identity;
		std::optional<ChannelEntry> channel;
		QStringList audioPreferenceOrder;
		QString channelAudioOverride;
		QString subtitleDefaultMode;
		std::optional<SubtitlePreference> channelSubtitlePreference;
		QString dvbApiHost;
		int dvbApiPort {};
		bool dvbApiEnabled {};
		// The tuners that can receive the channel.
		std::vector<TunerCandidate> candidates;
	};

	[[nodiscard]] TimeshiftBufferConfiguration timeshiftConfiguration(
		const AppController& controller)
	{
		constexpr auto Mebibyte = 1024ULL * 1024ULL;
		return {
			.storageMode = controller.timeshiftStorageMode()
				== QStringLiteral("file")
					? TimeshiftStorageMode::File
					: TimeshiftStorageMode::Memory,
			.storagePath = controller.timeshiftStoragePath(),
			.memoryReserveBytes = static_cast<std::uint64_t>(
				controller.timeshiftMemoryReserveMiB()) * Mebibyte,
			.maximumMemoryBytes = static_cast<std::uint64_t>(
				controller.timeshiftMaximumMemorySizeMiB()) * Mebibyte,
			.maximumFileBytes = static_cast<std::uint64_t>(
				controller.timeshiftMaximumFileSizeMiB()) * Mebibyte,
			.diskReserveBytes = static_cast<std::uint64_t>(
				controller.timeshiftDiskReserveMiB()) * Mebibyte
		};
	}

	[[nodiscard]] SubtitleStyle subtitleStyle(const AppController& controller)
	{
		return {
			.fontFamily = controller.subtitleFontFamily(),
			.textSizePixels = controller.subtitleTextSize(),
			.scaleTextWithVideo = controller.subtitleScaleWithVideo(),
			.textColor = QColor {controller.subtitleTextColor()},
			.textOpacity = controller.subtitleTextOpacity(),
			.backgroundColor = QColor {controller.subtitleBackgroundColor()},
			.backgroundOpacity = controller.subtitleBackgroundOpacity(),
			.backgroundPadding = controller.subtitleBackgroundPadding(),
			.lineSpacing = controller.subtitleLineSpacing(),
			.separateLineBackgrounds =
				controller.subtitleSeparateLineBackgrounds(),
			.heightPercent = controller.subtitleHeight(),
			.bitmapSizePercent = controller.subtitleDvbSize(),
			.overrideBitmapPosition =
				controller.subtitleOverrideDvbPosition(),
			.overrideBitmapColors = controller.subtitleOverrideDvbColors()
		};
	}
}

class PlaybackController::Impl final : public QObject
{
public:
	enum class PlaybackSource
	{
		Live,
		// A transport-stream file, read through the timeshift cache.
		TransportStreamFile,
		// Any other file, which the backend reads itself.
		NativeFile
	};

	// Where playback is relative to the live edge, or the end of a file.
	enum class TimeshiftPosition
	{
		Live,
		// Fed from the cache, behind live.
		Behind,
		// The backend is held, or shows a still picture.
		Paused,
		// Paused at the end of a file; Play starts it again.
		Ended
	};

	explicit Impl(
		PlaybackController& owner,
		AppController& appController,
		TunerPool& tunerPool,
		NetworkStreamPool& networkStreams,
		RecordingManager& recordingManager,
		int ownerId)
		: _owner(owner),
		  _diagnosticsTimer(new QTimer(this)),
		  _timeshiftTimer(new QTimer(this)),
		  _tunerPool(&tunerPool),
		  _recordingManager(recordingManager),
		  _ownerId(ownerId),
		  _input(tunerPool, networkStreams, ownerId)
	{
		_volume = appController.viewerVolume();
		QObject::connect(&tunerPool, &TunerPool::changed, this,
			[this]() { retryWaitingForTuner(); });
		_videotext.setBackgroundOpacity(appController.videotextOpacity());
		_backendName = appController.playbackBackend();
		_hardwareDecoderPreference =
			appController.hardwareDecoderPreference();
		_timeshiftEnabled = appController.timeshiftEnabled();
		_timeshiftConfiguration = timeshiftConfiguration(appController);
		configureBackends();
		_diagnosticsTimer->setInterval(1000);
		QObject::connect(
			_diagnosticsTimer,
			&QTimer::timeout,
			this,
			[this]()
			{
				refreshPlaybackDiagnostics();
				checkLiveInput();
			});
		_timeshiftTimer->setInterval(100);
		QObject::connect(
			_timeshiftTimer,
			&QTimer::timeout,
			this,
			[this]()
			{
				indexMediaFile();
				feedTimeshift();
				publishTimeshift();
				advanceTimeshiftSave(false);
			});
	}

	~Impl()
	{
		// Closing the window completes a pending save first.
		advanceTimeshiftSave(true);
		stop();
	}

	void initialize()
	{
		_diagnosticsTimer->start();
		_timeshiftTimer->start();
		refreshPlaybackDiagnostics();
	}

	void shutdown()
	{
		_diagnosticsTimer->stop();
		_timeshiftTimer->stop();
		advanceTimeshiftSave(true);
		stop();
	}

	[[nodiscard]] QString status() const
	{
		return _status;
	}

	[[nodiscard]] bool active() const
	{
		return _active;
	}

	[[nodiscard]] bool videoReady() const
	{
		return _videoReady;
	}

	[[nodiscard]] qreal videoAspectRatio() const
	{
		return _videoAspectRatio;
	}

	[[nodiscard]] int volume() const
	{
		return _volume;
	}

	[[nodiscard]] QVariantList audioTracks() const
	{
		QVariantList tracks;
		for (const auto& stream : _availableAudioStreams)
		{
			tracks.push_back(QVariantMap {
				{QStringLiteral("pid"), stream.pid},
				{QStringLiteral("key"), audioTrackKey(stream)},
				{QStringLiteral("label"), audioTrackLabel(stream)}
			});
		}
		return tracks;
	}

	[[nodiscard]] int selectedAudioPid() const
	{
		return _selectedAudioPid;
	}

	[[nodiscard]] bool automaticAudioSelection() const
	{
		return _automaticAudioSelection;
	}

	[[nodiscard]] QString automaticAudioLabel() const
	{
		const auto *selected = selectAudioStream(
			_availableAudioStreams,
			_audioPreferenceOrder,
			_channelAudioOverride);
		return selected == nullptr
			? PlaybackController::tr("Unknown")
			: audioTrackLabel(*selected);
	}

	[[nodiscard]] QString currentAudioLabel() const
	{
		const auto selected = std::ranges::find(
			_availableAudioStreams,
			_selectedAudioPid,
			&ChannelStream::pid);
		return selected == _availableAudioStreams.end()
			? PlaybackController::tr("Unknown")
			: audioTrackLabel(*selected);
	}

	[[nodiscard]] bool automaticSubtitleSelection() const
	{
		return _automaticSubtitleSelection;
	}

	[[nodiscard]] QVariantList subtitleTracks() const
	{
		QVariantList tracks;
		for (auto index = qsizetype {0};
			index < _availableSubtitleStreams.size();
			++index)
		{
			const auto& stream = _availableSubtitleStreams[index];
			const auto label = subtitleTrackLabel(stream).trimmed();
			if (label.isEmpty())
			{
				continue;
			}
			tracks.push_back(QVariantMap {
				{QStringLiteral("index"), index},
				{QStringLiteral("pid"), stream.pid},
				{QStringLiteral("label"), label}
			});
		}
		return tracks;
	}

	[[nodiscard]] QVariantMap playbackDiagnostics() const
	{
		return _playbackDiagnostics;
	}

	void setVolume(int volume)
	{
		volume = std::clamp(volume, 0, 100);
		if (_volume == volume)
		{
			return;
		}
		_volume = volume;
		activeBackend().setVolume(static_cast<double>(_volume) / 100.0);
		qCDebug(playbackControllerLog)
			<< "Volume set to" << _volume << "percent";
		publish(
			[volume = _volume](PlaybackController& owner)
			{
				owner.updateVolume(volume);
			});
	}

	void adjustVolume(int steps)
	{
		setVolume(_volume + steps * 2);
	}

	void selectAudioTrack(int pid)
	{
		if (pid < 0)
		{
			_automaticAudioSelection = true;
			refreshAutomaticAudioSelection(true);
			publishAudioSelection();
			return;
		}
		const auto selected = std::ranges::find(
			_availableAudioStreams,
			pid,
			&ChannelStream::pid);
		if (selected == _availableAudioStreams.end())
		{
			setStatus(PlaybackController::tr("The selected audio track is unavailable"));
			return;
		}
		const auto changed =
			_automaticAudioSelection || _selectedAudioPid != pid;
		_automaticAudioSelection = false;
		_selectedAudioPid = pid;
		if (_currentService.has_value())
		{
			_currentService->audioPid = pid;
		}
		publishAudioSelection();
		if (changed)
		{
			switchBackendAudio();
		}
	}

	void selectAutomaticSubtitles()
	{
		const auto wasAutomatic = _automaticSubtitleSelection;
		_automaticSubtitleSelection = true;
		_channelSubtitlePreference.reset();
		resolveSubtitleSelection(true);
		if (!wasAutomatic)
		{
			publish(
				[identity = _currentChannelIdentity](PlaybackController& owner)
				{
					owner.rememberSubtitlePreference(identity, std::nullopt);
				});
		}
	}

	void selectSubtitleTrack(int trackIndex)
	{
		if (trackIndex < -1
			|| trackIndex >= _availableSubtitleStreams.size())
		{
			setStatus(PlaybackController::tr(
				"The selected subtitle track is unavailable"));
			return;
		}
		const auto previousTrack = _selectedSubtitleTrack;
		_automaticSubtitleSelection = false;
		_selectedSubtitleTrack = trackIndex;
		_channelSubtitlePreference = trackIndex < 0
			? SubtitlePreference {.format = QStringLiteral("off")}
			: subtitlePreferenceForStream(
				_availableSubtitleStreams[trackIndex]);
		applySubtitleSelectionToService();
		publish(
			[trackIndex,
			 identity = _currentChannelIdentity,
			 preference = _channelSubtitlePreference](PlaybackController& owner)
			{
				owner.updateSubtitleSelection(trackIndex, false);
				owner.rememberSubtitlePreference(identity, preference);
			});
		if (previousTrack != trackIndex)
		{
			switchBackendSubtitle();
		}
	}

	void selectVideotextPage(int page)
	{
		_videotext.selectPage(page);
	}

	void setVideotextRenderingEnabled(bool enabled)
	{
		_videotext.setRenderingEnabled(enabled);
	}

	void setVideotextBackgroundOpacity(int opacity)
	{
		_videotext.setBackgroundOpacity(opacity);
	}

	bool rememberAudioTrackForChannel()
	{
		if (_automaticAudioSelection)
		{
			setStatus(PlaybackController::tr(
				"Choose a specific live audio track before remembering it"));
			return false;
		}
		const auto selected = std::ranges::find(
			_availableAudioStreams,
			_selectedAudioPid,
			&ChannelStream::pid);
		if (selected == _availableAudioStreams.end())
		{
			return false;
		}
		publish(
			[identity = _currentChannelIdentity,
			 track = audioTrackKey(*selected)](PlaybackController& owner)
			{
				owner.rememberAudioTrack(identity, track);
			});
		return true;
	}

	void setVideoItems(
		QQuickItem *gstreamerVideoItem,
		FfmpegVideoItem *ffmpegVideoItem,
		SubtitleItem *subtitleItem,
		bool toneMappingEnabled)
	{
		_gstreamerBackend.setVideoItem(gstreamerVideoItem);
		_gstreamerBackend.setToneMappingEnabled(toneMappingEnabled);
		_ffmpegBackend.setVideoItem(ffmpegVideoItem);
		_gstreamerBackend.setSubtitleItem(subtitleItem);
		_ffmpegBackend.setSubtitleItem(subtitleItem);
	}

	void requestGeneration(qulonglong generation)
	{
		_requestedGeneration.store(generation, std::memory_order_release);
	}

	void playActiveChannel(
		qulonglong generation,
		PlaybackChannelRequest request)
	{
#ifdef OPENTV_HAS_LINUX_DVB
		qCInfo(playbackControllerLog)
			<< "Playback request" << generation << "for channel"
			<< request.identity;
		if (generation != _playbackGeneration
			|| generation != _requestedGeneration.load(std::memory_order_acquire))
		{
			return;
		}
		_liveRequest = request;
		_liveRecovery.reset();
		startActiveChannel(generation, std::move(request));
#else
		Q_UNUSED(generation)
		Q_UNUSED(request)
		setStatus(PlaybackController::tr(
			"Live DVB playback is not implemented on this platform yet"));
#endif
	}

	void stop(qulonglong generation, bool keepTuner = false)
	{
		_playbackGeneration = generation;
#ifdef OPENTV_HAS_LINUX_DVB
		// The tuner stays for the next channel, which shares it when it is on
		// the same transponder.
		auto kept = keepTuner ? _input.detachTuner() : LiveInput::KeptTuner {};
		stopPipeline();
		_input.keep(std::move(kept));
#else
		Q_UNUSED(keepTuner)
		stopPipeline();
#endif
	}

	void stop()
	{
		const auto generation = _playbackGeneration + 1;
		requestGeneration(generation);
		_playbackGeneration = generation;
		stopPipeline();
	}

	void applySettings(
		QString backendName,
		HardwareDecoderPreference hardwareDecoderPreference,
		bool timeshiftEnabled,
		TimeshiftBufferConfiguration timeshiftConfiguration)
	{
		// Live playback is restarted by the owner after a backend or decoder
		// change. A file restarts here, at the position it had reached.
		const auto decodingChanged = _backendName != backendName
			|| _hardwareDecoderPreference != hardwareDecoderPreference;
		const auto restartFile = decodingChanged && mediaFile()
			&& _currentService.has_value();
		const auto filePosition = restartFile
			? timeshiftPosition(sourceRange()) : 0;
		if (restartFile)
		{
			stopBackends();
		}
		_backendName = std::move(backendName);
		_hardwareDecoderPreference = std::move(hardwareDecoderPreference);
		const auto timeshiftChanged = _timeshiftEnabled != timeshiftEnabled
			|| _timeshiftConfiguration.storageMode
				!= timeshiftConfiguration.storageMode
			|| _timeshiftConfiguration.storagePath
				!= timeshiftConfiguration.storagePath
			|| _timeshiftConfiguration.memoryReserveBytes
				!= timeshiftConfiguration.memoryReserveBytes
			|| _timeshiftConfiguration.maximumMemoryBytes
				!= timeshiftConfiguration.maximumMemoryBytes
			|| _timeshiftConfiguration.maximumFileBytes
				!= timeshiftConfiguration.maximumFileBytes
			|| _timeshiftConfiguration.diskReserveBytes
				!= timeshiftConfiguration.diskReserveBytes;
		_timeshiftEnabled = timeshiftEnabled;
		_timeshiftConfiguration = std::move(timeshiftConfiguration);
		configureBackends();
		if (restartFile)
		{
			qCInfo(playbackControllerLog)
				<< "Restarting the file at" << filePosition
				<< "ms with the new playback settings";
			if (!seekTimeshift(filePosition))
			{
				setStatus(PlaybackController::tr(
					"Unable to restart the file with the new playback settings"));
			}
		}
		// File playback uses the cache as its source; new timeshift settings
		// apply from the next channel.
		if (timeshiftChanged && !mediaFile())
		{
			// A paused or delayed backend is held or fed from the cache that
			// is about to be discarded; it must return to live input.
			const auto detachedFromLive = paused() || behindLive();
			resetTimeshift();
			if (_timeshiftEnabled && _currentService.has_value())
			{
				startTimeshift(*_currentService);
			}
			if (detachedFromLive && _currentService.has_value())
			{
				qCInfo(playbackControllerLog)
					<< "Returning to live playback after a timeshift settings change";
				setVideoReady(false);
				if (!startBackend(*_currentService, _playbackGeneration))
				{
					stopPipeline();
				}
			}
		}
	}

	bool seekTimeshift(qint64 milliseconds, bool previewOnly = false)
	{
		if (!seekableSource() || !_currentService.has_value())
		{
			return false;
		}
		if (nativeFile())
		{
			return seekNativeFile(milliseconds, previewOnly);
		}
		// A file is indexed exactly only around where it plays; this moves
		// that window to the target, which takes a few megabytes of reading.
		if (_timeshiftBuffer.fileBacked()
			&& !_timeshiftBuffer.prepareFileSeek(milliseconds))
		{
			qCWarning(playbackControllerLog).noquote()
				<< "Unable to index the file at" << milliseconds << "ms:"
				<< _timeshiftBuffer.error();
		}
		const auto point = _timeshiftBuffer.seekPoint(milliseconds);
		if (!point.has_value())
		{
			return false;
		}
		qCInfo(playbackControllerLog)
			<< "Timeshift seek to" << milliseconds << "ms starts decoding at"
			<< _timeshiftBuffer.timeForOffset(point->offset) << "ms"
			<< (paused() ? "while paused" : "");
		// A seek while paused shows a still picture at the new position.
		const auto stillPicture = previewOnly || paused();
		auto service = *_currentService;
		service.previewFirstFrame = service.expectsVideo;
		service.liveInput = false;
		// Near the live edge the input after the start still arrives in real
		// time and needs the live startup margin.
		constexpr qint64 StoredAheadMilliseconds = 3000;
		service.storedInputAhead = mediaFile()
			|| _timeshiftBuffer.range().liveMilliseconds - point->milliseconds
				>= StoredAheadMilliseconds;
		service.previewOnly = stillPicture;
		_timeshiftPreviewOnly = stillPicture;
		service.startAlignment = service.expectsVideo
			? PlaybackStartAlignment::VideoRandomAccess
			: PlaybackStartAlignment::Immediate;
		// The stream carries audio up to about a second ahead of the video
		// it belongs to. Reading starts earlier than the picture decoding
		// starts from, so that audio is there; the backend skips the video
		// before the picture.
		constexpr qint64 AudioLeadMilliseconds = 1500;
		auto readOffset = point->offset;
		if (service.expectsVideo)
		{
			readOffset = std::clamp(
				_timeshiftBuffer.offsetForTime(
					_timeshiftBuffer.timeForOffset(point->offset) - AudioLeadMilliseconds),
				_timeshiftBuffer.startOffset(),
				point->offset);
		}
		service.videoStartSkipBytes = point->offset - readOffset;
		setVideoReady(false);
		if (!startBackend(service, _playbackGeneration))
		{
			return false;
		}
		leaveLiveEdge();
		_timeshiftReadOffset = readOffset;
		_timeshiftPlaybackStartMilliseconds = point->milliseconds;
		_timeshiftPausedPosition = point->milliseconds;
		_timeshiftPlaybackClock.restart();
		feedTimeshift();
		publishTimeshift();
		return true;
	}

	// Restarts the backend's own file input at a position. Like a
	// timeshift seek, a seek while paused shows a still picture.
	bool seekNativeFile(qint64 milliseconds, bool previewOnly)
	{
		const auto range = sourceRange();
		const auto target = range.available
			? std::clamp<qint64>(milliseconds, 0, std::max<qint64>(0, range.liveMilliseconds - 500))
			: 0;
		const auto stillPicture = previewOnly || paused();
		auto service = *_currentService;
		service.fileStartMilliseconds = target;
		service.previewFirstFrame = service.expectsVideo;
		service.previewOnly = stillPicture;
		_timeshiftPreviewOnly = stillPicture;
		qCInfo(playbackControllerLog) << "File seek to" << target << "ms"
			<< (stillPicture ? "(still picture)" : "");
		setVideoReady(false);
		if (!startBackend(service, _playbackGeneration))
		{
			return false;
		}
		leaveLiveEdge();
		_timeshiftPlaybackStartMilliseconds = target;
		_timeshiftPausedPosition = target;
		_timeshiftPlaybackClock.restart();
		publishTimeshift();
		return true;
	}

	bool jumpToLive()
	{
		const auto currentRange = _timeshiftBuffer.range();
		if (!currentRange.available)
		{
			return false;
		}
		// Only a successful seek leaves the paused state; otherwise the
		// backend is still held.
		const auto previous = _position;
		_position = TimeshiftPosition::Behind;
		if (seekTimeshift(currentRange.liveMilliseconds))
		{
			return true;
		}
		_position = previous;
		publishTimeshift();
		return false;
	}

	bool pauseTimeshift()
	{
		const auto currentRange = sourceRange();
		if (paused()
			|| !seekableSource()
			|| (!_timeshiftSessionAvailable && !nativeFile())
			|| !_currentService.has_value()
			|| !currentRange.available)
		{
			return false;
		}
		_timeshiftPausedPosition = timeshiftPosition(currentRange);
		// Live input keeps filling the cache but no longer reaches the backend.
		_position = TimeshiftPosition::Paused;
		activeBackend().holdPresentation();
		qCInfo(playbackControllerLog)
			<< "Timeshift paused at" << _timeshiftPausedPosition << "ms";
		publishTimeshift();
		return true;
	}

	bool resumeTimeshift()
	{
		if (!paused())
		{
			return false;
		}
		const auto fromStart = ended();
		_position = TimeshiftPosition::Behind;
		const auto currentRange = sourceRange();
		auto position = std::max<qint64>(
			_timeshiftPausedPosition,
			currentRange.earliestMilliseconds);
		if (fromStart)
		{
			position = currentRange.earliestMilliseconds;
		}
		qCInfo(playbackControllerLog)
			<< "Timeshift resumes at" << position << "ms";
		if (!seekTimeshift(position))
		{
			_position = fromStart ? TimeshiftPosition::Ended : TimeshiftPosition::Paused;
			publishTimeshift();
			return false;
		}
		return true;
	}

	// Records the playing live service; the recording holds its own lease
	// of it and continues when this window changes channel or closes.
	void startRecording(quint64 id, int viewerId, RecordingMetadata metadata, QString path)
	{
		if (_input.source() == nullptr || _input.lease() == nullptr || mediaFile())
		{
			publish([](PlaybackController& owner)
				{
					emit owner.notice(PlaybackController::tr("No channel is playing"));
				});
			return;
		}
		_recordingManager.start(id, viewerId, std::move(metadata), std::move(path), *_input.source());
	}

	// Live playback failed: a backend error, a full input buffer, or a tuner
	// that stopped delivering data. Release the tuner and start the channel
	// again after a growing delay. A recording of the channel continues once
	// playback is back. Only repeated failures stop playback.
	void recoverPlayback(const QString& reason)
	{
		const auto generation = _playbackGeneration;
		const auto live = !mediaFile() && _liveRequest.has_value()
			&& !_liveRequest->identity.isEmpty()
			&& _liveRequest->identity == _currentChannelIdentity;
		stopPipeline();
		if (!live)
		{
			setStatus(reason);
			return;
		}
		const auto delay = _liveRecovery.failed();
		if (!delay)
		{
			qCWarning(playbackControllerLog).noquote()
				<< "Playback" << generation << "stopped after"
				<< _liveRecovery.attempts() << "recovery attempts:" << reason;
			setStatus(PlaybackController::tr("Playback stopped: %1").arg(reason));
			return;
		}
		qCWarning(playbackControllerLog).noquote()
			<< "Playback" << generation << "restarts in" << delay->count() << "ms, attempt"
			<< _liveRecovery.attempts() << "of" << LiveRecoveryPolicy::MaximumAttempts << ":" << reason;
		setStatus(PlaybackController::tr("%1; restarting playback…").arg(reason));
		QTimer::singleShot(*delay, this, [this, generation]()
			{
				if (generation != _playbackGeneration
					|| generation != _requestedGeneration.load(std::memory_order_acquire)
					|| !_liveRequest.has_value()
					|| _currentService.has_value())
				{
					return;
				}
				auto request = *_liveRequest;
				startActiveChannel(generation, std::move(request));
			});
	}

	void injectFault(const QString& kind)
	{
		qCWarning(playbackControllerLog).noquote() << "Injected playback fault" << kind;
		if (kind == QStringLiteral("backend"))
		{
			recoverPlayback(QStringLiteral("Injected backend error"));
		}
		else if (kind == QStringLiteral("silence"))
		{
			_dropTransportData = true;
		}
		else if (kind == QStringLiteral("audio"))
		{
			activeBackend().simulateAudioOutputFailure();
		}
	}

	// The pool's tuners changed: a channel waiting for a tuner tries again
	// when one of its tuners could be free.
	void retryWaitingForTuner()
	{
#ifdef OPENTV_HAS_LINUX_DVB
		if (!_input.waiting() || !_liveRequest.has_value()
			|| _playbackGeneration != _requestedGeneration.load(std::memory_order_acquire))
		{
			return;
		}
		if (!_input.tunerMayBeFree())
		{
			return;
		}
		qCInfo(playbackControllerLog) << "Playback" << _playbackGeneration
			<< "retries the channel that waits for a tuner";
		auto request = *_liveRequest;
		startActiveChannel(_playbackGeneration, std::move(request));
#endif
	}

	// A frontend that loses lock produces no error, only silence.
	void checkLiveInput()
	{
		if (mediaFile() || _input.lease() == nullptr || !_currentService.has_value()
			|| !_lastTransportData.isValid()
			|| _lastTransportData.elapsed() < LiveInputTimeoutMilliseconds)
		{
			return;
		}
		recoverPlayback(_input.stream()
			? PlaybackController::tr("The stream stopped delivering data")
			: PlaybackController::tr("The tuner stopped delivering data"));
	}

	void startTimeshiftSave(
		quint64 id,
		qint64 startMilliseconds,
		qint64 endMilliseconds,
		QString path)
	{
		const auto fail = [this, id, &path](QString error)
		{
			qCWarning(playbackControllerLog).noquote()
				<< "Unable to save timeshift range:" << error;
			publish(
				[id, path, error = std::move(error)](PlaybackController& owner)
				{
					owner.finishTimeshiftSave(id, path, false, error, 0);
				});
		};
		if (_timeshiftSave)
		{
			fail(PlaybackController::tr("Another timeshift range is still being saved"));
			return;
		}
		if (!_timeshiftEnabled || !_timeshiftSessionAvailable)
		{
			fail(PlaybackController::tr("The timeshift cache is not available"));
			return;
		}
		auto started = TimeshiftSave::start(_timeshiftBuffer, startMilliseconds, endMilliseconds, path);
		if (auto *error = std::get_if<QString>(&started))
		{
			fail(*error);
			return;
		}
		_timeshiftSave = std::move(std::get<std::unique_ptr<TimeshiftSave>>(started));
		_timeshiftSaveId = id;
		advanceTimeshiftSave(false);
	}

	void cancelTimeshiftSave()
	{
		if (!_timeshiftSave)
		{
			return;
		}
		auto save = std::move(_timeshiftSave);
		save->cancel();
		publish(
			[id = _timeshiftSaveId, path = save->path()](PlaybackController& owner)
			{
				owner.finishTimeshiftSave(id, path, false,
					PlaybackController::tr("Saving was cancelled"), 0);
			});
	}

	// Copies the next part of a pending save. Draining copies the rest at
	// once, waiting for the writer.
	void advanceTimeshiftSave(bool drain)
	{
		if (!_timeshiftSave)
		{
			return;
		}
		const auto progress = _timeshiftSave->advance(_timeshiftBuffer, drain);
		if (!progress.finished)
		{
			publish([share = progress.share](PlaybackController& owner)
				{
					owner.updateTimeshiftSaveProgress(share);
				});
			return;
		}
		const auto save = std::move(_timeshiftSave);
		publish(
			[id = _timeshiftSaveId, path = save->path(), progress](PlaybackController& owner)
			{
				owner.finishTimeshiftSave(id, path, progress.written, progress.error, progress.bytes);
			});
	}

	void refreshAudioSelection()
	{
		refreshAutomaticAudioSelection(true);
	}

	void setAudioPreferences(
		QStringList audioPreferenceOrder,
		QString channelAudioOverride)
	{
		_audioPreferenceOrder = std::move(audioPreferenceOrder);
		_channelAudioOverride = std::move(channelAudioOverride);
	}

	void setSubtitleSelectionSettings(
		QString subtitleDefaultMode,
		std::optional<SubtitlePreference> channelSubtitlePreference)
	{
		_subtitleDefaultMode = std::move(subtitleDefaultMode);
		_channelSubtitlePreference = std::move(channelSubtitlePreference);
		_automaticSubtitleSelection = !_channelSubtitlePreference.has_value();
		resolveSubtitleSelection(true);
	}

private:
	template<typename Function>
	void publish(Function function)
	{
		QMetaObject::invokeMethod(
			&_owner,
			[owner = &_owner, function = std::move(function)]() mutable
			{
				function(*owner);
			},
			Qt::QueuedConnection);
	}

	void publishAudioTracks()
	{
		publish(
			[audioTracks = audioTracks()](PlaybackController& owner) mutable
			{
				owner.updateAudioTracks(std::move(audioTracks));
			});
	}

	void publishAudioSelection()
	{
		publish(
			[selectedAudioPid = _selectedAudioPid,
			 automaticAudioSelection = _automaticAudioSelection,
			 automaticAudioLabel = automaticAudioLabel(),
			 currentAudioLabel = currentAudioLabel()](
				PlaybackController& owner) mutable
			{
				owner.updateAudioSelection(
					selectedAudioPid,
					automaticAudioSelection,
					std::move(automaticAudioLabel),
					std::move(currentAudioLabel));
			});
	}

	void publishSubtitleTracks()
	{
		publish(
			[tracks = subtitleTracks()](PlaybackController& owner) mutable
			{
				owner.updateSubtitleTracks(std::move(tracks));
			});
	}

	[[nodiscard]] PlaybackEventCallback backendCallback(
		qulonglong generation,
		qulonglong backendRevision)
	{
		return [this, generation, backendRevision](
			PlaybackEvent event,
			std::string message,
			double videoAspectRatio)
		{
			QMetaObject::invokeMethod(
				this,
				[this,
					generation,
					backendRevision,
					event,
					videoAspectRatio,
					message = std::move(message)]()
				{
					if (generation != _playbackGeneration
						|| generation != _requestedGeneration.load(
							std::memory_order_acquire)
						|| backendRevision != _backendRevision)
					{
						return;
					}
					if (event == PlaybackEvent::VideoAspectRatioChanged)
					{
						qCDebug(playbackControllerLog)
							<< "Playback" << generation
							<< "video aspect ratio" << videoAspectRatio;
						setVideoAspectRatio(videoAspectRatio);
						return;
					}
					if (event == PlaybackEvent::EndOfStream)
					{
						if (mediaFile() && !paused())
						{
							const auto range = sourceRange();
							_position = TimeshiftPosition::Ended;
							_timeshiftPausedPosition = range.liveMilliseconds;
							publishTimeshift();
						}
						setStatus(PlaybackController::tr("End of the file"));
						return;
					}
					if (event == PlaybackEvent::Error
						|| event == PlaybackEvent::Stopped)
					{
						qCInfo(playbackControllerLog).noquote()
							<< "Playback" << generation << "backend event"
							<< static_cast<int>(event) << ":"
							<< QString::fromStdString(message);
						recoverPlayback(QString::fromStdString(message));
						return;
					}
					if (event == PlaybackEvent::VideoReady)
					{
						setVideoAspectRatio(videoAspectRatio);
						setVideoReady(true);
					}
					qCInfo(playbackControllerLog).noquote()
						<< "Playback" << generation << "backend event"
						<< static_cast<int>(event) << ":"
						<< QString::fromStdString(message);
					setStatus(QString::fromStdString(message));
				},
				Qt::QueuedConnection);
		};
	}

	[[nodiscard]] bool startBackend(
		const PlaybackServiceSelection& service,
		qulonglong generation)
	{
		const auto backendRevision = ++_backendRevision;
		openBackendCapture(service);
		return activeBackend().start(
			service,
			backendCallback(generation, backendRevision),
			{});
	}

	void setAvailableAudioStreams(
		QVector<ChannelStream> streams,
		bool reevaluateSelection)
	{
		streams.erase(
			std::remove_if(
				streams.begin(),
				streams.end(),
				[](const ChannelStream& stream)
				{
					return stream.kind.compare(
						QStringLiteral("audio"),
						Qt::CaseInsensitive) != 0;
				}),
			streams.end());
		if (_availableAudioStreams == streams)
		{
			return;
		}
		_availableAudioStreams = std::move(streams);
		if (_currentService.has_value())
		{
			_currentService->audioPids.clear();
			for (const auto& stream : _availableAudioStreams)
			{
				_currentService->audioPids.push_back(stream.pid);
			}
		}
		publishAudioTracks();
		if (reevaluateSelection)
		{
			if (_automaticAudioSelection)
			{
				refreshAutomaticAudioSelection(true);
			}
			else if (std::ranges::find(
				_availableAudioStreams,
				_selectedAudioPid,
				&ChannelStream::pid) == _availableAudioStreams.end())
			{
				_automaticAudioSelection = true;
				refreshAutomaticAudioSelection(true);
			}
		}
	}

	void setAvailableSubtitleStreams(QVector<ChannelStream> streams)
	{
		const auto previousSelection = _currentService.has_value()
			? _currentService->subtitleStream
			: std::optional<PlaybackSubtitleSelection> {};
		streams.erase(
			std::remove_if(
				streams.begin(),
				streams.end(),
				[](const ChannelStream& stream)
				{
					return !isDvbSubtitleStream(stream)
						&& !isTeletextSubtitleStream(stream);
				}),
			streams.end());
		if (_availableSubtitleStreams == streams)
		{
			return;
		}
		_availableSubtitleStreams = std::move(streams);
		std::vector<PlaybackSubtitleSelection> subtitleSelections;
		subtitleSelections.reserve(static_cast<std::size_t>(
			_availableSubtitleStreams.size()));
		for (const auto& stream : _availableSubtitleStreams)
		{
			subtitleSelections.push_back(subtitleSelection(stream));
		}
		if (_currentService.has_value())
		{
			_currentService->subtitleStreams = subtitleSelections;
			if (_active)
			{
				activeBackend().setSubtitleStreams(subtitleSelections);
			}
		}
		resolveSubtitleSelection(false);
		publishSubtitleTracks();
		if (_active
			&& _currentService.has_value()
			&& previousSelection != _currentService->subtitleStream)
		{
			switchBackendSubtitle();
		}
	}

	void applySubtitleSelectionToService()
	{
		if (!_currentService.has_value())
		{
			return;
		}
		_currentService->subtitleStream.reset();
		if (_selectedSubtitleTrack >= 0
			&& _selectedSubtitleTrack < _availableSubtitleStreams.size())
		{
			_currentService->subtitleStream = subtitleSelection(
				_availableSubtitleStreams[_selectedSubtitleTrack]);
		}
	}

	[[nodiscard]] int resolvedSubtitleTrack() const
	{
		const ChannelStream *selected {};
		if (!_automaticSubtitleSelection && _channelSubtitlePreference)
		{
			if (_channelSubtitlePreference->format == QStringLiteral("off"))
			{
				return -1;
			}
			selected = selectRememberedSubtitleStream(
				_availableSubtitleStreams,
				*_channelSubtitlePreference);
			if (selected == nullptr && !_liveSubtitleMetadataReady)
			{
				return -1;
			}
		}
		if (selected == nullptr)
		{
			selected = selectPreferredSubtitleStream(
				_availableSubtitleStreams,
				_subtitleDefaultMode);
		}
		return selected == nullptr
			? -1
			: static_cast<int>(selected - _availableSubtitleStreams.constData());
	}

	void resolveSubtitleSelection(bool switchBackend)
	{
		const auto trackIndex = resolvedSubtitleTrack();
		const auto changed = _selectedSubtitleTrack != trackIndex;
		_selectedSubtitleTrack = trackIndex;
		applySubtitleSelectionToService();
		publish(
			[trackIndex,
			 automatic = _automaticSubtitleSelection](PlaybackController& owner)
			{
				owner.updateSubtitleSelection(trackIndex, automatic);
			});
		if (changed && switchBackend)
		{
			switchBackendSubtitle();
		}
	}

	void refreshAutomaticAudioSelection(bool restart)
	{
		if (!_automaticAudioSelection)
		{
			return;
		}
		const auto *selected = selectAudioStream(
			_availableAudioStreams,
			_audioPreferenceOrder,
			_channelAudioOverride);
		const auto pid = selected != nullptr ? selected->pid : -1;
		const auto changed = _selectedAudioPid != pid;
		_selectedAudioPid = pid;
		if (_currentService.has_value())
		{
			_currentService->audioPid = pid;
		}
		if (changed)
		{
			publishAudioSelection();
			if (restart)
			{
				switchBackendAudio();
			}
		}
	}

	void switchBackendAudio()
	{
#ifdef OPENTV_HAS_LINUX_DVB
		if (!_active
			|| !_currentService.has_value()
			|| (!mediaFile() && (_input.lease() == nullptr || !_input.lease()->active()))
			|| _currentService->audioPid < 0)
		{
			return;
		}
		setStatus(PlaybackController::tr("Switching audio to %1…")
			.arg(currentAudioLabel()));
		bool switched = false;
		auto& backend = activeBackend();
		if (backend.audioSwitchMode() == PlaybackAudioSwitchMode::InPlace)
		{
			switched = backend.selectAudioPid(_currentService->audioPid);
		}
		else
		{
			if (behindLive())
			{
				switched = seekTimeshift(
					timeshiftPosition(sourceRange()));
			}
			else
			{
				setVideoReady(false);
				switched = startBackend(
					*_currentService,
					_playbackGeneration);
			}
		}
		if (!switched)
		{
			setStatus(PlaybackController::tr(
				"The selected audio track is not ready yet"));
		}
		else
		{
			setStatus(PlaybackController::tr("Audio: %1")
				.arg(currentAudioLabel()));
		}
#endif
	}

	void switchBackendSubtitle()
	{
#ifdef OPENTV_HAS_LINUX_DVB
		if (!_active
			|| !_currentService.has_value()
			|| (!mediaFile() && (_input.lease() == nullptr || !_input.lease()->active())))
		{
			return;
		}
		const auto switched = activeBackend().selectSubtitleStream(
			_currentService->subtitleStream);
		setStatus(switched
			? _selectedSubtitleTrack >= 0
				? PlaybackController::tr("Subtitles enabled")
				: PlaybackController::tr("Subtitles disabled")
			: PlaybackController::tr("Unable to change subtitle track"));
#endif
	}




	void updateLiveProgram(
		const QString& identity,
		const opentv::ProgramInformation& program,
		qulonglong generation)
	{
		if (generation != _playbackGeneration
			|| generation != _requestedGeneration.load(
				std::memory_order_acquire)
			|| identity != _currentChannelIdentity)
		{
			return;
		}
		// The tuner reports the PMT twice a second; the GUI thread only needs
		// to compare and store it when it changed.
		if (_publishedLiveProgram != program)
		{
			_publishedLiveProgram = program;
			// A stream channel whose stored PIDs are no longer in the stream
			// starts again once the GUI thread stored the live ones.
			const auto restart = streamNeedsRestart(identity, program);
			publish(
				[identity, program, restart](PlaybackController& owner)
				{
					owner.updateChannelMetadata(identity, program);
					if (restart && owner._requestedChannelIdentity == identity)
					{
						owner.restart();
					}
				});
		}
		auto streams = channelStreams(program);
		setAvailableAudioStreams(streams, true);
		_liveSubtitleMetadataReady = true;
		setAvailableSubtitleStreams(streams);
		_videotext.configure(streams, false);
		resolveSubtitleSelection(true);
	}

	// Whether the stream channel was started with PIDs its live PMT no
	// longer has, or without the ones it has. Once per change, so a channel
	// whose stored data cannot be updated does not restart again and again.
	[[nodiscard]] bool streamNeedsRestart(
		const QString& identity,
		const opentv::ProgramInformation& program)
	{
		if (!_input.stream() || !_currentService.has_value() || program.streams.empty())
		{
			return false;
		}
		const auto video = std::ranges::find(
			program.streams, opentv::ElementaryStreamKind::Video, &opentv::ElementaryStreamInformation::kind);
		const auto liveVideoPid = video != program.streams.end() ? int {video->pid} : -1;
		const auto& service = *_currentService;
		const auto audioPresent = service.audioPid < 0
			|| std::ranges::any_of(program.streams, [&service](const auto& stream)
				{
					return stream.pid == service.audioPid;
				});
		const auto changed = liveVideoPid != service.videoPid
			|| program.pcrPid != service.pcrPid
			|| !audioPresent;
		if (!changed)
		{
			return false;
		}
		auto signature = QStringLiteral("%1/%2/%3/%4")
			.arg(identity).arg(liveVideoPid).arg(program.pcrPid).arg(program.pmtPid);
		for (const auto& stream : program.streams)
		{
			signature += QStringLiteral(",%1").arg(stream.pid);
		}
		if (signature == _streamRestartSignature)
		{
			return false;
		}
		_streamRestartSignature = std::move(signature);
		qCInfo(playbackControllerLog).noquote()
			<< "The stream of" << identity << "changed: video" << service.videoPid << "->" << liveVideoPid
			<< "PCR" << service.pcrPid << "->" << program.pcrPid << "; restarting with the live PIDs";
		return true;
	}

	void updateEpgEvents(
		const QString& identity,
		std::vector<opentv::EpgEventInformation> events,
		qulonglong generation)
	{
		if (generation != _playbackGeneration
			|| generation != _requestedGeneration.load(
				std::memory_order_acquire)
			|| identity != _currentChannelIdentity)
		{
			return;
		}
		publish(
			[identity, events = std::move(events)](
				PlaybackController& owner) mutable
			{
				owner.cacheEpgEvents(identity, events);
			});
	}

	void startActiveChannel(
		qulonglong generation,
		PlaybackChannelRequest request)
	{
#ifdef OPENTV_HAS_LINUX_DVB
		if (generation != _playbackGeneration
			|| generation != _requestedGeneration.load(
				std::memory_order_acquire))
		{
			return;
		}
		const auto& identity = request.identity;
		const auto& channel = request.channel;
		// The previous channel's tuner, kept during the change: it lets this
		// request share it when the transponder is the same, and is released
		// before tuning another transponder. It goes when this returns.
		const auto previousLease = _input.takeKeptTuner(channel.has_value() && !isStreamChannel(*channel)
			? std::optional {transponderOf(*channel)} : std::nullopt);
		if (!channel.has_value())
		{
			setStatus(PlaybackController::tr("Select a channel to start playback"));
			return;
		}
		// The receiver of a stream channel descrambles it.
		const auto streamChannel = isStreamChannel(*channel);
		const auto descramble = channel->encrypted && !streamChannel;
		if (descramble && !request.dvbApiEnabled)
		{
			setStatus(PlaybackController::tr(
				"%1 is encrypted; enable DVBAPI under Conditional access")
					.arg(channel->name));
			return;
		}
		qCInfo(playbackControllerLog)
			<< "Starting channel" << channel->name
			<< "service" << channel->serviceId
			<< "on" << channel->frequencyKhz << channel->polarization
			<< "satellite" << channel->satellitePosition;
		const auto radioService =
			channel->serviceType == 2
			|| channel->serviceType == 10
			|| channel->type.compare(
				QStringLiteral("Radio"),
				Qt::CaseInsensitive) == 0;
		_currentChannelIdentity = identity;
		_channelStarted.start();
		_publishedLiveProgram.reset();
		_audioPreferenceOrder = std::move(request.audioPreferenceOrder);
		_channelAudioOverride = std::move(request.channelAudioOverride);
		_automaticAudioSelection = true;
		setAvailableAudioStreams(channel->streams, false);
		_currentService.reset();
		_subtitleDefaultMode = std::move(request.subtitleDefaultMode);
		_channelSubtitlePreference = std::move(
			request.channelSubtitlePreference);
		_automaticSubtitleSelection =
			!_channelSubtitlePreference.has_value();
		_liveSubtitleMetadataReady = false;
		_selectedSubtitleTrack = -1;
		setAvailableSubtitleStreams(channel->streams);
		_videotext.configure(channel->streams, true);
		resolveSubtitleSelection(false);
		const auto *audioStream = selectAudioStream(
			_availableAudioStreams,
			_audioPreferenceOrder,
			_channelAudioOverride);
		_selectedAudioPid = audioStream != nullptr ? audioStream->pid : -1;
		publishAudioSelection();
		PlaybackServiceSelection service {
			.serviceId = channel->serviceId,
			.pmtPid = channel->pmtPid,
			.pcrPid = channel->pcrPid,
			.videoPid = channel->videoPid,
			.videoStreamType = videoStreamType(channel->streams, channel->videoPid),
			.audioPid = _selectedAudioPid,
			.subtitleStream = _selectedSubtitleTrack >= 0
				? std::optional<PlaybackSubtitleSelection> {subtitleSelection(
					_availableSubtitleStreams[_selectedSubtitleTrack])}
				: std::nullopt,
			.audioPids = {},
			.streamPids = {},
			.subtitleStreams = {},
			.expectsVideo = !radioService,
			.startAlignment = descramble && !radioService
				? PlaybackStartAlignment::VideoPayloadUnit
				: PlaybackStartAlignment::Immediate,
			.liveInput = true
		};
		for (const auto& stream : _availableAudioStreams)
		{
			service.audioPids.push_back(stream.pid);
		}
		for (const auto& stream : channel->streams)
		{
			service.streamPids.push_back(stream.pid);
		}
		for (const auto& stream : _availableSubtitleStreams)
		{
			service.subtitleStreams.push_back(subtitleSelection(stream));
		}
		_currentService = service;
		startTimeshift(service);
		// The tuner pool delivers the service descrambled and filtered,
		// shared with other windows and recordings of it.
		ServiceStream::Request serviceRequest {.service = service, .descrambling = {}};
		if (descramble)
		{
			serviceRequest.descrambling = ServiceStream::Descrambling {
				.service = {
					.serviceId = static_cast<std::uint16_t>(channel->serviceId),
					.pmtPid = static_cast<std::uint16_t>(channel->pmtPid),
					.transportStreamId = static_cast<std::uint16_t>(channel->transportStreamId),
					.originalNetworkId = static_cast<std::uint16_t>(channel->originalNetworkId),
					.dvbNamespace = channel->dvbNamespace,
					.adapterIndex = 0
				},
				.host = request.dvbApiHost.toStdString(),
				.port = static_cast<std::uint16_t>(request.dvbApiPort)
			};
		}
		const auto backendStarted = startBackend(service, generation);
		if (!backendStarted)
		{
			// Stopping the pipeline also discards the backend's own queued
			// error report, so the failure is counted once.
			recoverPlayback(PlaybackController::tr("Unable to start playback"));
			return;
		}
		if (generation != _requestedGeneration.load(std::memory_order_acquire))
		{
			stopBackends();
			return;
		}

		if (streamChannel)
		{
			startStreamChannel(*channel, service, generation);
			return;
		}
		const auto candidates = request.candidates;
		if (candidates.empty())
		{
			stopBackends();
			setStatus(PlaybackController::tr("No enabled tuner can receive %1")
				.arg(channel->satelliteName));
			return;
		}
		const auto serviceId = channel->serviceId;
		const auto wasWaiting = _input.waiting();
		const auto opened = _input.openTuner(
			TunerServiceSource {
				.transponder = transponderOf(*channel),
				.candidates = candidates,
				.service = std::move(serviceRequest)
			},
			liveSubscriber(identity, serviceId, generation),
			[this, name = channel->name](const TunerCandidate& candidate)
			{
				qCInfo(playbackControllerLog).noquote()
					<< "Trying tuner" << candidate.index << candidate.name
					<< QString::fromStdString(candidate.request.frontendPath.string())
					<< "through" << QString::fromStdString(
						opentv::describeRouting(candidate.request.routing));
				setStatus(PlaybackController::tr("Tuning %1 with %2…")
					.arg(name, candidate.name));
			},
			// A newer channel request abandons tuning, instead of waiting
			// for each candidate's lock timeout.
			[this, generation]()
			{
				return generation != _requestedGeneration.load(std::memory_order_acquire);
			});
		if (generation != _requestedGeneration.load(std::memory_order_acquire))
		{
			_input.release();
			stopBackends();
			return;
		}
		switch (opened.outcome)
		{
			case LiveInput::Outcome::Receiving:
			{
				const auto& lease = *_input.lease();
				_serviceFilterActive = lease.filtered();
				_lastTransportData.restart();
				_dropTransportData = false;
				qCInfo(playbackControllerLog).noquote()
					<< "Tuner" << lease.sourceName() << "locked for playback"
					<< generation << (lease.shared() ? "(shared)" : "");
				setActive(true);
				setStatus(PlaybackController::tr(
					"%1 locked; buffering service %2…")
						.arg(channel->name)
						.arg(channel->serviceId));
				return;
			}
			case LiveInput::Outcome::Waiting:
			{
				// Never refuse the channel: show black and start as soon as
				// the pool has a tuner for it. The pool keeps the waiting
				// order.
				stopBackends();
				_liveRecovery.reset();
				const auto message = PlaybackController::tr(
					"Waiting for a free tuner for %1…").arg(channel->name);
				setStatus(message);
				if (!wasWaiting)
				{
					publish([message](PlaybackController& owner)
						{
							emit owner.notice(message);
						});
				}
				return;
			}
			case LiveInput::Outcome::Failed:
				if (_liveRecovery.recovering())
				{
					// Restarting after a failure: keep trying for a while.
					recoverPlayback(opened.error);
					return;
				}
				break;
			case LiveInput::Outcome::Cancelled:
				break;
		}
		stopBackends();
		setStatus(opened.error);
#else
		Q_UNUSED(generation)
		Q_UNUSED(request)
		setStatus(PlaybackController::tr(
			"Live DVB playback is not implemented on this platform yet"));
#endif
	}

	// A stream channel: the network pool connects to its stream, or shares
	// the connection of another window or a recording of it.
	void startStreamChannel(
		const ChannelEntry& channel,
		const PlaybackServiceSelection& service,
		qulonglong generation)
	{
		const QUrl url {channel.streamUrl};
		_input.openStream(
			NetworkServiceSource {
				.url = url,
				.name = channel.satelliteName,
				.service = service
			},
			liveSubscriber(_currentChannelIdentity, channel.serviceId, generation));
		_serviceFilterActive = true;
		_lastTransportData.restart();
		_dropTransportData = false;
		qCInfo(playbackControllerLog).noquote()
			<< "Stream" << url.toString(QUrl::RemoveUserInfo) << "opened for playback" << generation
			<< (_input.lease()->shared() ? "(shared)" : "");
		setActive(true);
		setStatus(PlaybackController::tr("Connecting to %1 for %2…")
			.arg(channel.satelliteName, channel.name));
	}

	// What a tuner or a network stream delivers to the playing service: its
	// tables, status messages and the service's stream.
	[[nodiscard]] LiveSubscriber liveSubscriber(
		const QString& identity,
		int serviceId,
		qulonglong generation)
	{
		return LiveSubscriber {
			.owner = _ownerId,
			.statistics =
				[this, identity, serviceId, generation](
					opentv::TsInspectionResult inspectionResult)
				{
					if (!inspectionResult.epgEvents.empty())
					{
						auto epgEvents = std::move(inspectionResult.epgEvents);
						QMetaObject::invokeMethod(
							this,
							[this,
							 identity,
							 generation,
							 epgEvents = std::move(epgEvents)]() mutable
							{
								updateEpgEvents(
									identity,
									std::move(epgEvents),
									generation);
							},
							Qt::QueuedConnection);
					}
					const auto program = std::ranges::find(
						inspectionResult.programs,
						serviceId,
						&opentv::ProgramInformation::programNumber);
					if (program == inspectionResult.programs.end()
						|| program->streams.empty())
					{
						return;
					}
					auto programInformation = *program;
					QMetaObject::invokeMethod(
						this,
						[this,
							identity,
							generation,
							programInformation = std::move(programInformation)]()
						{
							updateLiveProgram(
								identity,
								programInformation,
								generation);
						},
						Qt::QueuedConnection);
				},
			.status =
				[this, generation](std::string message)
				{
					QMetaObject::invokeMethod(
						this,
						[this, generation, message = std::move(message)]()
						{
							if (generation != _playbackGeneration
								|| generation != _requestedGeneration.load(
									std::memory_order_acquire))
							{
								return;
							}
							qCInfo(playbackControllerLog).noquote()
								<< "Playback" << generation << "tuner status:"
								<< QString::fromStdString(message);
							setStatus(QString::fromStdString(message));
							if (_input.lease() != nullptr && !_input.lease()->active())
							{
								// The capture ended; the tuner must be
								// released before it can be tuned again.
								recoverPlayback(QString::fromStdString(message));
							}
						},
						Qt::QueuedConnection);
				},
			.transportStream =
				[this, generation, inbox = std::make_shared<TransportStreamInbox>()](
					std::span<const std::byte> transportStream)
				{
					if (!inbox->append(transportStream))
					{
						return;
					}
					QMetaObject::invokeMethod(
						this,
						[this, generation, inbox]()
						{
							drainTransportInbox(inbox, generation);
						},
						Qt::QueuedConnection);
				}
		};
	}

	void stopPipeline()
	{
		qCInfo(playbackControllerLog)
			<< "Stopping current playback generation"
			<< _playbackGeneration;
		setVideoReady(false);
		stopBackends();
		_input.release();
		setActive(false);
		resetTimeshift();
		_serviceFilterActive = false;
		_currentService.reset();
		_currentChannelIdentity.clear();
		_videotext.configure({}, true);
		if (!_availableAudioStreams.isEmpty())
		{
			_availableAudioStreams.clear();
			publishAudioTracks();
		}
		if (!_availableSubtitleStreams.isEmpty())
		{
			_availableSubtitleStreams.clear();
			publishSubtitleTracks();
		}
		_selectedAudioPid = -1;
		_selectedSubtitleTrack = -1;
		_automaticAudioSelection = true;
		_automaticSubtitleSelection = true;
		_channelSubtitlePreference.reset();
		_liveSubtitleMetadataReady = false;
		publishAudioSelection();
		publish(
			[](PlaybackController& owner)
			{
				owner.updateSubtitleSelection(-1, true);
			});
	}

	void drainTransportInbox(
		const std::shared_ptr<TransportStreamInbox>& inbox,
		qulonglong generation)
	{
		std::size_t processedBytes = 0;
		while (generation == _playbackGeneration
			&& generation == _requestedGeneration.load(std::memory_order_acquire))
		{
			auto batch = inbox->take();
			if (batch.failed)
			{
				recoverPlayback(PlaybackController::tr(
					"The transport input buffer is full"));
				return;
			}
			if (batch.data.empty())
			{
				return;
			}
			if (_dropTransportData)
			{
				continue;
			}
			_lastTransportData.restart();
			processTransportStream(batch.data);
			processedBytes += batch.data.size();
			if (processedBytes >= 1024 * 1024)
			{
				QMetaObject::invokeMethod(this, [this, inbox, generation]()
				{
					drainTransportInbox(inbox, generation);
				}, Qt::QueuedConnection);
				return;
			}
		}
	}

	// The service's stream, already descrambled and reduced to the service's
	// PIDs by its ServiceStream.
	void processTransportStream(std::span<const std::byte> transportStream)
	{
		const auto completeTransportStream = transportStream;
		if (!_timeshiftEnabled || !_timeshiftSessionAvailable)
		{
			pushToBackend(transportStream);
			_videotext.process(completeTransportStream);
			return;
		}
		if (!_timeshiftBuffer.append(transportStream))
		{
			const auto wasDelayed = behindLive();
			qCWarning(playbackControllerLog).noquote()
				<< "Timeshift cache stopped:"
				<< _timeshiftBuffer.error();
			resetTimeshift();
			if (_currentService.has_value() && wasDelayed)
			{
				if (!startBackend(*_currentService, _playbackGeneration))
				{
					return;
				}
			}
			pushToBackend(transportStream);
			_videotext.process(completeTransportStream);
			return;
		}
		if (!behindLive())
		{
			if (activeBackend().inputCapacity() >= transportStream.size())
			{
				pushToBackend(transportStream);
				_timeshiftReadOffset = _timeshiftBuffer.endOffset();
			}
			else
			{
				_position = TimeshiftPosition::Behind;
				_timeshiftPlaybackStartMilliseconds = _timeshiftBuffer.range().liveMilliseconds;
				_timeshiftPlaybackClock.restart();
			}
		}
		_videotext.process(completeTransportStream);
	}

	void startTimeshift(const PlaybackServiceSelection& service)
	{
		resetTimeshift();
		if (!_timeshiftEnabled)
		{
			return;
		}
		_timeshiftSessionAvailable = _timeshiftBuffer.reset(
			_timeshiftConfiguration,
			service.pcrPid,
			service.videoPid,
			service.pmtPid,
			videoCodecForStreamType(service.videoStreamType));
		if (!_timeshiftSessionAvailable)
		{
			qCWarning(playbackControllerLog).noquote()
				<< "Unable to start timeshift:"
				<< _timeshiftBuffer.error();
		}
		publishTimeshift();
	}

	void resetTimeshift()
	{
		// The cache is about to be discarded. A pending save keeps the part
		// it still needs and continues in the background, so a channel
		// change does not wait for the save to be written.
		if (_timeshiftSave && !_timeshiftSave->detachFrom(_timeshiftBuffer))
		{
			advanceTimeshiftSave(true);
		}
		_source = PlaybackSource::Live;
		_position = TimeshiftPosition::Live;
		_nativeFileDurationMilliseconds = 0;
		_timeshiftPausedPosition = 0;
		_timeshiftPreviewOnly = false;
		_timeshiftSessionAvailable = false;
		_timeshiftReadOffset = 0;
		_timeshiftPlaybackStartMilliseconds = 0;
		_timeshiftBuffer.clear();
		publishTimeshift();
	}

	void feedTimeshift()
	{
		// A held (paused) backend receives no input; a still picture after a
		// seek is fed until its frame is shown.
		if (!behindLive()
			|| nativeFile()
			|| (paused() && !_timeshiftPreviewOnly)
			|| (_timeshiftPreviewOnly && _videoReady))
		{
			return;
		}
		const auto currentRange = _timeshiftBuffer.range();
		if (!currentRange.available)
		{
			return;
		}
		if (_timeshiftReadOffset < _timeshiftBuffer.startOffset())
		{
			// Restart at a retained access point after cache eviction. Reading with
			// a stale cursor silently clamps the data but would advance the old offset.
			// A file's index window moved by a failed seek restarts where it was.
			seekTimeshift(_timeshiftBuffer.fileBacked()
				? timeshiftPosition(currentRange)
				: currentRange.earliestMilliseconds);
			return;
		}
		const auto position = std::min<std::int64_t>(
			currentRange.liveMilliseconds,
			_timeshiftPlaybackStartMilliseconds
				+ _timeshiftPlaybackClock.elapsed());
		// Feed ahead of the position in stream time (PCR). A stream's
		// presentation timestamps can run seconds ahead of its PCR, so the
		// lead covers that and a decoder's start; the backend's input
		// capacity bounds it.
		constexpr std::int64_t FeedAheadMilliseconds = 4000;
		const auto feedThrough = std::min(
			currentRange.liveMilliseconds,
			position + FeedAheadMilliseconds);
		const auto targetOffset = feedThrough >= currentRange.liveMilliseconds
			? _timeshiftBuffer.endOffset() : _timeshiftBuffer.offsetForTime(feedThrough);
		for (int batch = 0;
			batch < 8 && _timeshiftReadOffset < targetOffset;
			++batch)
		{
			const auto capacity = activeBackend().inputCapacity();
			if (capacity == 0)
			{
				break;
			}
			// Deliver whole transport packets, as live tuner input does, so
			// backends never receive a packet split across two pushes.
			constexpr std::size_t PacketSize = 188;
			const auto readSize = std::min<std::size_t>(512U * 1024U, capacity)
				/ PacketSize * PacketSize;
			if (readSize == 0)
			{
				break;
			}
			const auto data = _timeshiftBuffer.read(
				_timeshiftReadOffset,
				targetOffset,
				readSize);
			if (data.empty())
			{
				break;
			}
			pushToBackend(data);
			_timeshiftReadOffset += data.size();
		}
		if (!paused()
			&& position >= currentRange.liveMilliseconds - 250
			&& _timeshiftReadOffset >= _timeshiftBuffer.endOffset())
		{
			if (!mediaFile())
			{
				_position = TimeshiftPosition::Live;
			}
			else if (_timeshiftBuffer.indexingComplete()
				&& position >= currentRange.liveMilliseconds)
			{
				// The backend plays out what it has queued. Play then
				// starts the file again from the beginning.
				_position = TimeshiftPosition::Ended;
				_timeshiftPausedPosition = currentRange.liveMilliseconds;
				qCInfo(playbackControllerLog) << "Reached the end of the file";
			}
		}
	}

	[[nodiscard]] qint64 timeshiftPosition(const TimeshiftRange& range) const
	{
		if (!range.available)
		{
			return 0;
		}
		if (paused())
		{
			return std::clamp<qint64>(
				_timeshiftPausedPosition,
				range.earliestMilliseconds,
				range.liveMilliseconds);
		}
		if (nativeFile())
		{
			// Until the backend presents media, stay at the start position.
			return std::clamp<qint64>(
				activeBackend().mediaPositionMilliseconds().value_or(
					_timeshiftPlaybackStartMilliseconds),
				range.earliestMilliseconds,
				range.liveMilliseconds);
		}
		if (!behindLive())
		{
			return range.liveMilliseconds;
		}
		return std::min<std::int64_t>(
			range.liveMilliseconds,
			_timeshiftPlaybackStartMilliseconds
				+ _timeshiftPlaybackClock.elapsed());
	}

	[[nodiscard]] TimeshiftRange sourceRange() const
	{
		if (nativeFile())
		{
			return {
				.earliestMilliseconds = 0,
				.liveMilliseconds = _nativeFileDurationMilliseconds,
				.retainedBytes = 0,
				.available = _nativeFileDurationMilliseconds > 0
			};
		}
		return _timeshiftBuffer.range();
	}

	[[nodiscard]] bool mediaFile() const
	{
		return _source != PlaybackSource::Live;
	}

	[[nodiscard]] bool nativeFile() const
	{
		return _source == PlaybackSource::NativeFile;
	}

	[[nodiscard]] bool behindLive() const
	{
		return _position != TimeshiftPosition::Live;
	}

	[[nodiscard]] bool paused() const
	{
		return _position == TimeshiftPosition::Paused || _position == TimeshiftPosition::Ended;
	}

	[[nodiscard]] bool ended() const
	{
		return _position == TimeshiftPosition::Ended;
	}

	// A seek plays from the cache: behind live, still paused when paused,
	// and no longer at the end of a file.
	void leaveLiveEdge()
	{
		_position = paused() ? TimeshiftPosition::Paused : TimeshiftPosition::Behind;
	}

	[[nodiscard]] bool seekableSource() const
	{
		return _timeshiftEnabled || mediaFile();
	}

	void indexMediaFile()
	{
		if (!mediaFile() || nativeFile() || _timeshiftBuffer.indexingComplete())
		{
			return;
		}
		// Index in small steps within a time budget, so slow storage does not
		// hold up feeding the backend.
		QElapsedTimer budget;
		budget.start();
		auto indexed = true;
		while (indexed && !_timeshiftBuffer.indexingComplete()
			&& budget.elapsed() < MediaIndexBudgetMilliseconds)
		{
			indexed = _timeshiftBuffer.indexFile(MediaIndexChunkBytes);
		}
		if (!indexed)
		{
			qCWarning(playbackControllerLog).noquote()
				<< "Unable to index the file:" << _timeshiftBuffer.error();
			setStatus(PlaybackController::tr("Unable to read the file: %1")
				.arg(_timeshiftBuffer.error()));
			_source = PlaybackSource::Live;
			stopPipeline();
		}
	}

	void startNativeFile(const QString& path, QStringList audioPreferenceOrder)
	{
		const auto fileName = QFileInfo {path}.fileName();
		const auto information = probeMediaFile(path);
		if (!information.valid)
		{
			setStatus(PlaybackController::tr("Unable to play %1: %2")
				.arg(fileName, information.error));
			return;
		}
		qCInfo(playbackControllerLog).noquote()
			<< "Playing file" << path << "natively, duration"
			<< information.durationMilliseconds << "ms,"
			<< information.audioStreams.size() << "audio streams";
		QVector<ChannelStream> streams;
		for (const auto& audio : information.audioStreams)
		{
			auto description = audio.title.isEmpty()
				? audio.codec.toUpper()
				: QStringLiteral("%1 (%2)").arg(audio.title, audio.codec.toUpper());
			streams.push_back(ChannelStream {
				.pid = audio.ordinal,
				.streamType = 0,
				.kind = QStringLiteral("audio"),
				.description = description,
				.language = audio.language
			});
		}
		_currentChannelIdentity.clear();
		_audioPreferenceOrder = std::move(audioPreferenceOrder);
		_channelAudioOverride.clear();
		_automaticAudioSelection = true;
		setAvailableAudioStreams(streams, false);
		_currentService.reset();
		_channelSubtitlePreference.reset();
		_automaticSubtitleSelection = true;
		_selectedSubtitleTrack = -1;
		setAvailableSubtitleStreams({});
		_videotext.configure({}, true);
		const auto *audioStream = selectAudioStream(
			_availableAudioStreams,
			_audioPreferenceOrder,
			_channelAudioOverride);
		_selectedAudioPid = audioStream != nullptr ? audioStream->pid : -1;
		publishAudioSelection();
		PlaybackServiceSelection service {
			.audioPid = _selectedAudioPid,
			.expectsVideo = information.hasVideo,
			.startAlignment = PlaybackStartAlignment::Immediate,
			.liveInput = false,
			.storedInputAhead = true,
			.filePath = path.toStdString(),
			.expectsAudio = !information.audioStreams.isEmpty()
		};
		for (const auto& stream : _availableAudioStreams)
		{
			service.audioPids.push_back(stream.pid);
		}
		resetTimeshift();
		_currentService = service;
		_source = PlaybackSource::NativeFile;
		_nativeFileDurationMilliseconds = information.durationMilliseconds;
		setActive(true);
		if (!seekNativeFile(0, false))
		{
			setActive(false);
			resetTimeshift();
			_currentService.reset();
			return;
		}
		setStatus(PlaybackController::tr("Playing %1").arg(fileName));
	}

public:
	void startMediaFile(
		qulonglong generation,
		QString path,
		QStringList audioPreferenceOrder,
		QString subtitleDefaultMode)
	{
		if (generation != _playbackGeneration
			|| generation != _requestedGeneration.load(std::memory_order_acquire))
		{
			return;
		}
		const auto fileName = QFileInfo {path}.fileName();
		if (!isTransportStreamFile(path))
		{
			startNativeFile(path, std::move(audioPreferenceOrder));
			return;
		}
		QFile file {path};
		if (!file.open(QIODevice::ReadOnly))
		{
			setStatus(PlaybackController::tr("Unable to open %1: %2")
				.arg(fileName, file.errorString()));
			return;
		}
		// Programme tables repeat at least every half second. Once a video
		// programme is found, keep reading long enough to see every PMT, so
		// the choice does not depend on which table happens to come first.
		constexpr qint64 InspectionChunkBytes = 1024 * 1024;
		constexpr qint64 MaximumInspectionBytes = 16 * 1024 * 1024;
		constexpr qint64 ProgrammeTablePeriodBytes = 4 * 1024 * 1024;
		opentv::TsStreamInspector inspector;
		std::optional<opentv::ProgramInformation> program;
		std::optional<qint64> videoFoundAt;
		for (qint64 inspected = 0; inspected < MaximumInspectionBytes
			&& (!videoFoundAt
				|| inspected < *videoFoundAt + ProgrammeTablePeriodBytes);)
		{
			const auto chunk = file.read(InspectionChunkBytes);
			if (chunk.isEmpty())
			{
				break;
			}
			inspected += chunk.size();
			inspector.append(std::span {
				reinterpret_cast<const std::byte *>(chunk.constData()),
				static_cast<std::size_t>(chunk.size())});
			const auto result = inspector.result();
			const auto *selected = opentv::selectPlayableProgram(result);
			if (selected == nullptr)
			{
				continue;
			}
			program = *selected;
			if (!videoFoundAt && std::ranges::any_of(program->streams,
				[](const auto& stream)
				{
					return stream.kind == opentv::ElementaryStreamKind::Video;
				}))
			{
				videoFoundAt = inspected;
			}
		}
		file.close();
		if (!program.has_value())
		{
			setStatus(PlaybackController::tr(
				"%1 contains no playable MPEG transport stream programme")
					.arg(fileName));
			return;
		}
		const auto streams = channelStreams(*program);
		const auto videoStream = std::ranges::find(
			program->streams,
			opentv::ElementaryStreamKind::Video,
			&opentv::ElementaryStreamInformation::kind);
		const auto hasVideo = videoStream != program->streams.end();
		qCInfo(playbackControllerLog).noquote()
			<< "Playing file" << path << "programme" << program->programNumber
			<< "with" << streams.size() << "streams";

		_currentChannelIdentity.clear();
		_audioPreferenceOrder = std::move(audioPreferenceOrder);
		_channelAudioOverride.clear();
		_automaticAudioSelection = true;
		setAvailableAudioStreams(streams, false);
		_currentService.reset();
		_subtitleDefaultMode = std::move(subtitleDefaultMode);
		_channelSubtitlePreference.reset();
		_automaticSubtitleSelection = true;
		_liveSubtitleMetadataReady = true;
		_selectedSubtitleTrack = -1;
		setAvailableSubtitleStreams(streams);
		_videotext.configure({}, true);
		resolveSubtitleSelection(false);
		const auto *audioStream = selectAudioStream(
			_availableAudioStreams,
			_audioPreferenceOrder,
			_channelAudioOverride);
		_selectedAudioPid = audioStream != nullptr ? audioStream->pid : -1;
		publishAudioSelection();
		PlaybackServiceSelection service {
			.serviceId = program->programNumber,
			.pmtPid = program->pmtPid,
			.pcrPid = program->pcrPid,
			.videoPid = hasVideo ? videoStream->pid : -1,
			.videoStreamType = hasVideo ? videoStream->streamType : 0,
			.audioPid = _selectedAudioPid,
			.subtitleStream = _selectedSubtitleTrack >= 0
				? std::optional<PlaybackSubtitleSelection> {subtitleSelection(
					_availableSubtitleStreams[_selectedSubtitleTrack])}
				: std::nullopt,
			.audioPids = {},
			.streamPids = {},
			.subtitleStreams = {},
			.expectsVideo = hasVideo,
			.startAlignment = PlaybackStartAlignment::Immediate,
			.liveInput = false
		};
		for (const auto& stream : _availableAudioStreams)
		{
			service.audioPids.push_back(stream.pid);
		}
		for (const auto& stream : streams)
		{
			service.streamPids.push_back(stream.pid);
		}
		for (const auto& stream : _availableSubtitleStreams)
		{
			service.subtitleStreams.push_back(subtitleSelection(stream));
		}
		resetTimeshift();
		_currentService = service;
		_source = PlaybackSource::TransportStreamFile;
		_timeshiftSessionAvailable = _timeshiftBuffer.openFile(
			path, service.pcrPid, service.videoPid, service.pmtPid,
			videoCodecForStreamType(service.videoStreamType));
		// Index enough for the first seek point; the rest follows in the
		// background while playing.
		while (_timeshiftSessionAvailable
			&& !_timeshiftBuffer.range().available
			&& !_timeshiftBuffer.indexingComplete())
		{
			_timeshiftSessionAvailable = _timeshiftBuffer.indexFile(
				MediaIndexChunkBytes);
		}
		if (!_timeshiftSessionAvailable || !_timeshiftBuffer.range().available)
		{
			const auto error = _timeshiftBuffer.error();
			resetTimeshift();
			_currentService.reset();
			setStatus(error.isEmpty()
				? PlaybackController::tr("%1 contains no timing information")
					.arg(fileName)
				: error);
			return;
		}
		setActive(true);
		if (!seekTimeshift(_timeshiftBuffer.range().earliestMilliseconds))
		{
			setActive(false);
			resetTimeshift();
			_currentService.reset();
			return;
		}
		setStatus(PlaybackController::tr("Playing %1").arg(fileName));
	}

private:
	void publishTimeshift()
	{
		const auto currentRange = sourceRange();
		publish(
			[generation = _playbackGeneration,
			 available = seekableSource() && currentRange.available,
			 earliestMilliseconds = currentRange.earliestMilliseconds,
			 liveMilliseconds = currentRange.liveMilliseconds,
			 position = timeshiftPosition(currentRange),
			 atLiveEdge = !behindLive() && !mediaFile(),
			 paused = paused(),
			 mediaFile = mediaFile(),
			 retainedBytes = currentRange.retainedBytes](
				PlaybackController& owner)
			{
				// An update queued by the previous session, for example the
				// file that was just left, would otherwise switch file mode
				// back for a moment.
				if (generation != owner._playbackGeneration)
				{
					return;
				}
				owner.updateTimeshift(
					available,
					earliestMilliseconds,
					liveMilliseconds,
					position,
					atLiveEdge,
					paused,
					mediaFile,
					retainedBytes);
			});
	}

	void stopBackends()
	{
		++_backendRevision;
		for (auto *backend : backends())
		{
			backend->stop();
		}
	}

	void refreshPlaybackDiagnostics()
	{
		const auto diagnostics = activeBackend().diagnostics();
		if (_active)
		{
			qCDebug(playbackControllerLog)
				<< "Viewer" << _ownerId << "playback" << _playbackGeneration << "frames decoded"
				<< diagnostics.decodedFrames << "rendered" << diagnostics.renderedFrames
				<< "audio frames" << diagnostics.decodedAudioFrames
				<< "audio jumps" << diagnostics.audioTimestampJumps
				<< "gaps" << diagnostics.audioGapBuffers;
		}
		auto updated = playbackDiagnosticsReport({
			.backend = diagnostics,
			.windowSystem = activeQtWindowSystem(),
			.decoderPreference = _hardwareDecoderPreference,
			.resources = _resourceMonitor.sample(),
			.audioPid = _selectedAudioPid,
			.audioLabel = currentAudioLabel(),
			.timeshiftEnabled = _timeshiftEnabled,
			.timeshiftSessionAvailable = _timeshiftSessionAvailable,
			.timeshiftRange = _timeshiftBuffer.range(),
			.behindLive = behindLive(),
			.timeshiftStorageMode = _timeshiftConfiguration.storageMode
		});
		if (_playbackDiagnostics == updated)
		{
			return;
		}
		_playbackDiagnostics = std::move(updated);
		publish(
			[diagnostics = _playbackDiagnostics](PlaybackController& owner) mutable
			{
				owner.updatePlaybackDiagnostics(std::move(diagnostics));
			});
	}

	void setStatus(QString status)
	{
		if (_status == status)
		{
			return;
		}
		_status = std::move(status);
		publish(
			[status = _status](PlaybackController& owner) mutable
			{
				owner.updateStatus(std::move(status));
			});
	}

	void setActive(bool active)
	{
		if (_active == active)
		{
			return;
		}
		_active = active;
		publish(
			[active](PlaybackController& owner)
			{
				owner.updateActive(active);
			});
	}

	void setVideoReady(bool videoReady)
	{
		if (_videoReady == videoReady)
		{
			return;
		}
		_videoReady = videoReady;
		if (videoReady && _channelStarted.isValid())
		{
			qCInfo(playbackControllerLog).noquote()
				<< "Picture of" << _currentChannelIdentity << "after" << _channelStarted.elapsed() << "ms";
			_channelStarted.invalidate();
		}
		publish(
			[videoReady](PlaybackController& owner)
			{
				owner.updateVideoReady(videoReady);
			});
	}

	void setVideoAspectRatio(qreal videoAspectRatio)
	{
		if (videoAspectRatio <= 0.0
			|| qFuzzyCompare(_videoAspectRatio, videoAspectRatio))
		{
			return;
		}
		_videoAspectRatio = videoAspectRatio;
		publish(
			[videoAspectRatio](PlaybackController& owner)
			{
				owner.updateVideoAspectRatio(videoAspectRatio);
			});
	}

	[[nodiscard]] std::array<PlaybackBackend *, 2> backends()
	{
		return {
			&_gstreamerBackend,
			&_ffmpegBackend
		};
	}

	// Delivers backend input. With OPENTV_CAPTURE_TS=<path prefix>, every
	// backend session's exact input is also written to
	// <prefix>-<service>-<session>.ts for offline analysis of playback issues.
	void pushToBackend(std::span<const std::byte> transportStream)
	{
		if (_captureFile.isOpen())
		{
			_captureFile.write(
				reinterpret_cast<const char *>(transportStream.data()),
				static_cast<qint64>(transportStream.size()));
			_captureTimes.write(QStringLiteral("%1 %2\n")
				.arg(_captureClock.nsecsElapsed() / 1000)
				.arg(transportStream.size()).toLatin1());
		}
		activeBackend().push(transportStream);
	}

	void openBackendCapture(const PlaybackServiceSelection& service)
	{
		_captureFile.close();
		_captureTimes.close();
		const auto prefix = qEnvironmentVariable("OPENTV_CAPTURE_TS");
		if (prefix.isEmpty())
		{
			return;
		}
		_captureFile.setFileName(QStringLiteral("%1-%2-%3.ts")
			.arg(prefix)
			.arg(service.serviceId)
			.arg(++_captureSession));
		_captureTimes.setFileName(_captureFile.fileName() + QStringLiteral(".times"));
		_captureClock.start();
		if (_captureFile.open(QIODevice::WriteOnly | QIODevice::Truncate)
			&& _captureTimes.open(QIODevice::WriteOnly | QIODevice::Truncate))
		{
			qCInfo(playbackControllerLog).noquote()
				<< "Capturing backend input to" << _captureFile.fileName();
		}
		else
		{
			qCWarning(playbackControllerLog).noquote()
				<< "Unable to capture backend input to" << _captureFile.fileName();
		}
	}

	[[nodiscard]] PlaybackBackend& activeBackend()
	{
		return _backendName == QStringLiteral("ffmpeg")
			? static_cast<PlaybackBackend&>(_ffmpegBackend)
			: static_cast<PlaybackBackend&>(_gstreamerBackend);
	}

	[[nodiscard]] const PlaybackBackend& activeBackend() const
	{
		return _backendName == QStringLiteral("ffmpeg")
			? static_cast<const PlaybackBackend&>(_ffmpegBackend)
			: static_cast<const PlaybackBackend&>(_gstreamerBackend);
	}

	void configureBackends()
	{
		const auto volume = static_cast<double>(_volume) / 100.0;
		for (auto *backend : backends())
		{
			backend->setHardwareDecoderPreference(
				_hardwareDecoderPreference);
		}
		activeBackend().setVolume(volume);
	}

	PlaybackController& _owner;
	QTimer *_diagnosticsTimer {};
	QTimer *_timeshiftTimer {};
	TunerPool *_tunerPool {};
	RecordingManager& _recordingManager;
	int _ownerId {};
	// The live PMT last passed to the GUI thread.
	std::optional<opentv::ProgramInformation> _publishedLiveProgram;
	// The live PIDs a stream channel last restarted for.
	QString _streamRestartSignature;
	// The last live channel request, to restart it after a failure.
	std::optional<PlaybackChannelRequest> _liveRequest;
	LiveRecoveryPolicy _liveRecovery;
	QElapsedTimer _lastTransportData;
	// Since the channel started, until its first picture.
	QElapsedTimer _channelStarted;
	// Set by an injected fault: tuner data is discarded.
	bool _dropTransportData {};
	static constexpr qint64 LiveInputTimeoutMilliseconds = 5000;
	GStreamerPlaybackBackend _gstreamerBackend;
	FFmpegPlaybackBackend _ffmpegBackend;
	// The live service's tuner or network stream.
	LiveInput _input;
	PlaybackResourceMonitor _resourceMonitor;
	TimeshiftBuffer _timeshiftBuffer;
	QFile _captureFile;
	QFile _captureTimes;
	QElapsedTimer _captureClock;
	int _captureSession {};
	// False when the service's PIDs are unknown and the tuner delivers the
	// complete transponder, which timeshift and recordings then store.
	bool _serviceFilterActive {};
	TimeshiftBufferConfiguration _timeshiftConfiguration;
	QElapsedTimer _timeshiftPlaybackClock;
	QVariantMap _playbackDiagnostics;
	QString _status {PlaybackController::tr("Ready")};
	QString _backendName {QStringLiteral("ffmpeg")};
	QStringList _audioPreferenceOrder;
	QString _channelAudioOverride;
	QString _subtitleDefaultMode {QStringLiteral("off")};
	std::optional<SubtitlePreference> _channelSubtitlePreference;
	HardwareDecoderPreference _hardwareDecoderPreference;
	bool _timeshiftEnabled {true};
	// Whether the backend's current session only shows a still picture.
	bool _timeshiftPreviewOnly {};
	bool _timeshiftSessionAvailable {};
	QString _currentChannelIdentity;
	QVector<ChannelStream> _availableAudioStreams;
	QVector<ChannelStream> _availableSubtitleStreams;
	VideotextSession _videotext {[this](VideotextSession::Update update)
		{
			publish([update = std::move(update)](PlaybackController& owner) mutable
				{
					owner.updateVideotext(std::move(update.image), update.page,
						update.available, std::move(update.links));
				});
		}};
	std::optional<PlaybackServiceSelection> _currentService;
	static constexpr std::size_t MediaIndexChunkBytes = 4U * 1024U * 1024U;
	static constexpr qint64 MediaIndexBudgetMilliseconds = 25;
	// What plays, and where playback is relative to its live edge or end.
	PlaybackSource _source {PlaybackSource::Live};
	TimeshiftPosition _position {TimeshiftPosition::Live};
	qint64 _nativeFileDurationMilliseconds {};
	std::unique_ptr<TimeshiftSave> _timeshiftSave;
	quint64 _timeshiftSaveId {};
	std::atomic<qulonglong> _requestedGeneration {};
	qulonglong _playbackGeneration {};
	qulonglong _backendRevision {};
	int _selectedAudioPid {-1};
	int _selectedSubtitleTrack {-1};
	bool _automaticAudioSelection {true};
	bool _automaticSubtitleSelection {true};
	bool _liveSubtitleMetadataReady {};
	bool _active {};
	bool _videoReady {};
	qreal _videoAspectRatio {16.0 / 9.0};
	int _volume {70};
	std::uint64_t _timeshiftReadOffset {};
	qint64 _timeshiftPlaybackStartMilliseconds {};
	qint64 _timeshiftPausedPosition {};
};

PlaybackController::PlaybackController(
	AppController& appController,
	ViewerSession& session,
	TunerPool& tunerPool,
	NetworkStreamPool& networkStreams,
	RecordingManager& recordingManager,
	QObject *parent)
	: QObject(parent),
	  _appController(appController),
	  _session(session),
	  _playbackThread(std::make_unique<QThread>()),
	  _recordingManager(recordingManager),
	  _impl(std::make_unique<Impl>(*this, appController, tunerPool, networkStreams, recordingManager,
		  session.viewerId()))
{
	_status = _impl->status();
	_active = _impl->active();
	_videoReady = _impl->videoReady();
	_videoAspectRatio = _impl->videoAspectRatio();
	_volume = _impl->volume();
	_audioTracks = _impl->audioTracks();
	_selectedAudioPid = _impl->selectedAudioPid();
	_automaticAudioSelection = _impl->automaticAudioSelection();
	_automaticAudioLabel = _impl->automaticAudioLabel();
	_currentAudioLabel = _impl->currentAudioLabel();
	_subtitleTracks = _impl->subtitleTracks();
	_automaticSubtitleSelection =
		_impl->automaticSubtitleSelection();
	_playbackDiagnostics = _impl->playbackDiagnostics();
	_playbackBackend = _appController.playbackBackend();
	_hardwareDecoderPreference =
		_appController.hardwareDecoderPreference();

	connect(
		&_session,
		&ViewerSession::activeChannelChanged,
		this,
		[this]()
		{
			if (_requestedChannelIdentity
				!= _session.activeChannelIdentity())
			{
				requestPlayback();
			}
		});
	connect(
		&_session,
		&ViewerSession::activeChannelReselected,
		this,
		[this]()
		{
			// Selecting the channel again returns to it from a file, or
			// starts it after playback was stopped.
			if (_mediaFileMode || _requestedChannelIdentity.isEmpty())
			{
				requestPlayback();
			}
		});
	connect(
		&_appController,
		&AppController::subtitleStyleChanged,
		this,
		[this]()
		{
			if (_videoOutput != nullptr)
			{
				_videoOutput->setSubtitleStyle(subtitleStyle(_appController));
			}
		});
	connect(
		&_appController,
		&AppController::playbackConfigurationChanged,
		this,
		[this]()
		{
			const auto backendName = _appController.playbackBackend();
			const auto hardwareDecoderPreference =
				_appController.hardwareDecoderPreference();
			const auto timeshiftEnabled = _appController.timeshiftEnabled();
			auto updatedTimeshiftConfiguration =
				timeshiftConfiguration(_appController);
			const auto playbackConfigurationChanged =
				_playbackBackend != backendName
				|| _hardwareDecoderPreference
					!= hardwareDecoderPreference;
			_playbackBackend = backendName;
			_hardwareDecoderPreference = hardwareDecoderPreference;
			QMetaObject::invokeMethod(
				_impl.get(),
				[implementation = _impl.get(),
				 backendName,
				 hardwareDecoderPreference,
				 timeshiftEnabled,
				 updatedTimeshiftConfiguration = std::move(
					updatedTimeshiftConfiguration)]() mutable
				{
					implementation->applySettings(
						backendName,
						hardwareDecoderPreference,
						timeshiftEnabled,
						std::move(updatedTimeshiftConfiguration));
				},
				Qt::QueuedConnection);
			updateVideoRenderer();
			// The worker restarts file playback itself, keeping the file.
			if (playbackConfigurationChanged
				&& !_mediaFileMode
				&& !_requestedChannelIdentity.isEmpty())
			{
				requestPlayback();
			}
		});
	connect(
		&_appController,
		&AppController::audioPreferencesChanged,
		this,
		[this]()
		{
			const auto audioPreferenceOrder =
				_appController.audioPreferenceOrder();
			const auto channelAudioOverride =
				_appController.channelAudioOverride(
					_requestedChannelIdentity);
			QMetaObject::invokeMethod(
				_impl.get(),
				[implementation = _impl.get(),
				 audioPreferenceOrder,
				 channelAudioOverride]() mutable
				{
					implementation->setAudioPreferences(
						std::move(audioPreferenceOrder),
						std::move(channelAudioOverride));
					implementation->refreshAudioSelection();
				},
				Qt::QueuedConnection);
		});
	connect(
		&_appController,
		&AppController::subtitleSelectionSettingsChanged,
		this,
		[this]()
		{
			const auto subtitleDefaultMode =
				_appController.subtitleDefaultMode();
			const auto channelSubtitlePreference =
				_appController.channelSubtitlePreference(
					_requestedChannelIdentity);
			QMetaObject::invokeMethod(
				_impl.get(),
				[implementation = _impl.get(),
				 subtitleDefaultMode,
				 channelSubtitlePreference]() mutable
				{
					implementation->setSubtitleSelectionSettings(
						std::move(subtitleDefaultMode),
						std::move(channelSubtitlePreference));
				},
				Qt::QueuedConnection);
		});
	connect(
		&_appController,
		&AppController::videotextSettingsChanged,
		this,
		[this]()
		{
			const auto opacity = _appController.videotextOpacity();
			QMetaObject::invokeMethod(
				_impl.get(),
				[implementation = _impl.get(), opacity]()
				{
					implementation->setVideotextBackgroundOpacity(opacity);
				},
				Qt::QueuedConnection);
		});
	connect(
		&_appController,
		&AppController::conditionalAccessSettingsChanged,
		this,
		[this]()
		{
			// Files are not descrambled; only live playback restarts.
			if (!_mediaFileMode && !_requestedChannelIdentity.isEmpty())
			{
				requestPlayback();
			}
		});
	connect(
		&_appController,
		&AppController::playbackStopRequested,
		this,
		[this]()
		{
			// The channel search waits until every window has released its
			// tuner; each request is answered exactly once.
			++_channelScanStopsPending;
			stop();
		});

	connect(&_recordingManager, &RecordingManager::recordingsChanged,
		this, &PlaybackController::refreshRecording);
	connect(&_recordingManager, &RecordingManager::notice, this,
		[this](int viewerId, const QString& message)
		{
			if (viewerId == _session.viewerId())
			{
				emit notice(message);
			}
		});

	_impl->moveToThread(_playbackThread.get());
	_playbackThread->setObjectName(QStringLiteral("PlaybackWorker"));
	_playbackThread->start();
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get()]()
		{
			implementation->initialize();
		},
		Qt::QueuedConnection);
}

PlaybackController::~PlaybackController()
{
	shutdown();
}

void PlaybackController::shutdown()
{
	++*_timeshiftSeekRevision;
	if (_videoOutput)
	{
		_videoOutput->cancelSeekPreview();
	}
	if (_playbackThread != nullptr && _playbackThread->isRunning())
	{
		auto *guiThread = thread();
		QMetaObject::invokeMethod(
			_impl.get(),
			[implementation = _impl.get(), guiThread]()
			{
				implementation->shutdown();
				implementation->moveToThread(guiThread);
			},
			Qt::BlockingQueuedConnection);
		_playbackThread->quit();
		_playbackThread->wait();
		// Deliver results published during shutdown, such as a finished
		// recording whose metadata file is still to be written.
		QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
	}
	// A window closed while a channel search waited for it.
	reportChannelScanStops();
}

QString PlaybackController::initializeMultimedia()
{
	return QString::fromStdString(
		GStreamerPlaybackBackend::initializeQtQuickVideo());
}

int PlaybackController::viewerId() const
{
	return _session.viewerId();
}

QString PlaybackController::status() const
{
	return _status;
}

bool PlaybackController::active() const
{
	return _active;
}

bool PlaybackController::videoReady() const
{
	return _videoReady;
}

qreal PlaybackController::videoAspectRatio() const
{
	return _videoAspectRatio;
}

int PlaybackController::volume() const
{
	return _volume;
}

QVariantList PlaybackController::audioTracks() const
{
	return _audioTracks;
}

int PlaybackController::selectedAudioPid() const
{
	return _selectedAudioPid;
}

bool PlaybackController::automaticAudioSelection() const
{
	return _automaticAudioSelection;
}

QString PlaybackController::automaticAudioLabel() const
{
	return _automaticAudioLabel;
}

QString PlaybackController::currentAudioLabel() const
{
	return _currentAudioLabel;
}

QVariantList PlaybackController::subtitleTracks() const
{
	return _subtitleTracks;
}

int PlaybackController::selectedSubtitleTrack() const
{
	return _selectedSubtitleTrack;
}

bool PlaybackController::automaticSubtitleSelection() const
{
	return _automaticSubtitleSelection;
}

bool PlaybackController::videotextAvailable() const
{
	return _videotextAvailable;
}

int PlaybackController::videotextPage() const
{
	return _videotextPage;
}

bool PlaybackController::videotextPageReady() const
{
	return _videotextPageReady;
}

QVariantList PlaybackController::videotextLinks() const
{
	return _videotextLinks;
}

int PlaybackController::videotextImageRevision() const
{
	return _videotextImageRevision;
}

QVariantMap PlaybackController::playbackDiagnostics() const
{
	return _playbackDiagnostics;
}

bool PlaybackController::timeshiftAvailable() const
{
	return _timeshiftAvailable;
}

qint64 PlaybackController::timeshiftEarliestMilliseconds() const
{
	return _timeshiftEarliestMilliseconds;
}

qint64 PlaybackController::timeshiftLiveMilliseconds() const
{
	return _timeshiftLiveMilliseconds;
}

qint64 PlaybackController::timeshiftPositionMilliseconds() const
{
	return _timeshiftPositionMilliseconds;
}

bool PlaybackController::timeshiftPaused() const
{
	return _timeshiftPaused;
}

bool PlaybackController::timeshiftAtLiveEdge() const
{
	return _timeshiftAtLiveEdge;
}

qulonglong PlaybackController::timeshiftRetainedBytes() const
{
	return _timeshiftRetainedBytes;
}

void PlaybackController::setVolume(int volume)
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), volume]()
		{
			implementation->setVolume(volume);
		},
		Qt::QueuedConnection);
}

void PlaybackController::setVideoOutput(PlaybackVideoOutput *videoOutput)
{
	if (_videoOutput != nullptr)
	{
		_videoOutput->cancelSeekPreview();
		disconnect(_videoOutput, nullptr, this, nullptr);
	}
	_videoOutput = videoOutput;
	if (_videoOutput != nullptr)
	{
		_videoOutput->setSubtitleStyle(subtitleStyle(_appController));
		_videoOutput->setVideoAspectRatio(_videoAspectRatio);
		connect(
			_videoOutput,
			&PlaybackVideoOutput::surfaceChanged,
			this,
			&PlaybackController::synchronizeVideoOutput);
		connect(_videoOutput, &PlaybackVideoOutput::toneMappingChanged,
			this, &PlaybackController::synchronizeVideoOutput);
	}
	synchronizeVideoOutput();
}

void PlaybackController::setVideotextImageProvider(
	VideotextImageProvider *provider)
{
	_videotextImageProvider = provider;
}

void PlaybackController::playActiveChannel()
{
	requestPlayback();
}

void PlaybackController::stop()
{
	clearMediaFile();
	++*_timeshiftSeekRevision;
	if (_videoOutput)
	{
		_videoOutput->cancelSeekPreview();
	}
	_requestedChannelIdentity.clear();
	refreshRecording();
	const auto generation = ++_playbackGeneration;
	_impl->requestGeneration(generation);
	updateVideoReady(false);
	updateActive(false);
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(),
		 generation,
		 owner = QPointer<PlaybackController> {this}]()
		{
			implementation->stop(generation);
			if (owner != nullptr)
			{
				QMetaObject::invokeMethod(
					owner,
					[owner, generation]()
					{
						if (owner != nullptr)
						{
							owner->finishStop(generation);
						}
					},
					Qt::QueuedConnection);
			}
		},
		Qt::QueuedConnection);
}

void PlaybackController::finishStop(qulonglong generation)
{
	// The worker has released the tuner, even when a newer request
	// superseded this stop.
	reportChannelScanStops();
	if (generation == _playbackGeneration)
	{
		emit stopped();
	}
}

void PlaybackController::reportChannelScanStops()
{
	for (; _channelScanStopsPending > 0; --_channelScanStopsPending)
	{
		_appController.playbackStopped();
	}
}

void PlaybackController::restart()
{
	requestPlayback();
}

void PlaybackController::adjustVolume(int steps)
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), steps]()
		{
			implementation->adjustVolume(steps);
		},
		Qt::QueuedConnection);
}

void PlaybackController::selectAudioTrack(int pid)
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), pid]()
		{
			implementation->selectAudioTrack(pid);
		},
		Qt::QueuedConnection);
}

void PlaybackController::selectAutomaticSubtitles()
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get()]()
		{
			implementation->selectAutomaticSubtitles();
		},
		Qt::QueuedConnection);
}

void PlaybackController::selectSubtitleTrack(int trackIndex)
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), trackIndex]()
		{
			implementation->selectSubtitleTrack(trackIndex);
		},
		Qt::QueuedConnection);
}

void PlaybackController::selectVideotextPage(int page)
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), page]()
		{
			implementation->selectVideotextPage(page);
		},
		Qt::QueuedConnection);
}

void PlaybackController::setVideotextRenderingEnabled(bool enabled)
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), enabled]()
		{
			implementation->setVideotextRenderingEnabled(enabled);
		},
		Qt::QueuedConnection);
}

void PlaybackController::rememberAudioTrackForChannel()
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get()]()
		{
			implementation->rememberAudioTrackForChannel();
		},
		Qt::QueuedConnection);
}

void PlaybackController::seekTimeshift(qint64 milliseconds)
{
	requestTimeshiftSeek(milliseconds, false);
}

void PlaybackController::previewTimeshift(qint64 milliseconds)
{
	requestTimeshiftSeek(milliseconds, true);
}

void PlaybackController::requestTimeshiftSeek(qint64 milliseconds, bool previewOnly)
{
	if (!_timeshiftAvailable)
	{
		return;
	}
	requestTimeshiftOperation(
		[milliseconds, previewOnly](Impl& implementation)
		{
			return implementation.seekTimeshift(milliseconds, previewOnly);
		});
}

void PlaybackController::requestTimeshiftOperation(
	std::function<bool(Impl&)> operation)
{
	const auto revision = ++*_timeshiftSeekRevision;
	const auto submit = [this, revision, operation = std::move(operation)]()
	{
		QMetaObject::invokeMethod(
			_impl.get(),
			[implementation = _impl.get(), operation,
			 owner = QPointer<PlaybackController>{this},
			 currentRevision = _timeshiftSeekRevision, revision]()
			{
				if (currentRevision->load() == revision
					&& !operation(*implementation) && owner)
				{
					QMetaObject::invokeMethod(owner, [owner, currentRevision, revision]()
						{
							if (owner && currentRevision->load() == revision && owner->_videoOutput)
							{
								owner->_videoOutput->cancelSeekPreview();
							}
						}, Qt::QueuedConnection);
				}
			},
			Qt::QueuedConnection);
	};
	if (_videoOutput)
	{
		_videoOutput->beginSeekPreview(submit);
	}
	else
	{
		submit();
	}
}

void PlaybackController::jumpToLive()
{
	if (!_timeshiftAvailable || (_timeshiftAtLiveEdge && !_timeshiftPaused))
	{
		return;
	}
	requestTimeshiftOperation(
		[](Impl& implementation)
		{
			return implementation.jumpToLive();
		});
}

void PlaybackController::pauseTimeshift()
{
	if (!_timeshiftAvailable || _timeshiftPaused)
	{
		return;
	}
	// Supersede pending seeks; pausing holds the current picture and needs
	// no seek preview.
	++*_timeshiftSeekRevision;
	if (_videoOutput)
	{
		_videoOutput->cancelSeekPreview();
	}
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get()]()
		{
			implementation->pauseTimeshift();
		},
		Qt::QueuedConnection);
}

void PlaybackController::resumeTimeshift()
{
	if (!_timeshiftPaused)
	{
		return;
	}
	requestTimeshiftOperation(
		[](Impl& implementation)
		{
			return implementation.resumeTimeshift();
		});
}

QString PlaybackController::suggestedRecordingName(
	const QDateTime& startTime) const
{
	const auto start = startTime.isValid()
		? startTime : QDateTime::currentDateTime();
	QStringList parts;
	const auto channelName = _session.activeChannelName().trimmed();
	if (!channelName.isEmpty())
	{
		parts.push_back(channelName);
	}
	const auto programmes = _appController.programmesBetween(
		_requestedChannelIdentity,
		start,
		start.addSecs(1));
	if (!programmes.isEmpty())
	{
		const auto title = programmes.front().toMap()
			.value(QStringLiteral("title")).toString().trimmed();
		if (!title.isEmpty())
		{
			parts.push_back(title);
		}
	}
	parts.push_back(start.toLocalTime().toString(
		QStringLiteral("yyyy-MM-dd HH.mm")));
	auto name = parts.join(QStringLiteral(" - "));
	// Characters that are invalid in file names on common file systems.
	static const QString invalid = QStringLiteral("/\\:*?\"<>|");
	for (auto& character : name)
	{
		if (character.unicode() < 0x20 || invalid.contains(character))
		{
			character = QLatin1Char {'_'};
		}
	}
	return name.simplified();
}

QString PlaybackController::uniqueRecordingPath(const QString& name) const
{
	auto baseName = name.trimmed();
	const auto extension = QLatin1Char {'.'} + _appController.recordingFormat();
	for (const auto& known : {QStringLiteral(".ts"), QStringLiteral(".mkv")})
	{
		if (baseName.endsWith(known, Qt::CaseInsensitive))
		{
			baseName.chop(known.size());
		}
	}
	baseName.replace(QLatin1Char {'/'}, QLatin1Char {'_'});
	baseName.replace(QLatin1Char {'\\'}, QLatin1Char {'_'});
	if (baseName.isEmpty() || baseName == QStringLiteral(".")
		|| baseName == QStringLiteral(".."))
	{
		baseName = suggestedRecordingName({});
	}
	const QDir directory {_appController.recordingDirectory()};
	auto path = directory.filePath(baseName + extension);
	for (int index = 2; QFileInfo::exists(path); ++index)
	{
		path = directory.filePath(
			QStringLiteral("%1 (%2)%3").arg(baseName).arg(index).arg(extension));
	}
	return path;
}

void PlaybackController::startRecording()
{
	if (_recordingStatus.has_value() || !_active || _mediaFileMode
		|| _requestedChannelIdentity.isEmpty())
	{
		return;
	}
	const auto id = _recordingManager.nextId();
	const auto path = uniqueRecordingPath(
		suggestedRecordingName(QDateTime::currentDateTime()));
	RecordingMetadata metadata {
		.kind = QStringLiteral("recording"),
		.channelIdentity = _requestedChannelIdentity,
		.channelName = _session.activeChannelName(),
		.startUtc = QDateTime::currentDateTimeUtc(),
		.endUtc = {}
	};
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), id, viewerId = _session.viewerId(),
		 metadata = std::move(metadata), path]() mutable
		{
			implementation->startRecording(id, viewerId, std::move(metadata), path);
		},
		Qt::QueuedConnection);
}

void PlaybackController::stopRecording()
{
	if (_recordingStatus.has_value())
	{
		_recordingManager.stop(_recordingStatus->id);
	}
}

void PlaybackController::injectPlaybackFault(const QString& kind)
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), kind]()
		{
			implementation->injectFault(kind);
		},
		Qt::QueuedConnection);
}

void PlaybackController::toggleRecording()
{
	if (_recordingStatus.has_value())
	{
		stopRecording();
	}
	else
	{
		startRecording();
	}
}

bool PlaybackController::saveTimeshiftRange(
	qint64 startMilliseconds,
	qint64 endMilliseconds,
	const QString& name)
{
	if (_timeshiftSaveActive || !_timeshiftAvailable || _mediaFileMode
		|| endMilliseconds <= startMilliseconds)
	{
		return false;
	}
	const auto id = _recordingManager.nextId();
	const auto path = uniqueRecordingPath(name);
	// Stream time maps to wall-clock time through the live edge.
	const auto now = QDateTime::currentDateTimeUtc();
	_recordingMetadata.insert(id, RecordingMetadata {
		.kind = QStringLiteral("timeshift"),
		.channelIdentity = _requestedChannelIdentity,
		.channelName = _session.activeChannelName(),
		.startUtc = now.addMSecs(startMilliseconds - _timeshiftLiveMilliseconds),
		.endUtc = now.addMSecs(
			std::min(endMilliseconds, _timeshiftLiveMilliseconds)
				- _timeshiftLiveMilliseconds)
	});
	_timeshiftSaveActive = true;
	_timeshiftSaveProgress = 0.0;
	emit timeshiftSaveChanged();
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(), id, startMilliseconds,
		 endMilliseconds, path]()
		{
			implementation->startTimeshiftSave(
				id, startMilliseconds, endMilliseconds, path);
		},
		Qt::QueuedConnection);
	return true;
}

void PlaybackController::cancelTimeshiftSave()
{
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get()]()
		{
			implementation->cancelTimeshiftSave();
		},
		Qt::QueuedConnection);
}

void PlaybackController::refreshRecording()
{
	const auto status = _requestedChannelIdentity.isEmpty()
		? std::nullopt : _recordingManager.recordingOf(_requestedChannelIdentity);
	const auto unchanged = status.has_value() == _recordingStatus.has_value()
		&& (!status.has_value()
			|| (status->id == _recordingStatus->id
				&& status->elapsedMilliseconds == _recordingStatus->elapsedMilliseconds
				&& status->bytes == _recordingStatus->bytes));
	_recordingStatus = status;
	if (!unchanged || _recordingsActive != _recordingManager.active())
	{
		_recordingsActive = _recordingManager.active();
		emit recordingChanged();
	}
}


void PlaybackController::updateTimeshiftSaveProgress(double progress)
{
	if (!_timeshiftSaveActive || qFuzzyCompare(_timeshiftSaveProgress, progress))
	{
		return;
	}
	_timeshiftSaveProgress = progress;
	emit timeshiftSaveChanged();
}

void PlaybackController::finishTimeshiftSave(
	quint64 id,
	const QString& path,
	bool written,
	const QString& error,
	quint64 bytes)
{
	const auto metadata = _recordingMetadata.take(id);
	_timeshiftSaveActive = false;
	_timeshiftSaveProgress = 0.0;
	emit timeshiftSaveChanged();
	if (!written)
	{
		emit notice(tr("Saving the timeshift range failed: %1").arg(error));
		return;
	}
	writeRecordingMetadata(_appController, path, metadata, bytes);
	emit notice(tr("Timeshift range saved: %1").arg(QFileInfo {path}.fileName()));
}


void PlaybackController::openMediaFile(const QString& path)
{
	++*_timeshiftSeekRevision;
	if (_videoOutput)
	{
		_videoOutput->cancelSeekPreview();
	}
	if (_videoOutput == nullptr || !_videoOutput->ready())
	{
		updateStatus(tr("The video output is not ready"));
		return;
	}
	const auto generation = ++_playbackGeneration;
	_impl->requestGeneration(generation);
	updateVideoReady(false);
	updateActive(false);
	_videoOutput->requestUpdate();
	_mediaPath = path;
	_mediaInfo = mediaInfoForFile(path);
	_mediaTitle = _mediaInfo.value(QStringLiteral("title")).toString();
	_mediaFileMode = true;
	emit mediaChanged();
	_channelRequests.submit(
		_impl.get(),
		[implementation = _impl.get(),
		 generation,
		 path,
		 audioPreferenceOrder = _appController.audioPreferenceOrder(),
		 subtitleDefaultMode = _appController.subtitleDefaultMode()]() mutable
		{
			implementation->stop(generation);
			implementation->startMediaFile(
				generation,
				std::move(path),
				std::move(audioPreferenceOrder),
				std::move(subtitleDefaultMode));
		});
}

void PlaybackController::clearMediaFile()
{
	if (_mediaPath.isEmpty() && !_mediaFileMode)
	{
		return;
	}
	_mediaPath.clear();
	_mediaTitle.clear();
	_mediaInfo.clear();
	_mediaFileMode = false;
	emit mediaChanged();
}

QVariantMap PlaybackController::mediaInfoForFile(const QString& path)
{
	const QFileInfo file {path};
	QVariantMap info {
		{QStringLiteral("fileName"), file.fileName()},
	};
	QFile metadataFile {file.path() + QLatin1Char {'/'}
		+ file.completeBaseName() + QStringLiteral(".json")};
	QString channel;
	QString programmeTitle;
	if (metadataFile.size() < 1024 * 1024 && metadataFile.open(QIODevice::ReadOnly))
	{
		const auto metadata = QJsonDocument::fromJson(metadataFile.readAll()).object();
		const auto channelObject = metadata.value(QStringLiteral("channel")).toObject();
		channel = channelObject.value(QStringLiteral("name")).toString().trimmed();
		info.insert(QStringLiteral("channelName"), channel);
		info.insert(QStringLiteral("channelIdentity"),
			channelObject.value(QStringLiteral("identity")).toString());
		const auto recordedAt = QDateTime::fromString(
			metadata.value(QStringLiteral("start")).toString(), Qt::ISODate);
		if (recordedAt.isValid())
		{
			info.insert(QStringLiteral("recordedAt"), recordedAt.toLocalTime());
		}
		const auto programmes = metadata.value(QStringLiteral("programmes")).toArray();
		if (!programmes.isEmpty())
		{
			const auto programme = programmes.first().toObject();
			programmeTitle = programme.value(QStringLiteral("title")).toString().trimmed();
			info.insert(QStringLiteral("programmeTitle"), programmeTitle);
			info.insert(QStringLiteral("subtitle"),
				programme.value(QStringLiteral("subtitle")).toString().trimmed());
			info.insert(QStringLiteral("description"),
				programme.value(QStringLiteral("description")).toString().trimmed());
		}
	}
	info.insert(QStringLiteral("title"),
		!channel.isEmpty() && !programmeTitle.isEmpty()
			? QStringLiteral("%1 — %2").arg(channel, programmeTitle)
			: !programmeTitle.isEmpty() ? programmeTitle
			: !channel.isEmpty() ? channel
			: file.completeBaseName());
	return info;
}

bool PlaybackController::mediaFileMode() const
{
	return _mediaFileMode;
}

QString PlaybackController::mediaTitle() const
{
	return _mediaTitle;
}

QVariantMap PlaybackController::mediaInfo() const
{
	return _mediaInfo;
}

QString PlaybackController::mediaPath() const
{
	return _mediaPath;
}

bool PlaybackController::recording() const
{
	return _recordingStatus.has_value();
}

qint64 PlaybackController::recordingElapsedMilliseconds() const
{
	return _recordingStatus ? _recordingStatus->elapsedMilliseconds : 0;
}

qulonglong PlaybackController::recordingBytes() const
{
	return _recordingStatus ? _recordingStatus->bytes : 0;
}

QString PlaybackController::recordingPath() const
{
	return _recordingStatus ? _recordingStatus->path : QString {};
}

bool PlaybackController::recordingsActive() const
{
	return _recordingsActive;
}

bool PlaybackController::timeshiftSaveActive() const
{
	return _timeshiftSaveActive;
}

double PlaybackController::timeshiftSaveProgress() const
{
	return _timeshiftSaveProgress;
}

void PlaybackController::toggleTimeshiftPause()
{
	if (_timeshiftPaused)
	{
		resumeTimeshift();
	}
	else
	{
		pauseTimeshift();
	}
}

void PlaybackController::requestPlayback()
{
	clearMediaFile();
	++*_timeshiftSeekRevision;
	if (_videoOutput)
	{
		_videoOutput->cancelSeekPreview();
	}
	_requestedChannelIdentity = _session.activeChannelIdentity();
	refreshRecording();
	if (_videoOutput == nullptr || !_videoOutput->ready())
	{
		updateStatus(tr("The video output is not ready"));
		return;
	}
	const auto generation = ++_playbackGeneration;
	_impl->requestGeneration(generation);
	updateVideoReady(false);
	updateActive(false);
	_videoOutput->requestUpdate();

	PlaybackChannelRequest request {
		.identity = _requestedChannelIdentity,
		.channel = _appController.channel(_requestedChannelIdentity),
		.audioPreferenceOrder = _appController.audioPreferenceOrder(),
		.channelAudioOverride = _appController.channelAudioOverride(
			_requestedChannelIdentity),
		.subtitleDefaultMode = _appController.subtitleDefaultMode(),
		.channelSubtitlePreference =
			_appController.channelSubtitlePreference(
				_requestedChannelIdentity),
		.dvbApiHost = _appController.dvbApiHost(),
		.dvbApiPort = _appController.dvbApiPort(),
		.dvbApiEnabled = _appController.dvbApiEnabled(),
		.candidates = {}
	};
	if (request.channel.has_value())
	{
		request.candidates = tunerCandidates(_appController, *request.channel);
	}
	_channelRequests.submit(
		_impl.get(),
		[implementation = _impl.get(),
		 generation,
		 request = std::move(request)]() mutable
		{
			// A channel change keeps the tuner until the new channel has one,
			// so a waiting window cannot take it in between.
			implementation->stop(generation, true);
			implementation->playActiveChannel(
				generation,
				std::move(request));
		});
}

void PlaybackController::synchronizeVideoOutput()
{
	updateVideoRenderer();
	auto *gstreamerItem = _videoOutput != nullptr
		? _videoOutput->gstreamerItem()
		: nullptr;
	auto *ffmpegItem = _videoOutput != nullptr
		? _videoOutput->ffmpegItem()
		: nullptr;
	auto *subtitleItem = _videoOutput != nullptr
		? _videoOutput->subtitleItem()
		: nullptr;
	QMetaObject::invokeMethod(
		_impl.get(),
		[implementation = _impl.get(),
		 gstreamerItem,
		 ffmpegItem,
		 subtitleItem,
		 toneMappingEnabled = !_videoOutput || _videoOutput->toneMappingEnabled()]()
		{
			implementation->setVideoItems(
				gstreamerItem,
				ffmpegItem,
				subtitleItem,
				toneMappingEnabled);
		},
		Qt::QueuedConnection);
}

void PlaybackController::updateStatus(QString status)
{
	if (_status == status)
	{
		return;
	}
	_status = std::move(status);
	emit statusChanged();
}

void PlaybackController::updateActive(bool active)
{
	if (!active && _videoOutput)
	{
		_videoOutput->cancelSeekPreview();
	}
	if (_active == active)
	{
		return;
	}
	_active = active;
	emit activeChanged();
}

void PlaybackController::updateVideoReady(bool videoReady)
{
	if (_videoReady == videoReady)
	{
		return;
	}
	_videoReady = videoReady;
	if (videoReady && _videoOutput)
	{
		_videoOutput->finishSeekPreview();
	}
	emit videoReadyChanged();
}

void PlaybackController::updateVideoAspectRatio(qreal videoAspectRatio)
{
	if (videoAspectRatio <= 0.0
		|| qFuzzyCompare(_videoAspectRatio, videoAspectRatio))
	{
		return;
	}
	_videoAspectRatio = videoAspectRatio;
	if (_videoOutput != nullptr)
	{
		_videoOutput->setVideoAspectRatio(_videoAspectRatio);
	}
	emit videoAspectRatioChanged();
}

void PlaybackController::updateVolume(int volume)
{
	if (_volume == volume)
	{
		return;
	}
	_volume = volume;
	_appController.setViewerVolume(_volume);
	emit volumeChanged();
}

void PlaybackController::updateAudioTracks(QVariantList audioTracks)
{
	if (_audioTracks == audioTracks)
	{
		return;
	}
	_audioTracks = std::move(audioTracks);
	emit audioTracksChanged();
}

void PlaybackController::updateAudioSelection(
	int selectedAudioPid,
	bool automaticAudioSelection,
	QString automaticAudioLabel,
	QString currentAudioLabel)
{
	if (_selectedAudioPid == selectedAudioPid
		&& _automaticAudioSelection == automaticAudioSelection
		&& _automaticAudioLabel == automaticAudioLabel
		&& _currentAudioLabel == currentAudioLabel)
	{
		return;
	}
	_selectedAudioPid = selectedAudioPid;
	_automaticAudioSelection = automaticAudioSelection;
	_automaticAudioLabel = std::move(automaticAudioLabel);
	_currentAudioLabel = std::move(currentAudioLabel);
	emit audioSelectionChanged();
}

void PlaybackController::updateSubtitleTracks(QVariantList subtitleTracks)
{
	if (_subtitleTracks == subtitleTracks)
	{
		return;
	}
	_subtitleTracks = std::move(subtitleTracks);
	emit subtitleTracksChanged();
}

void PlaybackController::updateSubtitleSelection(
	int selectedSubtitleTrack,
	bool automaticSubtitleSelection)
{
	if (_selectedSubtitleTrack == selectedSubtitleTrack
		&& _automaticSubtitleSelection == automaticSubtitleSelection)
	{
		return;
	}
	_selectedSubtitleTrack = selectedSubtitleTrack;
	_automaticSubtitleSelection = automaticSubtitleSelection;
	emit subtitleSelectionChanged();
}

void PlaybackController::updateVideotext(
	std::optional<QImage> image,
	int page,
	bool available,
	std::optional<QVariantList> links)
{
	if (image.has_value())
	{
		_videotextPageReady = !image->isNull();
		if (_videotextImageProvider != nullptr)
		{
			_videotextImageProvider->setImage(_session.viewerId(), std::move(*image));
		}
		++_videotextImageRevision;
	}
	if (links.has_value())
	{
		_videotextLinks = std::move(*links);
	}
	_videotextPage = page;
	_videotextAvailable = available;
	emit videotextChanged();
}

void PlaybackController::updatePlaybackDiagnostics(
	QVariantMap playbackDiagnostics)
{
	if (_playbackDiagnostics == playbackDiagnostics)
	{
		return;
	}
	_playbackDiagnostics = std::move(playbackDiagnostics);
	emit playbackDiagnosticsChanged();
}

void PlaybackController::updateTimeshift(
	bool available,
	qint64 earliestMilliseconds,
	qint64 liveMilliseconds,
	qint64 positionMilliseconds,
	bool atLiveEdge,
	bool paused,
	bool mediaFile,
	qulonglong retainedBytes)
{
	if (_mediaFileMode != mediaFile)
	{
		_mediaFileMode = mediaFile;
		emit mediaChanged();
	}
	if (_timeshiftAvailable == available
		&& _timeshiftEarliestMilliseconds == earliestMilliseconds
		&& _timeshiftLiveMilliseconds == liveMilliseconds
		&& _timeshiftPositionMilliseconds == positionMilliseconds
		&& _timeshiftAtLiveEdge == atLiveEdge
		&& _timeshiftPaused == paused
		&& _timeshiftRetainedBytes == retainedBytes)
	{
		return;
	}
	_timeshiftPaused = paused;
	_timeshiftAvailable = available;
	_timeshiftEarliestMilliseconds = earliestMilliseconds;
	_timeshiftLiveMilliseconds = liveMilliseconds;
	_timeshiftPositionMilliseconds = positionMilliseconds;
	_timeshiftAtLiveEdge = atLiveEdge;
	_timeshiftRetainedBytes = retainedBytes;
	emit timeshiftChanged();
}

void PlaybackController::updateVideoRenderer()
{
	if (_videoOutput == nullptr)
	{
		return;
	}
	_videoOutput->setRenderer(
		_playbackBackend == QStringLiteral("ffmpeg")
			? PlaybackVideoOutput::Renderer::FFmpeg
			: PlaybackVideoOutput::Renderer::GStreamer);
}

void PlaybackController::updateChannelMetadata(
	const QString& identity,
	const opentv::ProgramInformation& program)
{
	_appController.updateChannelMetadata(identity, program);
}

void PlaybackController::cacheEpgEvents(
	const QString& identity,
	const std::vector<opentv::EpgEventInformation>& events)
{
	_appController.cacheEpgEvents(identity, events);
}

void PlaybackController::rememberAudioTrack(
	const QString& identity,
	const QString& track)
{
	_appController.rememberChannelAudioOverride(identity, track);
}

void PlaybackController::rememberSubtitlePreference(
	const QString& identity,
	std::optional<SubtitlePreference> preference)
{
	_appController.rememberChannelSubtitlePreference(
		identity,
		std::move(preference));
}
