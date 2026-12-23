#include "FFmpegPlaybackBackend.hpp"
#include "FFmpegVideoFilter.hpp"
#include "PlaybackWorkQueue.hpp"
#include "PlaybackAudioState.hpp"
#include "PcmAudioDevice.hpp"

#include "FfmpegVideoItem.hpp"
#include "SubtitleItem.hpp"
#include "SubtitleStreamEngine.hpp"
#include "TransportStreamPidFilter.hpp"

#include <iterator>
#include <utility>

#ifdef OPENTV_HAS_FFMPEG
#include "FFmpegAudioResampler.hpp"
#include <QAudioFormat>
#include <QAudioSink>
#include <QByteArray>
#include <QIODevice>
#include <QLoggingCategory>
#include <QMediaDevices>
#include <QPointer>
#include <QThread>
#include <QTimer>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

Q_LOGGING_CATEGORY(ffmpegPlaybackLog, "opentv.playback.ffmpeg", QtWarningMsg)
Q_LOGGING_CATEGORY(
	ffmpegLibraryLog,
	"opentv.playback.ffmpeg.library",
	QtCriticalMsg)

namespace
{
	void writeFfmpegLog(int level, const QString& message)
	{
		if (level <= AV_LOG_FATAL)
		{
			qCCritical(ffmpegLibraryLog).noquote() << message;
		}
		else if (level <= AV_LOG_WARNING)
		{
			qCWarning(ffmpegLibraryLog).noquote() << message;
		}
		else if (level <= AV_LOG_INFO)
		{
			qCInfo(ffmpegLibraryLog).noquote() << message;
		}
		else
		{
			qCDebug(ffmpegLibraryLog).noquote() << message;
		}
	}

	void ffmpegLogCallback(
		void *context,
		int level,
		const char *format,
		va_list arguments)
	{
		if (level >= 0)
		{
			level &= 0xff;
		}
		const auto enabled = level <= AV_LOG_FATAL
			? ffmpegLibraryLog().isCriticalEnabled()
			: level <= AV_LOG_WARNING
				? ffmpegLibraryLog().isWarningEnabled()
				: level <= AV_LOG_INFO
					? ffmpegLibraryLog().isInfoEnabled()
					: ffmpegLibraryLog().isDebugEnabled();
		if (!enabled)
		{
			return;
		}

		thread_local int printPrefix = 1;
		char line[4096] {};
		av_log_format_line2(
			context,
			level,
			format,
			arguments,
			line,
			static_cast<int>(sizeof(line)),
			&printPrefix);
		auto message = QString::fromLocal8Bit(line);
		while (message.endsWith(QLatin1Char {'\n'})
			|| message.endsWith(QLatin1Char {'\r'}))
		{
			message.chop(1);
		}
		if (!message.isEmpty())
		{
			writeFfmpegLog(level, message);
		}
	}

	void configureFfmpegLogging()
	{
		av_log_set_callback(ffmpegLogCallback);
		if (ffmpegLibraryLog().isDebugEnabled())
		{
			av_log_set_level(AV_LOG_DEBUG);
		}
		else if (ffmpegLibraryLog().isInfoEnabled())
		{
			av_log_set_level(AV_LOG_INFO);
		}
		else if (ffmpegLibraryLog().isWarningEnabled())
		{
			av_log_set_level(AV_LOG_WARNING);
		}
		else if (ffmpegLibraryLog().isCriticalEnabled())
		{
			av_log_set_level(AV_LOG_FATAL);
		}
		else
		{
			av_log_set_level(AV_LOG_QUIET);
		}
	}

	[[nodiscard]] std::string ffmpegError(int error)
	{
		char message[AV_ERROR_MAX_STRING_SIZE] {};
		av_strerror(error, message, sizeof(message));
		return message;
	}

	[[nodiscard]] const char *audioStateName(QtAudio::State state)
	{
		switch (state)
		{
			case QtAudio::ActiveState: return "Active";
			case QtAudio::SuspendedState: return "Suspended";
			case QtAudio::StoppedState: return "Stopped";
			case QtAudio::IdleState: return "Idle";
		}
		return "Unknown";
	}

	[[nodiscard]] std::vector<AVHWDeviceType> preferredHardwareDeviceTypes()
	{
		std::vector<AVHWDeviceType> deviceTypes;
#if defined(Q_OS_WIN)
		const char *preferredNames[] {
			"d3d12va",
			"d3d11va",
			"dxva2",
			"cuda",
			"vulkan"
		};
#elif defined(Q_OS_MACOS)
		const char *preferredNames[] {
			"videotoolbox"
		};
#else
		const char *preferredNames[] {
			"cuda",
			"vaapi",
			"vulkan",
			"vdpau"
		};
#endif
		for (const auto *name : preferredNames)
		{
			const auto deviceType = av_hwdevice_find_type_by_name(name);
			if (deviceType != AV_HWDEVICE_TYPE_NONE)
			{
				deviceTypes.push_back(deviceType);
			}
		}
		return deviceTypes;
	}

	[[nodiscard]] AVPixelFormat selectHardwarePixelFormat(
		AVCodecContext *context,
		const AVPixelFormat *formats)
	{
		const auto selectedFormat = static_cast<AVPixelFormat>(
			reinterpret_cast<std::intptr_t>(context->opaque));
		for (auto format = formats;
			*format != AV_PIX_FMT_NONE;
			++format)
		{
			if (*format == selectedFormat)
			{
				return *format;
			}
		}
		return formats[0];
	}

	class TransportStreamBuffer final
	{
	public:
		void reset()
		{
			const std::scoped_lock lock {_mutex};
			_data.clear();
			_offset = 0;
			_stopped = false;
		}

		bool append(std::span<const std::byte> data)
		{
			{
				const std::scoped_lock lock {_mutex};
				if (_stopped)
				{
					return true;
				}
				if (data.size() > MaximumBufferedBytes - (_data.size() - _offset))
				{
					_stopped = true;
					_data.clear();
					_offset = 0;
					_available.notify_all();
					return false;
				}
				if (_offset > 4U * 1024U * 1024U)
				{
					_data.erase(
						_data.begin(),
						_data.begin() + static_cast<std::ptrdiff_t>(_offset));
					_offset = 0;
				}
				const auto *begin = reinterpret_cast<const std::uint8_t *>(
					data.data());
				_data.insert(_data.end(), begin, begin + data.size());
			}
			_available.notify_one();
			return true;
		}

		std::size_t capacity() const
		{
			const std::scoped_lock lock {_mutex};
			return _stopped ? 0 : MaximumBufferedBytes - (_data.size() - _offset);
		}

		int read(std::uint8_t *destination, int requested)
		{
			std::unique_lock lock {_mutex};
			_available.wait(
				lock,
				[this]()
				{
					return _stopped || _offset < _data.size();
				});
			if (_offset >= _data.size())
			{
				return _stopped ? AVERROR_EOF : AVERROR(EAGAIN);
			}
			const auto count = std::min(
				static_cast<std::size_t>(requested),
				_data.size() - _offset);
			std::memcpy(destination, _data.data() + _offset, count);
			_offset += count;
			return static_cast<int>(count);
		}

		void stop()
		{
			{
				const std::scoped_lock lock {_mutex};
				_stopped = true;
			}
			_available.notify_all();
		}

	private:
		static constexpr std::size_t MaximumBufferedBytes = 16 * 1024 * 1024;
		mutable std::mutex _mutex;
		std::condition_variable _available;
		std::vector<std::uint8_t> _data;
		std::size_t _offset {};
		bool _stopped {};
	};


}

class FFmpegPlaybackBackend::Impl
{
public:
	~Impl()
	{
		stop();
	}

	[[nodiscard]] bool start(
		const PlaybackServiceSelection& service,
		FfmpegVideoItem *videoItem,
		SubtitleItem *subtitleItem,
		PlaybackEventCallback eventCallback,
		PlaybackSubtitleAvailabilityCallback subtitleAvailabilityCallback)
	{
		stop();
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics = {};
			_diagnostics.backend = "FFmpeg";
			_diagnostics.renderingPath =
				"System memory BGRA to Qt Quick texture";
		}
		if (service.expectsVideo && videoItem == nullptr)
		{
			if (eventCallback)
			{
				eventCallback(
					PlaybackEvent::Error,
					"The FFmpeg video output is unavailable",
					0.0);
			}
			return false;
		}

		_serviceId = service.serviceId;
		_filePath = service.filePath;
		_fileStartMilliseconds = service.fileStartMilliseconds;
		_fileStartTimeUs = 0;
		_requestedAudioPid = service.audioPid;
		_audioPids = service.audioPids;
		_expectsVideo = service.expectsVideo;
		_videoItem = videoItem;
		_videoFrames = videoItem != nullptr ? videoItem->frameQueue() : nullptr;
		if (_videoFrames)
		{
			_videoFrames->resetRenderedFrames();
			_videoFrames->setHardwareImported(false);
		}
		_subtitleItem = subtitleItem;
		_eventCallback = std::move(eventCallback);
		_subtitleAvailabilityCallback =
			std::move(subtitleAvailabilityCallback);
		_stopping = false;
		_sessionActive = std::make_shared<std::atomic_bool>(true);
		_timeline = std::make_shared<PlaybackTimeline>();
		_input.reset();
		_pidFilter.reset(
			service,
			service.startAlignment == PlaybackStartAlignment::VideoRandomAccess
				? TransportStreamStartMode::VideoRandomAccess
				: service.startAlignment
					== PlaybackStartAlignment::VideoPayloadUnit
						? TransportStreamStartMode::VideoPayloadUnit
						: TransportStreamStartMode::Immediate,
			true);
		_earlyAudio.clear();
		_earlyAudioBytes = 0;
		_firstVideoTimestampUs = AV_NOPTS_VALUE;
		_videoReady = false;
		_audioReady = false;
		_audioStartupAligned = false;
		_audioSinkStarts = 0;
		_audioSinkState = QtAudio::StoppedState;
		_audioSinkBufferSize = 0;
		_audioSinkBytesFree = 0;
		_firstVideoFramePresented = false;
		_reportedDisplayAspectRatio = 0.0;
		_previewFirstFrame = service.previewFirstFrame;
		_previewOnly = service.previewOnly;
		_storedInputAhead = service.storedInputAhead;
		_presentationHeld = false;
		_firstVideoTimestamp = AV_NOPTS_VALUE;
		_audioBufferTimestampUs = AV_NOPTS_VALUE;
		_nextAudioTimestampUs = AV_NOPTS_VALUE;
		_presentationActive =
			std::make_shared<std::atomic_bool>(true);
		_subtitlePresentationRevision =
			std::make_shared<std::atomic_uint64_t>(1);
		{
			const std::scoped_lock lock {_subtitleMutex};
			_pendingSubtitleCues.clear();
			_subtitleEngine.reset(service);
		}
		if (_videoItem != nullptr)
		{
			_videoItem->clearFrame();
		}
		if (_subtitleItem != nullptr)
		{
			_subtitleItem->clearCue();
		}

		QAudioFormat audioFormat;
		audioFormat.setSampleRate(AudioSampleRate);
		audioFormat.setChannelCount(AudioChannels);
		audioFormat.setSampleFormat(QAudioFormat::Int16);
		const auto audioOutput = QMediaDevices::defaultAudioOutput();
		if (audioOutput.isNull())
		{
			report(
				PlaybackEvent::Error,
				"No system audio output is available");
			return false;
		}
		if (!audioOutput.isFormatSupported(audioFormat))
		{
			report(
				PlaybackEvent::Error,
				"The system audio output does not support 48 kHz stereo PCM");
			return false;
		}
		_audioDevice = std::make_unique<PcmAudioDevice>();
		_audioWriteTimer = std::make_unique<QTimer>();
		_audioWriteTimer->setInterval(5);
		_audioWriteTimer->setTimerType(Qt::PreciseTimer);
		// The write timer lives on the audio thread for the whole session and
		// owns the audio state, so the sink itself can be replaced when the
		// output device changes or fails.
		_audioState = std::make_unique<PlaybackAudioState>(
			*_audioWriteTimer, _timeline, AudioBytesPerSecond);
		_audioThread = std::make_unique<QThread>();
		_audioThread->setObjectName(QStringLiteral("FFmpeg audio output"));
		_audioFormat = audioFormat;
		_audioSink = createAudioSink(audioOutput);
		_mediaDevices = std::make_unique<QMediaDevices>();
		QObject::connect(
			_mediaDevices.get(),
			&QMediaDevices::audioOutputsChanged,
			_audioWriteTimer.get(),
			[this]()
			{
				followDefaultAudioOutput();
			});
		QObject::connect(
			_audioWriteTimer.get(),
			&QTimer::timeout,
			_audioWriteTimer.get(),
			[this]()
			{
				startAudioOutputWhenBuffered();
				writeAudioOutput();
			});
		_audioDevice->moveToThread(_audioThread.get());
		_audioSink->moveToThread(_audioThread.get());
		_audioWriteTimer->moveToThread(_audioThread.get());
		QObject::connect(_audioThread.get(), &QThread::started,
			_audioWriteTimer.get(), [timer = _audioWriteTimer.get()]() { timer->start(); });
		_audioThread->start();
		qCInfo(ffmpegPlaybackLog)
			<< "Using audio output" << audioOutput.description()
			<< audioFormat;
		qCInfo(ffmpegPlaybackLog)
			<< "Selected-service TS filtering"
			<< (_pidFilter.enabled() ? "enabled" : "disabled");

		report(PlaybackEvent::Starting, "Buffering live television with FFmpeg…");
		_worker = std::jthread(
			[this](std::stop_token stop)
			{
				decode(stop);
			});
		return true;
	}

	void push(std::span<const std::byte> transportStream)
	{
		processSubtitleTransportStream(transportStream);
		const auto filtered = _pidFilter.enabled()
			? _pidFilter.filter(transportStream)
			: std::vector<std::byte> {};
		if (!_input.append(_pidFilter.enabled()
			? std::span<const std::byte>(filtered) : transportStream))
		{
			_stopping = true;
			report(PlaybackEvent::Error,
				"Playback stopped because the FFmpeg input buffer is full");
		}
	}

	std::size_t inputCapacity() const
	{
		// Startup filtering can prepend cached PAT/PMT packets.
		const auto capacity = _input.capacity();
		constexpr std::size_t reserve = 64 * 1024;
		return capacity > reserve ? capacity - reserve : 0;
	}

	[[nodiscard]] bool selectAudioPid(int pid)
	{
		if (!_filePath.empty())
		{
			// In a file, the key is the ordinal of the audio stream.
			if (pid < 0)
			{
				return false;
			}
			_requestedAudioPid = pid;
			return true;
		}
		if (pid < 0 || pid > 0x1fff)
		{
			return false;
		}
		if (std::ranges::find(_audioPids, pid) == _audioPids.end())
		{
			_audioPids.push_back(pid);
		}
		_pidFilter.allowAudio(pid);
		_requestedAudioPid = pid;
		qCInfo(ffmpegPlaybackLog)
			<< "Service" << _serviceId << "requested live audio PID" << pid;
		return true;
	}

	[[nodiscard]] bool selectSubtitleStream(
		std::optional<PlaybackSubtitleSelection> selection)
	{
		if (selection
			&& (selection->pid < 0 || selection->pid >= 0x1fff))
		{
			return false;
		}
		if (selection)
		{
			_pidFilter.allowStream(selection->pid);
		}
		SubtitleStreamSelectionResult selectionResult;
		std::uint64_t subtitleRevision = 0;
		const auto currentTimestamp = currentVideoPresentationTimestamp();
		{
			const std::scoped_lock lock {_subtitleMutex};
			_pendingSubtitleCues.clear();
			if (_subtitlePresentationRevision)
			{
				subtitleRevision = ++*_subtitlePresentationRevision;
			}
			if (_subtitleItem != nullptr)
			{
				_subtitleItem->clearCue();
			}
			selectionResult = _subtitleEngine.select(
				selection,
				currentTimestamp);
		}
		const auto ready = selectionResult.ready;
		presentSubtitleSelection(
			std::move(selectionResult),
			subtitleRevision);
		qCInfo(ffmpegPlaybackLog)
			<< "Service" << _serviceId
			<< "requested live subtitle PID"
			<< (selection ? selection->pid : -1);
		return ready && !_stopping;
	}

	void setSubtitleStreams(
		std::span<const PlaybackSubtitleSelection> streams)
	{
		std::vector<PlaybackSubtitleSelection> newlyAvailableStreams;
		{
			const std::scoped_lock lock {_subtitleMutex};
			newlyAvailableStreams = _subtitleEngine.setStreams(streams);
		}
		reportSubtitleAvailability(newlyAvailableStreams);
	}

	[[nodiscard]] PlaybackDiagnostics diagnostics() const
	{
		PlaybackDiagnostics diagnostics;
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			diagnostics = _diagnostics;
		}
		if (_videoFrames)
		{
			diagnostics.renderedFrames = _videoFrames->renderedFrames();
			if (_videoFrames->gpuAvailable() && _videoFrames->hardwareImported())
			{
				diagnostics.renderingPath = "VAAPI/DRM to libplacebo OpenGL (no CPU download)";
			}
			diagnostics.videoQueueStatistics =
				std::to_string(_videoFrames->bufferedBytes() / 1024) + " KiB queued";
		}
		if (_audioDevice != nullptr)
		{
			diagnostics.audioSinkStatistics =
				std::string {audioStateName(_audioSinkState.load())}
				+ " / "
				+ std::to_string(_audioDevice->bufferedBytes() / 1024)
				+ " KiB queued / "
				+ std::to_string(_audioSinkBufferSize.load() / 1024)
				+ " KiB device buffer / "
				+ std::to_string(_audioSinkBytesFree.load() / 1024)
				+ " KiB free / "
				+ std::to_string(_audioSinkStarts.load())
				+ " starts";
		}
		if (_timeline && _videoFrames)
		{
			// Values that relate the presentation clock to the audio actually
			// queued in the output device, for diagnosing A/V offsets.
			const auto position = _timeline->position();
			const auto deviceQueuedUs = (_audioSinkBufferSize.load() - _audioSinkBytesFree.load())
				* 1'000'000 / AudioBytesPerSecond;
			qCDebug(ffmpegPlaybackLog)
				<< "A/V clock" << (position ? *position / 1000 : -1) << "ms, last frame"
				<< _videoFrames->lastTakenTimestamp() / 1000 << "ms, audio origin"
				<< _audioClockOrigin.load() / 1000 << "ms written"
				<< _audioWrittenUs.load() / 1000 << "ms processed"
				<< _audioProcessedUs.load() / 1000 << "ms device queued"
				<< deviceQueuedUs / 1000 << "ms";
		}
		return diagnostics;
	}

	void setHardwareDecoderPreference(
		const HardwareDecoderPreference& preference)
	{
		_hardwareDecoderPreference = preference;
	}

	void setVolume(double volume)
	{
		_volume = std::clamp(volume, 0.0, 1.0);
		if (auto *timer = _audioWriteTimer.get())
		{
			QMetaObject::invokeMethod(
				timer,
				[this, volume = _previewOnly || _presentationHeld ? 0.0 : _volume]()
				{
					_audioSink->setVolume(volume);
				},
				Qt::QueuedConnection);
		}
	}

	[[nodiscard]] std::optional<std::int64_t> mediaPositionMilliseconds() const
	{
		if (_filePath.empty() || !_timeline)
		{
			return std::nullopt;
		}
		const auto position = _timeline->position();
		if (!position)
		{
			return std::nullopt;
		}
		return std::max<std::int64_t>(0, (*position - _fileStartTimeUs.load()) / 1000);
	}

	void injectAudioOutputFailure()
	{
		if (auto *timer = _audioWriteTimer.get())
		{
			QMetaObject::invokeMethod(timer, [this]()
				{
					reopenAudioOutput("of an injected failure");
				}, Qt::QueuedConnection);
		}
	}

	void holdPresentation()
	{
		_presentationHeld = true;
		// Discard frames that are not shown yet. The presentation stays
		// active, because the video items drop an inactive current frame.
		if (_videoFrames)
		{
			_videoFrames->clear();
		}
		if (_subtitlePresentationRevision)
		{
			++*_subtitlePresentationRevision;
		}
		if (auto *timer = _audioWriteTimer.get())
		{
			QMetaObject::invokeMethod(
				timer,
				[this]()
				{
					_audioSink->setVolume(0.0);
					_audioSink->suspend();
				},
				Qt::QueuedConnection);
		}
	}

	void stop()
	{
		_stopping = true;
		if (_sessionActive)
		{
			*_sessionActive = false;
		}
		if (_subtitlePresentationRevision)
		{
			++*_subtitlePresentationRevision;
		}
		_input.stop();
		if (_worker.joinable())
		{
			_worker.request_stop();
			_worker.join();
		}
		_mediaDevices.reset();
		if (_audioSink)
		{
			auto *audioDevice = _audioDevice.get();
			auto *audioWriteTimer = _audioWriteTimer.get();
			auto *ownerThread = QThread::currentThread();
			if (_audioThread != nullptr
				&& _audioThread->isRunning()
				&& audioWriteTimer->thread() != ownerThread)
			{
				QMetaObject::invokeMethod(
					audioWriteTimer,
					[this,
					 audioDevice,
					 audioWriteTimer,
					 ownerThread]()
					{
						audioWriteTimer->stop();
						// The sink may have been replaced on this thread.
						auto *audioSink = _audioSink.get();
						_audioState->reset([audioSink]() { audioSink->reset(); });
						audioSink->moveToThread(ownerThread);
						if (audioDevice != nullptr)
						{
							audioDevice->moveToThread(ownerThread);
						}
						audioWriteTimer->moveToThread(ownerThread);
					},
					Qt::BlockingQueuedConnection);
			}
			else
			{
				_audioState->reset([this]() { _audioSink->reset(); });
			}
		}
		if (_audioThread)
		{
			_audioThread->quit();
			_audioThread->wait();
		}
		if (_audioDevice)
		{
			_audioDevice->clear();
		}
		_audioState.reset();
		_audioSink.reset();
		_audioDevice.reset();
		_audioWriteTimer.reset();
		_audioThread.reset();
		if (_videoItem != nullptr)
		{
			_videoItem->clearFrame();
		}
		if (_subtitleItem != nullptr)
		{
			_subtitleItem->clearCue();
		}
		_videoItem = nullptr;
		_subtitleItem = nullptr;
		{
			const std::scoped_lock lock {_subtitleMutex};
			_pendingSubtitleCues.clear();
			_subtitleEngine.clear();
		}
	}

private:
	static constexpr int AudioSampleRate = 48000;
	// Audio timestamp gaps above the minimum are filled with silence up to the
	// maximum; longer gaps and larger overlaps restart audio output. The
	// maximum stays far below the bounded PCM queue.
	static constexpr std::int64_t AudioSilenceFillMinimumUs = 20'000;
	static constexpr std::int64_t AudioSilenceFillMaximumUs = 250'000;
	static constexpr std::int64_t AudioResynchronizeOverlapUs = 250'000;
	// Time from a resynchronization to its first audio, covering the prebuffer.
	static constexpr std::chrono::milliseconds AudioResynchronizationLatency {300};
	static constexpr int AudioChannels = 2;
	static constexpr qint64 AudioBytesPerSecond =
		AudioSampleRate
		* AudioChannels
		* static_cast<qint64>(sizeof(std::int16_t));
	static constexpr qint64 AudioPrebufferBytes =
		AudioBytesPerSecond / 10;
	static constexpr qint64 AudioSinkBufferBytes =
		AudioBytesPerSecond;
	// Early audio held while the first picture decodes; more than the
	// stream carries audio ahead of video.
	static constexpr qint64 MaximumEarlyAudioBytes = AudioBytesPerSecond * 4;
	// Time from the first decoded picture to the start of playback. Live
	// input arrives in real time, so playback keeps this much decoded ahead
	// to absorb reception and decoding jitter.
	static constexpr auto PlaybackStartupLatency =
		std::chrono::milliseconds {700};
	// Stored input (a file, or timeshift well behind live) is fed faster than
	// real time, so after a seek playback only waits for the audio output's
	// prebuffer.
	static constexpr auto StoredPlaybackStartupLatency =
		std::chrono::milliseconds {200};

	static int readPacket(
		void *opaque,
		std::uint8_t *destination,
		int requested)
	{
		return static_cast<Impl *>(opaque)->_input.read(
			destination,
			requested);
	}

	static int interrupt(void *opaque)
	{
		return static_cast<Impl *>(opaque)->_stopping ? 1 : 0;
	}

	void recordVideoDecoder(
		const AVCodec& decoder,
		const AVCodecParameters& parameters,
		const char *device,
		bool hardwareDecoding)
	{
		const auto *profile = avcodec_profile_name(
			parameters.codec_id,
			parameters.profile);
		const std::scoped_lock lock {_diagnosticsMutex};
		_diagnostics.codec = avcodec_get_name(parameters.codec_id);
		_diagnostics.profile = profile != nullptr ? profile : "Unknown";
		_diagnostics.decoder = decoder.long_name != nullptr
			? decoder.long_name
			: decoder.name;
		_diagnostics.decodingDevice = device != nullptr ? device : "Unknown";
		_diagnostics.hardwareDecoding = hardwareDecoding;
		_diagnostics.hardwareDecodingKnown = true;
	}

	void recordAudioDecoder(
		const AVCodec& decoder,
		const AVCodecParameters& parameters)
	{
		const std::scoped_lock lock {_diagnosticsMutex};
		_diagnostics.audioCodec = avcodec_get_name(parameters.codec_id);
		_diagnostics.audioDecoder = decoder.long_name != nullptr
			? decoder.long_name
			: decoder.name;
	}

	void recordDecodedAudioFrame(const AVFrame& frame)
	{
		char channelLayout[128] {};
		av_channel_layout_describe(
			&frame.ch_layout,
			channelLayout,
			sizeof(channelLayout));
		const auto *sampleFormat = av_get_sample_fmt_name(
			static_cast<AVSampleFormat>(frame.format));
		const std::scoped_lock lock {_diagnosticsMutex};
		_diagnostics.audioFormat =
			std::to_string(frame.sample_rate)
			+ " Hz / "
			+ (channelLayout[0] != '\0' ? channelLayout : "Unknown layout")
			+ " / "
			+ (sampleFormat != nullptr ? sampleFormat : "Unknown format")
			+ " -> 48000 Hz / stereo / s16";
		++_diagnostics.decodedAudioFrames;
	}

	void recordDecodedVideoFrame(
		const AVFrame& frame,
		const AVStream& stream,
		bool hardwareDecoded)
	{
		const auto *pixelFormat = av_get_pix_fmt_name(
			static_cast<AVPixelFormat>(frame.format));
		const auto *colorSpace = av_color_space_name(frame.colorspace);
		const auto *colorPrimaries = av_color_primaries_name(
			frame.color_primaries);
		const auto *colorTransfer = av_color_transfer_name(frame.color_trc);
		const auto *colorRange = av_color_range_name(frame.color_range);
		auto frameRate = av_q2d(stream.avg_frame_rate);
		if (frameRate <= 0.0)
		{
			frameRate = av_q2d(stream.r_frame_rate);
		}
		std::string colorDescription = colorSpace != nullptr
			? colorSpace
			: "Unknown";
		if (colorPrimaries != nullptr)
		{
			colorDescription += " / ";
			colorDescription += colorPrimaries;
		}
		if (colorTransfer != nullptr)
		{
			colorDescription += " / ";
			colorDescription += colorTransfer;
		}
		const std::scoped_lock lock {_diagnosticsMutex};
		_diagnostics.decodedWidth = frame.width;
		_diagnostics.decodedHeight = frame.height;
		_diagnostics.frameRate = frameRate;
		_diagnostics.pixelFormat = pixelFormat != nullptr
			? pixelFormat
			: "Unknown";
		_diagnostics.colorSpace = std::move(colorDescription);
		_diagnostics.colorRange = colorRange != nullptr
			? colorRange
			: "Unknown";
		_diagnostics.scanType =
			(frame.flags & AV_FRAME_FLAG_INTERLACED) != 0
				? "Interlaced (YADIF)"
				: "Progressive";
		if (_diagnostics.hardwareDecodingKnown
			&& _diagnostics.hardwareDecoding
			&& !hardwareDecoded)
		{
			_diagnostics.hardwareDecoding = false;
			_diagnostics.decodingDevice = "CPU fallback";
		}
		++_diagnostics.decodedFrames;
	}

	[[nodiscard]] AVCodecContext *allocateDecoder(
		const AVCodec *decoder,
		const AVCodecParameters *parameters)
	{
		auto *context = avcodec_alloc_context3(decoder);
		if (context == nullptr
			|| avcodec_parameters_to_context(context, parameters) < 0)
		{
			avcodec_free_context(&context);
			return nullptr;
		}
		return context;
	}

	[[nodiscard]] AVCodecContext *openSoftwareDecoder(
		const AVCodec *decoder,
		const AVCodecParameters *parameters)
	{
		auto *context = allocateDecoder(decoder, parameters);
		if (context == nullptr
			|| avcodec_open2(context, decoder, nullptr) < 0)
		{
			avcodec_free_context(&context);
			return nullptr;
		}
		qCInfo(ffmpegPlaybackLog)
			<< "Service" << _serviceId << "opened software decoder"
			<< decoder->name;
		if (parameters->codec_type == AVMEDIA_TYPE_VIDEO)
		{
			recordVideoDecoder(*decoder, *parameters, "CPU", false);
		}
		else if (parameters->codec_type == AVMEDIA_TYPE_AUDIO)
		{
			recordAudioDecoder(*decoder, *parameters);
		}
		return context;
	}

	[[nodiscard]] AVCodecContext *openHardwareVideoDecoder(
		const AVCodec *decoder,
		const AVCodecParameters *parameters)
	{
		auto deviceTypes = preferredHardwareDeviceTypes();
		QByteArray requestedDeviceName;
		QByteArray requestedDeviceLabel;
		if (_hardwareDecoderPreference.mode == HardwareDecoderMode::Device)
		{
			if (!_hardwareDecoderPreference.device.has_value())
			{
				qCInfo(ffmpegPlaybackLog)
					<< "Selected hardware decoder"
					<< _hardwareDecoderPreference.requestedDeviceId
					<< "is unavailable; using software decoding";
				return nullptr;
			}
			const auto& requestedDevice = *_hardwareDecoderPreference.device;
			const auto *deviceTypeName = requestedDevice.api
				== HardwareDecoderApi::Cuda
					? "cuda"
					: "vaapi";
			const auto deviceType = av_hwdevice_find_type_by_name(
				deviceTypeName);
			if (deviceType == AV_HWDEVICE_TYPE_NONE)
			{
				return nullptr;
			}
			deviceTypes = {deviceType};
			requestedDeviceName = requestedDevice.api
				== HardwareDecoderApi::Cuda
					? QByteArray::number(requestedDevice.deviceIndex)
					: requestedDevice.devicePath.toUtf8();
			requestedDeviceLabel = requestedDevice.label.toUtf8();
		}
		for (const auto deviceType : deviceTypes)
		{
			const AVCodecHWConfig *hardwareConfig = nullptr;
			for (auto index = 0;; ++index)
			{
				const auto *candidate = avcodec_get_hw_config(decoder, index);
				if (candidate == nullptr)
				{
					break;
				}
				if ((candidate->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)
					!= 0
					&& candidate->device_type == deviceType)
				{
					hardwareConfig = candidate;
					break;
				}
			}
			if (hardwareConfig == nullptr)
			{
				continue;
			}

			AVBufferRef *deviceContext = nullptr;
			const auto deviceResult = av_hwdevice_ctx_create(
				&deviceContext,
				deviceType,
				requestedDeviceName.isEmpty()
					? nullptr
					: requestedDeviceName.constData(),
				nullptr,
				0);
			if (deviceResult < 0)
			{
				qCDebug(ffmpegPlaybackLog)
					<< "Service" << _serviceId << "could not initialize"
					<< av_hwdevice_get_type_name(deviceType)
					<< "video decoding:" << ffmpegError(deviceResult);
				continue;
			}

			auto *context = allocateDecoder(decoder, parameters);
			if (context == nullptr)
			{
				av_buffer_unref(&deviceContext);
				continue;
			}
			context->hw_device_ctx = av_buffer_ref(deviceContext);
			av_buffer_unref(&deviceContext);
			context->get_format = selectHardwarePixelFormat;
			context->opaque = reinterpret_cast<void *>(
				static_cast<std::intptr_t>(hardwareConfig->pix_fmt));
			context->thread_count = 1;
			// Only VAAPI surfaces are retained by the direct-import presentation path.
			// CUDA uses immediate download and must not inherit this larger pool.
			if (deviceType == AV_HWDEVICE_TYPE_VAAPI)
			{
				context->extra_hw_frames = 68;
			}
			const auto openResult = avcodec_open2(context, decoder, nullptr);
			if (openResult < 0)
			{
				qCDebug(ffmpegPlaybackLog)
					<< "Service" << _serviceId << "could not open"
					<< av_hwdevice_get_type_name(deviceType)
					<< "video decoder:" << ffmpegError(openResult);
				avcodec_free_context(&context);
				continue;
			}
			qCInfo(ffmpegPlaybackLog)
				<< "Service" << _serviceId << "opened hardware decoder"
				<< decoder->name << "using"
				<< av_hwdevice_get_type_name(deviceType)
				<< "with one codec thread";
			recordVideoDecoder(
				*decoder,
				*parameters,
				requestedDeviceLabel.isEmpty()
					? av_hwdevice_get_type_name(deviceType)
					: requestedDeviceLabel.constData(),
				true);
			return context;
		}
		return nullptr;
	}

	[[nodiscard]] AVCodecContext *openDecoder(
		const AVCodecParameters *parameters,
		bool allowHardware)
	{
		const auto *decoder = avcodec_find_decoder(parameters->codec_id);
		if (decoder == nullptr)
		{
			return nullptr;
		}
		if (allowHardware
			&& _hardwareDecoderPreference.mode != HardwareDecoderMode::Software)
		{
			if (auto *context = openHardwareVideoDecoder(decoder, parameters))
			{
				return context;
			}
			qCInfo(ffmpegPlaybackLog)
				<< "Service" << _serviceId
				<< "has no usable hardware decoder for" << decoder->name
				<< "and will use software decoding";
		}
		return openSoftwareDecoder(decoder, parameters);
	}

	void decode(std::stop_token stop)
	{
		// Loading the Qt audio backend replaces libavutil's process-wide
		// callback. Take ownership after Qt setup and before native decoding.
		configureFfmpegLogging();
		if (!_filePath.empty())
		{
			decodeFile(stop);
			return;
		}
		auto *formatContext = avformat_alloc_context();
		auto *ioBuffer = static_cast<unsigned char *>(av_malloc(64U * 1024U));
		auto *ioContext = ioBuffer != nullptr ? avio_alloc_context(
			ioBuffer,
			64U * 1024U,
			0,
			this,
			readPacket,
			nullptr,
			nullptr) : nullptr;
		if (formatContext == nullptr || ioContext == nullptr)
		{
			av_free(ioBuffer);
			avio_context_free(&ioContext);
			avformat_free_context(formatContext);
			report(PlaybackEvent::Error, "Unable to allocate FFmpeg input");
			return;
		}
		formatContext->pb = ioContext;
		formatContext->flags |= AVFMT_FLAG_CUSTOM_IO;
		formatContext->interrupt_callback = {
			.callback = interrupt,
			.opaque = this
		};
		AVDictionary *options = nullptr;
		av_dict_set(&options, "probesize", "1000000", 0);
		av_dict_set(&options, "analyzeduration", "1000000", 0);
		const auto *inputFormat = av_find_input_format("mpegts");
		auto result = avformat_open_input(
			&formatContext,
			nullptr,
			inputFormat,
			&options);
		av_dict_free(&options);
		if (result < 0)
		{
			if (!_stopping)
			{
				report(
					PlaybackEvent::Error,
					"FFmpeg could not inspect the transport stream: "
						+ ffmpegError(result));
			}
			closeInput(formatContext, ioContext);
			return;
		}

		int videoStreamIndex = -1;
		int audioStreamIndex = -1;
		const auto findSelectedProgram =
			[this, formatContext]() -> AVProgram *
			{
				for (unsigned int index = 0;
					index < formatContext->nb_programs;
					++index)
				{
					auto *candidate = formatContext->programs[index];
					if ((candidate->id == _serviceId
							|| candidate->program_num == _serviceId)
						&& candidate->nb_stream_indexes > 0)
					{
						return candidate;
					}
				}
				return nullptr;
			};
		auto *program = findSelectedProgram();
		if (program == nullptr)
		{
			auto *discoveryPacket = av_packet_alloc();
			for (int packetIndex = 0;
				packetIndex < 2048 && program == nullptr && !_stopping;
				++packetIndex)
			{
				result = av_read_frame(formatContext, discoveryPacket);
				av_packet_unref(discoveryPacket);
				if (result < 0)
				{
					break;
				}
				program = findSelectedProgram();
			}
			av_packet_free(&discoveryPacket);
		}
		if (program != nullptr)
		{
			std::vector<bool> selectedStreams(
				formatContext->nb_streams,
				false);
			for (unsigned int index = 0;
				index < program->nb_stream_indexes;
				++index)
			{
				const auto streamIndex = program->stream_index[index];
				const auto *stream = formatContext->streams[streamIndex];
				selectedStreams[streamIndex] =
					!_pidFilter.enabled()
					|| _pidFilter.allows(stream->id);
			}
			for (unsigned int index = 0;
				index < formatContext->nb_streams;
				++index)
			{
				if (!selectedStreams[index])
				{
					formatContext->streams[index]->discard = AVDISCARD_ALL;
				}
			}
			for (unsigned int index = 0;
				index < formatContext->nb_programs;
				++index)
			{
				if (formatContext->programs[index] != program)
				{
					formatContext->programs[index]->discard = AVDISCARD_ALL;
				}
			}
			result = avformat_find_stream_info(formatContext, nullptr);
			if (result < 0)
			{
				report(
					PlaybackEvent::Error,
					"FFmpeg could not identify the selected service: "
						+ ffmpegError(result));
				closeInput(formatContext, ioContext);
				return;
			}
		}
		if (program != nullptr)
		{
			const auto requestedAudioPid = _requestedAudioPid.load();
			for (unsigned int index = 0; index < program->nb_stream_indexes; ++index)
			{
				const auto streamIndex =
					static_cast<int>(program->stream_index[index]);
				const auto mediaType =
					formatContext->streams[streamIndex]->codecpar->codec_type;
				if (mediaType == AVMEDIA_TYPE_VIDEO && videoStreamIndex < 0)
				{
					videoStreamIndex = streamIndex;
				}
				else if (mediaType == AVMEDIA_TYPE_AUDIO
					&& audioStreamIndex < 0
					&& (requestedAudioPid < 0
						|| formatContext->streams[streamIndex]->id
							== requestedAudioPid))
				{
					audioStreamIndex = streamIndex;
				}
			}
			// A cached audio PID can disappear from the PMT, for example at a
			// programme change. Play any audio stream of the service instead.
			for (unsigned int index = 0;
				audioStreamIndex < 0 && index < program->nb_stream_indexes;
				++index)
			{
				const auto streamIndex =
					static_cast<int>(program->stream_index[index]);
				if (formatContext->streams[streamIndex]->codecpar->codec_type
					== AVMEDIA_TYPE_AUDIO)
				{
					audioStreamIndex = streamIndex;
					qCWarning(ffmpegPlaybackLog)
						<< "Service" << _serviceId << "has no audio PID"
						<< requestedAudioPid << "; playing PID"
						<< formatContext->streams[streamIndex]->id;
				}
			}
		}
		// Television without audio plays silently; radio needs audio.
		if ((_expectsVideo && videoStreamIndex < 0)
			|| (!_expectsVideo && audioStreamIndex < 0))
		{
			report(
				PlaybackEvent::Error,
				"FFmpeg did not find the selected service streams");
			closeInput(formatContext, ioContext);
			return;
		}

		auto *videoDecoder = videoStreamIndex >= 0
			? openDecoder(
				formatContext->streams[videoStreamIndex]->codecpar,
				true)
			: nullptr;
		auto *audioDecoder = audioStreamIndex >= 0
			? openDecoder(
				formatContext->streams[audioStreamIndex]->codecpar,
				false)
			: nullptr;
		if ((_expectsVideo && videoDecoder == nullptr)
			|| (audioStreamIndex >= 0 && audioDecoder == nullptr))
		{
			report(
				PlaybackEvent::Error,
				"FFmpeg could not open the service decoders");
			avcodec_free_context(&videoDecoder);
			avcodec_free_context(&audioDecoder);
			closeInput(formatContext, ioContext);
			return;
		}

		qCInfo(ffmpegPlaybackLog)
			<< "Service" << _serviceId << "selected streams video"
			<< videoStreamIndex << "audio" << audioStreamIndex;
		report(
			PlaybackEvent::Playing,
			_expectsVideo
				? "Decoding live television with FFmpeg"
				: "Decoding live radio with FFmpeg");

		auto *packet = av_packet_alloc();
		auto *frame = av_frame_alloc();
		FFmpegAudioResampler resampler;
		const auto freePacket = [](AVPacket *value) { av_packet_free(&value); };
		using Packet = std::unique_ptr<AVPacket, decltype(freePacket)>;
		PlaybackWorkQueue<Packet> videoPackets;
		std::jthread videoWorker;
		if (videoDecoder)
		{
			const auto stream = *formatContext->streams[videoStreamIndex];
			videoWorker = std::jthread([&, stream](std::stop_token videoStop)
			{
				_videoStopToken = videoStop;
				auto *videoFrame = av_frame_alloc();
				auto *softwareVideoFrame = av_frame_alloc();
				FFmpegVideoFilter videoFilter;
				SwsContext *scaleContext = nullptr;
				while (auto next = videoPackets.take(videoStop))
				{
					decodeVideoPacket(*videoDecoder, **next, *videoFrame,
						*softwareVideoFrame, stream, videoFilter, scaleContext);
				}
				sws_freeContext(scaleContext);
				av_frame_free(&softwareVideoFrame);
				av_frame_free(&videoFrame);
			});
		}
		std::stop_callback stopVideo(stop, [&]() { videoWorker.request_stop(); });
		auto currentAudioPid = audioStreamIndex >= 0
			? formatContext->streams[audioStreamIndex]->id
			: -1;
		while (!_stopping
			&& av_read_frame(formatContext, packet) >= 0)
		{
			const auto requestedAudioPid = _requestedAudioPid.load();
			if (requestedAudioPid >= 0
				&& requestedAudioPid != currentAudioPid)
			{
				auto requestedStreamIndex = -1;
				for (unsigned int index = 0;
					index < program->nb_stream_indexes;
					++index)
				{
					const auto streamIndex =
						static_cast<int>(program->stream_index[index]);
					const auto *stream = formatContext->streams[streamIndex];
					if (stream->id == requestedAudioPid
						&& stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
					{
						requestedStreamIndex = streamIndex;
						break;
					}
				}
				auto *requestedDecoder = requestedStreamIndex >= 0
					? openDecoder(
						formatContext->streams[requestedStreamIndex]->codecpar,
						false)
					: nullptr;
				if (requestedDecoder != nullptr)
				{
					avcodec_free_context(&audioDecoder);
					audioDecoder = requestedDecoder;
					audioStreamIndex = requestedStreamIndex;
					currentAudioPid = requestedAudioPid;
					formatContext->streams[audioStreamIndex]->discard =
						AVDISCARD_DEFAULT;
					resampler.reset();
					resetAudioAfterTrackChange();
					qCInfo(ffmpegPlaybackLog)
						<< "Service" << _serviceId
						<< "switched live audio PID to" << currentAudioPid;
				}
				else
				{
					qCWarning(ffmpegPlaybackLog)
						<< "Service" << _serviceId
						<< "could not switch live audio PID to"
						<< requestedAudioPid;
					_requestedAudioPid = currentAudioPid;
				}
			}
			if (packet->stream_index == videoStreamIndex)
			{
				Packet reference {av_packet_clone(packet)};
				if (!reference || !videoPackets.push(std::move(reference), packet->size, stop))
				{
					break;
				}
			}
			else if (packet->stream_index == audioStreamIndex)
			{
					decodeAudioPacket(
						*audioDecoder,
						*packet,
						*frame,
						*formatContext->streams[audioStreamIndex],
						resampler);
			}
			av_packet_unref(packet);
		}

		videoPackets.close();
		videoWorker.request_stop();
		if (videoWorker.joinable())
		{
			videoWorker.join();
		}
		av_frame_free(&frame);
		av_packet_free(&packet);
		avcodec_free_context(&videoDecoder);
		avcodec_free_context(&audioDecoder);
		closeInput(formatContext, ioContext);
		if (!_stopping)
		{
			report(PlaybackEvent::Stopped, "The FFmpeg transport stream ended");
		}
	}

	// Plays a media file read and demultiplexed by libavformat. Reading is
	// paced against the presentation clock, because the audio queue is
	// bounded and would otherwise drop audio decoded far ahead.
	void decodeFile(std::stop_token stop)
	{
		auto *formatContext = avformat_alloc_context();
		if (formatContext == nullptr)
		{
			report(PlaybackEvent::Error, "Unable to allocate FFmpeg input");
			return;
		}
		formatContext->interrupt_callback = {
			.callback = interrupt,
			.opaque = this
		};
		auto result = avformat_open_input(
			&formatContext, _filePath.c_str(), nullptr, nullptr);
		if (result < 0)
		{
			report(PlaybackEvent::Error,
				"FFmpeg could not open the file: " + ffmpegError(result));
			return;
		}
		result = avformat_find_stream_info(formatContext, nullptr);
		if (result < 0)
		{
			report(PlaybackEvent::Error,
				"FFmpeg could not identify the file streams: " + ffmpegError(result));
			avformat_close_input(&formatContext);
			return;
		}
		const auto startTime = formatContext->start_time != AV_NOPTS_VALUE
			? formatContext->start_time : 0;
		_fileStartTimeUs = av_rescale_q(startTime, AV_TIME_BASE_Q, AVRational {1, 1000000});
		const auto audioStreamForOrdinal = [formatContext](int ordinal)
		{
			auto current = 0;
			for (unsigned int index = 0; index < formatContext->nb_streams; ++index)
			{
				if (formatContext->streams[index]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO
					&& current++ == ordinal)
				{
					return static_cast<int>(index);
				}
			}
			return -1;
		};
		const auto audioOrdinal = [formatContext](int streamIndex)
		{
			auto ordinal = 0;
			for (int index = 0; index < streamIndex; ++index)
			{
				if (formatContext->streams[index]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
				{
					++ordinal;
				}
			}
			return ordinal;
		};
		auto videoStreamIndex = av_find_best_stream(
			formatContext, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
		// Cover art is an attached picture, not a video stream to play.
		if (videoStreamIndex >= 0
			&& (formatContext->streams[videoStreamIndex]->disposition
				& AV_DISPOSITION_ATTACHED_PIC) != 0)
		{
			videoStreamIndex = -1;
		}
		auto audioStreamIndex = _requestedAudioPid >= 0
			? audioStreamForOrdinal(_requestedAudioPid) : -1;
		if (audioStreamIndex < 0)
		{
			// Negative values are FFmpeg error codes; -1 means no audio.
			audioStreamIndex = std::max(-1, av_find_best_stream(
				formatContext, AVMEDIA_TYPE_AUDIO, -1, videoStreamIndex, nullptr, 0));
		}
		if (audioStreamIndex < 0 && videoStreamIndex < 0)
		{
			report(PlaybackEvent::Error,
				"The file has no audio or video stream to play");
			avformat_close_input(&formatContext);
			return;
		}
		for (unsigned int index = 0; index < formatContext->nb_streams; ++index)
		{
			if (static_cast<int>(index) != videoStreamIndex
				&& formatContext->streams[index]->codecpar->codec_type != AVMEDIA_TYPE_AUDIO)
			{
				formatContext->streams[index]->discard = AVDISCARD_ALL;
			}
		}
		if (_fileStartMilliseconds > 0)
		{
			const auto target = startTime + _fileStartMilliseconds * 1000;
			result = avformat_seek_file(formatContext, -1, INT64_MIN, target, target, 0);
			if (result < 0)
			{
				qCWarning(ffmpegPlaybackLog) << "Unable to seek the file to"
					<< _fileStartMilliseconds << "ms:" << ffmpegError(result).c_str();
			}
		}
		auto *videoDecoder = videoStreamIndex >= 0
			? openDecoder(formatContext->streams[videoStreamIndex]->codecpar, true)
			: nullptr;
		auto *audioDecoder = audioStreamIndex >= 0
			? openDecoder(formatContext->streams[audioStreamIndex]->codecpar, false)
			: nullptr;
		if ((videoStreamIndex >= 0 && videoDecoder == nullptr)
			|| (audioStreamIndex >= 0 && audioDecoder == nullptr))
		{
			report(PlaybackEvent::Error, "FFmpeg could not open the file decoders");
			avcodec_free_context(&videoDecoder);
			avcodec_free_context(&audioDecoder);
			avformat_close_input(&formatContext);
			return;
		}
		qCInfo(ffmpegPlaybackLog) << "File streams video" << videoStreamIndex
			<< "audio" << audioStreamIndex << "from" << _fileStartMilliseconds << "ms";
		report(PlaybackEvent::Playing, "Playing the file with FFmpeg");

		auto *packet = av_packet_alloc();
		auto *frame = av_frame_alloc();
		FFmpegAudioResampler resampler;
		const auto freePacket = [](AVPacket *value) { av_packet_free(&value); };
		using Packet = std::unique_ptr<AVPacket, decltype(freePacket)>;
		PlaybackWorkQueue<Packet> videoPackets;
		std::jthread videoWorker;
		if (videoDecoder)
		{
			const auto stream = *formatContext->streams[videoStreamIndex];
			videoWorker = std::jthread([&, stream](std::stop_token videoStop)
			{
				_videoStopToken = videoStop;
				auto *videoFrame = av_frame_alloc();
				auto *softwareVideoFrame = av_frame_alloc();
				FFmpegVideoFilter videoFilter;
				SwsContext *scaleContext = nullptr;
				while (auto next = videoPackets.take(videoStop))
				{
					decodeVideoPacket(*videoDecoder, **next, *videoFrame,
						*softwareVideoFrame, stream, videoFilter, scaleContext);
				}
				sws_freeContext(scaleContext);
				av_frame_free(&softwareVideoFrame);
				av_frame_free(&videoFrame);
			});
		}
		std::stop_callback stopVideo(stop, [&]() { videoWorker.request_stop(); });
		auto currentAudioOrdinal = audioStreamIndex >= 0 ? audioOrdinal(audioStreamIndex) : -1;
		std::optional<std::int64_t> firstPacketUs;
		std::int64_t lastVideoUs = std::numeric_limits<std::int64_t>::min();
		std::int64_t lastAudioUs = std::numeric_limits<std::int64_t>::min();
		auto reachedEnd = false;
		while (!_stopping && !stop.stop_requested())
		{
			result = av_read_frame(formatContext, packet);
			if (result < 0)
			{
				reachedEnd = true;
				break;
			}
			const auto requestedOrdinal = _requestedAudioPid.load();
			if (requestedOrdinal >= 0 && requestedOrdinal != currentAudioOrdinal)
			{
				const auto requestedIndex = audioStreamForOrdinal(requestedOrdinal);
				auto *requestedDecoder = requestedIndex >= 0
					? openDecoder(formatContext->streams[requestedIndex]->codecpar, false)
					: nullptr;
				if (requestedDecoder != nullptr)
				{
					avcodec_free_context(&audioDecoder);
					audioDecoder = requestedDecoder;
					audioStreamIndex = requestedIndex;
					currentAudioOrdinal = requestedOrdinal;
					resampler.reset();
					resetAudioAfterTrackChange();
					qCInfo(ffmpegPlaybackLog) << "Switched file audio to stream" << requestedIndex;
				}
				else
				{
					_requestedAudioPid = currentAudioOrdinal;
				}
			}
			const auto& stream = *formatContext->streams[packet->stream_index];
			const auto timestamp = packet->pts != AV_NOPTS_VALUE ? packet->pts : packet->dts;
			if (timestamp != AV_NOPTS_VALUE
				&& (packet->stream_index == videoStreamIndex
					|| packet->stream_index == audioStreamIndex))
			{
				const auto packetUs = av_rescale_q(
					timestamp, stream.time_base, AVRational {1, 1000000});
				if (!firstPacketUs)
				{
					firstPacketUs = packetUs;
				}
				(packet->stream_index == videoStreamIndex ? lastVideoUs : lastAudioUs) =
					std::max(packet->stream_index == videoStreamIndex ? lastVideoUs : lastAudioUs,
						packetUs);
				// Stay a bounded lead ahead of presentation.
				while (!_stopping && !stop.stop_requested())
				{
					const auto position = _timeline->position();
					const auto lead = position
						? packetUs - *position
						: packetUs - *firstPacketUs - FileStartupLeadUs;
					if (lead <= FileReadLeadUs)
					{
						break;
					}
					std::this_thread::sleep_for(std::chrono::milliseconds {10});
				}
			}
			if (packet->stream_index == videoStreamIndex)
			{
				Packet reference {av_packet_clone(packet)};
				if (!reference || !videoPackets.push(std::move(reference), packet->size, stop))
				{
					break;
				}
			}
			else if (packet->stream_index == audioStreamIndex)
			{
				decodeAudioPacket(*audioDecoder, *packet, *frame,
					*formatContext->streams[audioStreamIndex], resampler);
			}
			av_packet_unref(packet);
		}
		if (reachedEnd && !_stopping && videoDecoder)
		{
			// An empty packet drains the frames held by the video decoder.
			Packet drain {av_packet_alloc()};
			if (drain)
			{
				videoPackets.push(std::move(drain), 0, stop);
			}
		}
		if (reachedEnd && !_stopping)
		{
			// Report the end once the presentation has caught up with the
			// last decoded media, or has stopped advancing. A stream without
			// packets since the start position does not count.
			constexpr auto NoPacket = std::numeric_limits<std::int64_t>::min();
			std::optional<std::int64_t> lastMediaUs;
			for (const auto last : {videoStreamIndex >= 0 ? lastVideoUs : NoPacket,
				audioStreamIndex >= 0 ? lastAudioUs : NoPacket})
			{
				if (last != NoPacket)
				{
					lastMediaUs = std::min(lastMediaUs.value_or(last), last);
				}
			}
			const auto end = lastMediaUs.value_or(0) - 100'000;
			auto lastPosition = _timeline->position();
			auto lastProgress = std::chrono::steady_clock::now();
			while (lastMediaUs && !_stopping && !stop.stop_requested())
			{
				const auto position = _timeline->position();
				if (position && *position >= end)
				{
					break;
				}
				const auto now = std::chrono::steady_clock::now();
				if (position != lastPosition)
				{
					lastPosition = position;
					lastProgress = now;
				}
				else if (!_presentationHeld && now - lastProgress > std::chrono::seconds {1})
				{
					break;
				}
				std::this_thread::sleep_for(std::chrono::milliseconds {20});
			}
		}
		videoPackets.close();
		videoWorker.request_stop();
		if (videoWorker.joinable())
		{
			videoWorker.join();
		}
		av_frame_free(&frame);
		av_packet_free(&packet);
		avcodec_free_context(&videoDecoder);
		avcodec_free_context(&audioDecoder);
		avformat_close_input(&formatContext);
		if (!_stopping)
		{
			report(reachedEnd ? PlaybackEvent::EndOfStream : PlaybackEvent::Stopped,
				reachedEnd ? "End of the file" : "The FFmpeg file input stopped");
		}
	}

	void decodeVideoPacket(
		AVCodecContext& decoder,
		const AVPacket& packet,
		AVFrame& frame,
		AVFrame& softwareFrame,
		const AVStream& stream,
		FFmpegVideoFilter& filter,
		SwsContext *&scaleContext)
	{
		if (avcodec_send_packet(&decoder, &packet) < 0)
		{
			return;
		}
		while (avcodec_receive_frame(&decoder, &frame) >= 0)
		{
			const auto hardwareDecoded = frame.hw_frames_ctx != nullptr;
			if (_videoFrames && _videoFrames->gpuAvailable()
				&& _videoFrames->hardwareImportAvailable()
				&& filter.canImportHardwareFrame(frame))
			{
				recordDecodedVideoFrame(frame, stream, hardwareDecoded);
				presentVideoFrame(frame, scaleContext, stream.time_base);
				av_frame_unref(&frame);
				continue;
			}
			AVFrame *decodedFrame = &frame;
			if (hardwareDecoded)
			{
				av_frame_unref(&softwareFrame);
				const auto transferResult = av_hwframe_transfer_data(
					&softwareFrame,
					&frame,
					0);
				if (transferResult < 0)
				{
					qCWarning(ffmpegPlaybackLog)
						<< "Unable to transfer a hardware-decoded video frame:"
						<< ffmpegError(transferResult);
					av_frame_unref(&frame);
					continue;
				}
				av_frame_copy_props(&softwareFrame, &frame);
				decodedFrame = &softwareFrame;
			}
			if ((decodedFrame->flags & AV_FRAME_FLAG_CORRUPT) != 0)
			{
				av_frame_unref(&softwareFrame);
				av_frame_unref(&frame);
				continue;
			}
			recordDecodedVideoFrame(
				*decodedFrame,
				stream,
				hardwareDecoded);
			const auto interlaced =
				(decodedFrame->flags & AV_FRAME_FLAG_INTERLACED) != 0;
			if (filter.graph != nullptr && !filter.matches(*decodedFrame, stream.time_base))
			{
				filter.reset();
			}
			if (!filter.scanTypeLogged)
			{
				qCInfo(ffmpegPlaybackLog)
					<< "Decoded video is"
					<< (interlaced ? "interlaced" : "progressive");
				filter.scanTypeLogged = true;
			}
			if (interlaced
				&& filter.graph == nullptr
				&& !initializeFFmpegVideoFilter(
					filter,
					*decodedFrame,
					stream.time_base))
			{
				qCWarning(ffmpegPlaybackLog)
					<< "Unable to initialize FFmpeg YADIF filter";
			}
			if (filter.source != nullptr
				&& av_buffersrc_add_frame_flags(
					filter.source,
					decodedFrame,
					AV_BUFFERSRC_FLAG_KEEP_REF) >= 0)
			{
				auto *filteredFrame = av_frame_alloc();
				const auto filteredTimeBase =
					av_buffersink_get_time_base(filter.sink);
				while (av_buffersink_get_frame(filter.sink, filteredFrame) >= 0)
				{
					presentVideoFrame(
						*filteredFrame,
						scaleContext,
						filteredTimeBase);
					av_frame_unref(filteredFrame);
				}
				av_frame_free(&filteredFrame);
			}
			else
			{
				presentVideoFrame(
					*decodedFrame,
					scaleContext,
					stream.time_base);
			}
			av_frame_unref(&softwareFrame);
			av_frame_unref(&frame);
		}
	}

	void presentVideoFrame(
		const AVFrame& frame,
		SwsContext *&scaleContext,
		AVRational timeBase)
	{
		if (_presentationHeld || (_previewOnly && _firstVideoFramePresented.load()))
		{
			return;
		}
		const auto presentationDelay =
			videoPresentationDelay(frame, timeBase);
		const auto presentationTarget = std::chrono::steady_clock::now()
			+ presentationDelay;
		const auto timestamped = frame.pts != AV_NOPTS_VALUE && timeBase.num > 0 && timeBase.den > 0;
		const auto timestamp = timestamped
			? av_rescale_q(frame.pts, timeBase, AVRational {1, 1000000}) : 0;
		if (_stopping)
		{
			return;
		}
#ifdef OPENTV_HAS_GPU_VIDEO
		if (_videoFrames && _videoFrames->gpuAvailable())
		{
			auto *reference = av_frame_clone(&frame);
			if (reference == nullptr)
			{
				return;
			}
			const auto pixelFormat = frame.hw_frames_ctx != nullptr
				? reinterpret_cast<AVHWFramesContext *>(frame.hw_frames_ctx->data)->sw_format
				: static_cast<AVPixelFormat>(frame.format);
			const auto bytes = av_image_get_buffer_size(pixelFormat, frame.width, frame.height, 64);
			const auto aspectRatio = frameDisplayAspectRatio(frame);
			VideoFrameQueue::Frame pending {{}, aspectRatio, presentationTarget,
				_sessionActive, _presentationActive.load()};
			pending.nativeFrame = std::shared_ptr<AVFrame>(reference, [](AVFrame *value)
			{
				av_frame_free(&value);
			});
			pending.timeline = timestamped ? _timeline : nullptr;
			pending.timestamp = timestamp;
			if (_previewFirstFrame && !_firstVideoFramePresented.load())
			{
				pending.timeline.reset();
				pending.target = std::chrono::steady_clock::now();
			}
			pending.nativeBytes = bytes > 0 ? bytes
				: static_cast<qsizetype>(frame.width) * frame.height * 8;
			if (_presentationHeld)
			{
				return;
			}
			_videoFrames->appendWait(std::move(pending), _videoStopToken);
			{
				const std::scoped_lock lock {_diagnosticsMutex};
				_diagnostics.renderingPath = frame.hw_frames_ctx
					? "VAAPI/DRM frame import to libplacebo OpenGL (pending validation)"
					: "Native video planes uploaded to libplacebo OpenGL";
			}
			reportFirstVideoFrame(aspectRatio);
			return;
		}
#endif
		// The render thread can disable GPU rendering while this frame is in flight.
		// Never pass hardware surface handles to the software scaler.
		if (frame.hw_frames_ctx != nullptr)
		{
			return;
		}
		scaleContext = sws_getCachedContext(
			scaleContext,
			frame.width,
			frame.height,
			static_cast<AVPixelFormat>(frame.format),
			frame.width,
			frame.height,
			AV_PIX_FMT_BGRA,
			SWS_BILINEAR,
			nullptr,
			nullptr,
			nullptr);
		if (scaleContext == nullptr)
		{
			return;
		}
		QImage image(
			frame.width,
			frame.height,
			QImage::Format_ARGB32);
		std::uint8_t *destination[] {image.bits(), nullptr, nullptr, nullptr};
		const int destinationLines[] {
			static_cast<int>(image.bytesPerLine()),
			0,
			0,
			0
		};
		sws_scale(
			scaleContext,
			frame.data,
			frame.linesize,
			0,
			frame.height,
			destination,
			destinationLines);
		const auto displayAspectRatio = frameDisplayAspectRatio(frame);
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics.renderingPath = "System memory BGRA to Qt Quick texture (fallback)";
		}
		if (_videoFrames)
		{
			VideoFrameQueue::Frame pending {std::move(image), displayAspectRatio,
				presentationTarget, _sessionActive, _presentationActive.load()};
			pending.timeline = timestamped ? _timeline : nullptr;
			pending.timestamp = timestamp;
			if (_previewFirstFrame && !_firstVideoFramePresented.load())
			{
				pending.timeline.reset();
				pending.target = std::chrono::steady_clock::now();
			}
			if (_presentationHeld)
			{
				return;
			}
			_videoFrames->appendWait(std::move(pending), _videoStopToken);
		}

		reportFirstVideoFrame(displayAspectRatio);
	}

	static qreal frameDisplayAspectRatio(const AVFrame& frame)
	{
		const auto pixelAspect = frame.sample_aspect_ratio.num > 0
			&& frame.sample_aspect_ratio.den > 0
			? av_q2d(frame.sample_aspect_ratio) : 1.0;
		return static_cast<qreal>(frame.width) / frame.height * pixelAspect;
	}

	void reportFirstVideoFrame(qreal displayAspectRatio)
	{
		if (_firstVideoFramePresented.load()
			&& displayAspectRatio > 0.0
			&& std::abs(displayAspectRatio - _reportedDisplayAspectRatio) > 0.01)
		{
			_reportedDisplayAspectRatio = displayAspectRatio;
			report(
				PlaybackEvent::VideoAspectRatioChanged,
				"Video aspect ratio changed",
				displayAspectRatio);
			return;
		}
		if (!_firstVideoFramePresented.exchange(true))
		{
			_reportedDisplayAspectRatio = displayAspectRatio;
			_videoReady = true;
			report(
				PlaybackEvent::VideoReady,
			"Playing live television with FFmpeg",
				displayAspectRatio);
		}
	}

		void presentSubtitleCue(
			SubtitleCue cue,
			std::int64_t presentationTimestampMicroseconds,
			std::uint64_t subtitleRevision)
		{
			if (_subtitleItem == nullptr)
			{
				return;
			}
			if (presentationTimestampMicroseconds > 0 && !_timeline->position())
			{
				const std::scoped_lock lock {_subtitleMutex};
				if (!_timeline->position())
				{
					_pendingSubtitleCues.emplace_back(std::move(cue), subtitleRevision);
					return;
				}
			}
			auto delayMilliseconds = cue.startMilliseconds;
			if (_timeline->position())
			{
				const auto target = _timeline->deadline(presentationTimestampMicroseconds
					+ static_cast<std::int64_t>(cue.startMilliseconds) * 1000);
				delayMilliseconds = static_cast<int>(std::clamp<std::int64_t>(
					std::chrono::ceil<std::chrono::milliseconds>(
						target - PlaybackTimeline::Clock::now()).count(), 0, 10'000));
			}
			const QPointer item {_subtitleItem};
			const auto presentationActive = _presentationActive.load();
			const auto sessionActive = _sessionActive;
			const auto presentationRevision = _subtitlePresentationRevision;
			QTimer::singleShot(
				delayMilliseconds,
				Qt::PreciseTimer,
				item,
				[item,
				 presentationActive,
				 sessionActive,
				 presentationRevision,
				 subtitleRevision,
				 cue = std::move(cue)]() mutable
				{
					if (item != nullptr
						&& sessionActive && *sessionActive
						&& presentationActive
						&& *presentationActive
						&& presentationRevision
						&& presentationRevision->load() == subtitleRevision)
					{
						item->showCue(std::move(cue));
					}
				});
		}

		[[nodiscard]] std::optional<std::int64_t>
		currentVideoPresentationTimestamp() const
		{
			return _timeline ? _timeline->position() : std::nullopt;
		}

		void presentSubtitleSelection(
			SubtitleStreamSelectionResult selection,
			std::uint64_t subtitleRevision)
		{
			if (selection.currentCue && _subtitleItem != nullptr)
			{
				_subtitleItem->showCue(std::move(*selection.currentCue));
			}
			for (auto& cue : selection.futureCues)
			{
				const auto timestamp = cue.presentationTimestampMicroseconds;
				presentSubtitleCue(
					std::move(cue),
					timestamp,
					subtitleRevision);
			}
		}

		void processSubtitleTransportStream(
			std::span<const std::byte> transportStream)
		{
			SubtitleStreamPushResult result;
			std::uint64_t subtitleRevision = 0;
			{
				const std::scoped_lock lock {_subtitleMutex};
				subtitleRevision = _subtitlePresentationRevision
					? _subtitlePresentationRevision->load()
					: 0;
				result = _subtitleEngine.push(
					transportStream,
					currentVideoPresentationTimestamp().value_or(0));
			}
			reportSubtitleAvailability(result.newlyAvailableStreams);
			for (auto& cue : result.selectedCues)
			{
				const auto timestamp = cue.presentationTimestampMicroseconds;
				presentSubtitleCue(
					std::move(cue),
					timestamp,
					subtitleRevision);
			}
		}

	[[nodiscard]] std::chrono::microseconds videoPresentationDelay(
		const AVFrame& frame, AVRational timeBase)
	{
		if (frame.pts == AV_NOPTS_VALUE || timeBase.num <= 0 || timeBase.den <= 0)
		{
			return {};
		}
		const auto now = std::chrono::steady_clock::now();
		const auto timestamp = av_rescale_q(frame.pts, timeBase, AVRational {1, 1000000});
		if (_firstVideoTimestamp == AV_NOPTS_VALUE)
		{
			_firstVideoTimestamp = frame.pts;
			_firstVideoTimestampUs = timestamp;
			_timeline->start(timestamp, now
				+ (_storedInputAhead ? StoredPlaybackStartupLatency : PlaybackStartupLatency));
			presentPendingSubtitleCues();
		}
		return std::chrono::duration_cast<std::chrono::microseconds>(
			std::max(_timeline->deadline(timestamp) - now,
				std::chrono::steady_clock::duration::zero()));
	}

	void presentPendingSubtitleCues()
	{
		std::vector<std::pair<SubtitleCue, std::uint64_t>> pendingCues;
		{
			const std::scoped_lock lock {_subtitleMutex};
			pendingCues.swap(_pendingSubtitleCues);
		}
		for (auto& [cue, revision] : pendingCues)
		{
			const auto cueTimestamp = cue.presentationTimestampMicroseconds;
			presentSubtitleCue(
				std::move(cue),
				cueTimestamp,
				revision);
		}
	}

	void decodeAudioPacket(
		AVCodecContext& decoder,
		const AVPacket& packet,
		AVFrame& frame,
		const AVStream& stream,
		FFmpegAudioResampler& resampler)
	{
		if (avcodec_send_packet(&decoder, &packet) < 0)
		{
			return;
		}
		while (avcodec_receive_frame(&decoder, &frame) >= 0)
		{
			recordDecodedAudioFrame(frame);
			auto *resampleContext = resampler.configure(frame, AudioSampleRate);
			if (resampleContext == nullptr)
			{
				av_frame_unref(&frame);
				continue;
			}
			const auto outputSamples = static_cast<int>(av_rescale_rnd(
				swr_get_delay(resampleContext, frame.sample_rate)
					+ frame.nb_samples,
				AudioSampleRate,
				frame.sample_rate,
				AV_ROUND_UP));
			QByteArray pcm(
				outputSamples * AudioChannels
					* static_cast<int>(sizeof(std::int16_t)),
				Qt::Uninitialized);
			std::uint8_t *output[] {
				reinterpret_cast<std::uint8_t *>(pcm.data())
			};
			const auto samples = swr_convert(
				resampleContext,
				output,
				outputSamples,
				const_cast<const std::uint8_t **>(frame.extended_data),
				frame.nb_samples);
			if (samples > 0)
			{
				pcm.resize(
					samples * AudioChannels
						* static_cast<int>(sizeof(std::int16_t)));
				const auto timestamp = frame.best_effort_timestamp
					!= AV_NOPTS_VALUE
					? frame.best_effort_timestamp
					: frame.pts;
				const auto timestampUs = timestamp != AV_NOPTS_VALUE
					? av_rescale_q(timestamp, stream.time_base, AVRational {1, 1000000})
					: static_cast<std::int64_t>(AV_NOPTS_VALUE);
				if (_audioDevice && _expectsVideo && !_firstVideoFramePresented)
				{
					holdEarlyAudio(timestampUs, std::move(pcm));
				}
				else if (_audioDevice)
				{
					releaseEarlyAudio();
					appendDecodedAudio(timestampUs, std::move(pcm));
				}
			}
			av_frame_unref(&frame);
		}
	}

	// Audio decoded before the first picture is held: the stream carries
	// audio ahead of video, so the audio that belongs with the first picture
	// arrives before it. Once the picture fixes where playback starts, the
	// held audio from that time on is played.
	void holdEarlyAudio(std::int64_t timestampUs, QByteArray pcm)
	{
		if (timestampUs == AV_NOPTS_VALUE)
		{
			return;
		}
		_earlyAudioBytes += pcm.size();
		_earlyAudio.push_back({timestampUs, std::move(pcm)});
		while (_earlyAudioBytes > MaximumEarlyAudioBytes && !_earlyAudio.empty())
		{
			_earlyAudioBytes -= _earlyAudio.front().pcm.size();
			_earlyAudio.pop_front();
		}
	}

	void releaseEarlyAudio()
	{
		if (_earlyAudio.empty())
		{
			return;
		}
		const auto startUs = _firstVideoTimestampUs.load();
		auto held = std::move(_earlyAudio);
		_earlyAudio.clear();
		_earlyAudioBytes = 0;
		for (auto& [timestampUs, pcm] : held)
		{
			if (startUs != AV_NOPTS_VALUE && timestampUs < startUs)
			{
				// Drop what lies before the first picture, to the sample.
				constexpr qint64 FrameBytes = AudioChannels * sizeof(std::int16_t);
				const auto skip = (startUs - timestampUs) * AudioBytesPerSecond
					/ 1'000'000 / FrameBytes * FrameBytes;
				if (skip >= pcm.size())
				{
					continue;
				}
				pcm.remove(0, static_cast<qsizetype>(skip));
				timestampUs += skip * 1'000'000 / AudioBytesPerSecond;
			}
			appendDecodedAudio(timestampUs, std::move(pcm));
		}
	}

	void appendDecodedAudio(std::int64_t timestampUs, QByteArray pcm)
	{
		auto expectedTimestamp = static_cast<std::int64_t>(AV_NOPTS_VALUE);
		if (timestampUs != AV_NOPTS_VALUE)
		{
			handleAudioTimestampGap(timestampUs, pcm);
			_nextAudioTimestampUs = timestampUs
				+ pcm.size() * 1'000'000 / AudioBytesPerSecond;
			if (_audioBufferTimestampUs.compare_exchange_strong(
					expectedTimestamp,
					timestampUs))
			{
				alignPlaybackStartup(timestampUs);
			}
		}
		const auto dropped = _audioDevice->append(std::move(pcm));
		if (dropped > 0)
		{
			// The queue's first sample is now later; keep the start
			// timestamp in step so the audio clock stays correct.
			auto origin = _audioBufferTimestampUs.load();
			while (origin != AV_NOPTS_VALUE
				&& !_audioBufferTimestampUs.compare_exchange_weak(origin,
					origin + dropped * 1'000'000 / AudioBytesPerSecond))
			{
			}
			qCWarning(ffmpegPlaybackLog)
				<< "Service" << _serviceId << "dropped"
				<< dropped * 1000 / AudioBytesPerSecond
				<< "ms of queued audio that was not played in time";
		}
		if (!_audioReady)
		{
			_audioReady = true;
			report(
				PlaybackEvent::AudioReady,
				_expectsVideo
					? "FFmpeg audio is ready"
					: "Playing live radio with FFmpeg");
		}
	}

	// The audio clock counts submitted PCM from its first timestamp, so audio
	// missing from the stream must not disappear from the clock. Lost frames,
	// for example during a descrambling outage or after continuity errors,
	// would otherwise leave video late by the missing duration.
	void handleAudioTimestampGap(std::int64_t timestampUs, QByteArray& pcm)
	{
		if (_nextAudioTimestampUs == AV_NOPTS_VALUE
			|| _audioBufferTimestampUs.load() == AV_NOPTS_VALUE)
		{
			return;
		}
		const auto gapUs = timestampUs - _nextAudioTimestampUs;
		if (gapUs > AudioSilenceFillMaximumUs || gapUs < -AudioResynchronizeOverlapUs)
		{
			// A long outage or a timestamp discontinuity: restart the output
			// from this frame so the timeline is anchored to the new timestamps.
			qCInfo(ffmpegPlaybackLog)
				<< "Service" << _serviceId
				<< "resynchronizing audio after a timestamp gap of"
				<< gapUs / 1000 << "ms";
			{
				const std::scoped_lock lock {_diagnosticsMutex};
				++_diagnostics.audioTimestampJumps;
				_diagnostics.lastAudioTimestampJumpMilliseconds =
					static_cast<double>(gapUs) / 1000.0;
			}
			resetAudioAfterTrackChange();
			// The old timeline mapping does not apply to the new timestamps.
			// Re-anchor it so audio starts after its normal prebuffer instead
			// of waiting for the length of the gap.
			_timeline->rebase(timestampUs,
				PlaybackTimeline::Clock::now() + AudioResynchronizationLatency);
			return;
		}
		if (gapUs > AudioSilenceFillMinimumUs)
		{
			// Short losses are filled with silence so the clock stays aligned.
			const auto samples = av_rescale(gapUs, AudioSampleRate, 1'000'000);
			QByteArray silence(
				static_cast<qsizetype>(samples) * AudioChannels
					* static_cast<qsizetype>(sizeof(std::int16_t)),
				'\0');
			pcm.prepend(silence);
			const std::scoped_lock lock {_diagnosticsMutex};
			++_diagnostics.audioGapBuffers;
		}
	}

	void alignPlaybackStartup(std::int64_t audioTimestampUs)
	{
		if (!_expectsVideo || _audioStartupAligned.exchange(true))
		{
			return;
		}
		if (!_timeline->position())
		{
			return;
		}
		const auto minimumTarget = PlaybackTimeline::Clock::now() + std::chrono::milliseconds {150};
		const auto additionalDelay = minimumTarget - _timeline->deadline(audioTimestampUs);
		if (additionalDelay <= PlaybackTimeline::Clock::duration::zero())
		{
			return;
		}
		_timeline->delayStartup(additionalDelay);
		qCInfo(ffmpegPlaybackLog)
			<< "Extended playback startup by"
			<< std::chrono::duration_cast<std::chrono::milliseconds>(additionalDelay).count()
			<< "milliseconds for initial A/V alignment";
	}

	// Creates an output on a device, on the calling thread.
	[[nodiscard]] std::unique_ptr<QAudioSink> createAudioSink(const QAudioDevice& device)
	{
		auto sink = std::make_unique<QAudioSink>(device, _audioFormat);
		sink->setBufferSize(static_cast<qsizetype>(AudioSinkBufferBytes));
		sink->setVolume(_previewOnly || _presentationHeld ? 0.0 : _volume);
		_audioSinkBufferSize = sink->bufferSize();
		_audioSinkState = QtAudio::StoppedState;
		_audioOutputId = device.id();
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics.audioOutput =
				device.description().toStdString() + " via Qt audio output";
		}
		QObject::connect(
			sink.get(),
			&QAudioSink::stateChanged,
			sink.get(),
			[this, audioSink = sink.get()](QtAudio::State state)
			{
				const auto error = audioSink->error();
				const auto previousState = _audioSinkState.exchange(state);
				_audioSinkBufferSize = audioSink->bufferSize();
				_audioSinkBytesFree = audioSink->bytesFree();
				if (state == previousState && error == QtAudio::NoError)
				{
					return;
				}
				if (error == QtAudio::NoError)
				{
					qCDebug(ffmpegPlaybackLog)
						<< "Audio output state" << audioStateName(state);
					return;
				}
				qCWarning(ffmpegPlaybackLog)
					<< "Audio output state" << audioStateName(state)
					<< "error" << error
					<< "with" << _audioDevice->bufferedBytes()
					<< "PCM bytes queued and" << audioSink->bytesFree()
					<< "of" << audioSink->bufferSize()
					<< "device bytes free";
#if QT_VERSION < QT_VERSION_CHECK(6, 11, 0)
				// Earlier Qt versions can report a temporary lack of samples.
				if (error == QtAudio::UnderrunError)
				{
					return;
				}
#endif
				if (!_audioReopenScheduled)
				{
					_audioReopenScheduled = true;
					QTimer::singleShot(AudioReopenDelay, _audioWriteTimer.get(), [this]()
						{
							reopenAudioOutput("the audio output failed");
						});
				}
			});
		return sink;
	}

	// The output was opened on the default device at session start. Follow
	// the user's choice of a new default device.
	void followDefaultAudioOutput()
	{
		const auto device = QMediaDevices::defaultAudioOutput();
		if (!_stopping && !device.isNull() && device.id() != _audioOutputId)
		{
			reopenAudioOutput("the default audio output changed");
		}
	}

	// Replaces the output on the audio thread. Like a track change, queued
	// audio is dropped and the clock released; the next decoded audio starts
	// the new output aligned to the video.
	void reopenAudioOutput(const char *reason)
	{
		Q_ASSERT(QThread::currentThread() == _audioWriteTimer->thread());
		_audioReopenScheduled = false;
		if (_stopping)
		{
			return;
		}
		const auto device = QMediaDevices::defaultAudioOutput();
		if (device.isNull() || !device.isFormatSupported(_audioFormat))
		{
			qCWarning(ffmpegPlaybackLog)
				<< "No usable audio output after" << reason << "; video continues without audio";
			return;
		}
		qCInfo(ffmpegPlaybackLog)
			<< "Reopening audio output on" << device.description() << "because" << reason;
		_audioState->reset([this]()
			{
				_audioSink->reset();
				_audioBufferTimestampUs = AV_NOPTS_VALUE;
				_audioDevice->clear();
			});
		_audioSink = createAudioSink(device);
	}

	void startAudioOutputWhenBuffered()
	{
		Q_ASSERT(QThread::currentThread() == _audioWriteTimer->thread());
		if (_stopping || _audioDevice == nullptr
			|| _audioDevice->bufferedBytes() < AudioPrebufferBytes)
		{
			return;
		}
		const auto requestedStart = _audioState->requestStart();
		if (!requestedStart)
		{
			return;
		}
		const auto startRevision = *requestedStart;
		auto *audioDevice = _audioDevice.get();
		int startDelayMilliseconds = 0;
		if (_expectsVideo)
		{
			const auto videoTimestampUs = _timeline->position();
			const auto audioTimestampUs = _audioBufferTimestampUs.load();
			if (videoTimestampUs && audioTimestampUs != AV_NOPTS_VALUE)
			{
				const auto targetNanoseconds =
					std::chrono::duration_cast<std::chrono::nanoseconds>(
						_timeline->deadline(audioTimestampUs).time_since_epoch()).count();
				const auto nowNanoseconds =
					std::chrono::duration_cast<std::chrono::nanoseconds>(
						PlaybackTimeline::Clock::now().time_since_epoch()).count();
				if (targetNanoseconds > nowNanoseconds)
				{
					const auto delayNanoseconds =
						targetNanoseconds - nowNanoseconds;
					if (delayNanoseconds <= 10'000'000'000LL)
					{
						startDelayMilliseconds = static_cast<int>(
							(delayNanoseconds + 999'999) / 1'000'000);
					}
				}
				else
				{
					const auto lateNanoseconds =
						nowNanoseconds - targetNanoseconds;
					auto bytesToDiscard =
						lateNanoseconds * AudioBytesPerSecond
						/ 1'000'000'000;
					const auto sampleFrameBytes =
						AudioChannels
						* static_cast<qint64>(sizeof(std::int16_t));
					bytesToDiscard -=
						bytesToDiscard % sampleFrameBytes;
					if (audioDevice->bufferedBytes()
						< bytesToDiscard + AudioPrebufferBytes / 2)
					{
						_audioState->retryStart();
						return;
					}
					audioDevice->discard(bytesToDiscard);
					_audioBufferTimestampUs.fetch_add(bytesToDiscard * 1'000'000 / AudioBytesPerSecond);
				}
				qCInfo(ffmpegPlaybackLog)
					<< "Audio timestamp relative to playback clock"
					<< audioTimestampUs - *videoTimestampUs
					<< "microseconds; audio start delay"
					<< startDelayMilliseconds << "milliseconds";
			}
		}
		if (audioDevice->bufferedBytes() < AudioPrebufferBytes / 2)
		{
			_audioState->retryStart();
			return;
		}
		QTimer::singleShot(
			startDelayMilliseconds,
			Qt::PreciseTimer,
			audioDevice,
			[this, audioDevice, startRevision]()
			{
				if (!_stopping
					&& _audioSink != nullptr
					&& _audioDevice.get() == audioDevice
					&& _audioState->acceptsStart(startRevision))
				{
					if (audioDevice->bufferedBytes() < AudioPrebufferBytes / 2)
					{
						_audioState->retryStart();
						return;
					}
					if (_audioSink->state() != QtAudio::StoppedState)
					{
						_audioSink->stop();
					}
					qCInfo(ffmpegPlaybackLog)
						<< "Starting audio output with"
						<< audioDevice->bufferedBytes()
						<< "buffered bytes";
					++_audioSinkStarts;
					auto* output = _audioSink->start();
					const auto timestamp = _audioBufferTimestampUs.load();
					_audioState->started(output, timestamp != AV_NOPTS_VALUE
						? std::optional<std::int64_t> {timestamp} : std::nullopt);
					if (output == nullptr)
					{
						return;
					}
					writeAudioOutput();
				}
			});
	}

	void writeAudioOutput()
	{
		Q_ASSERT(QThread::currentThread() == _audioWriteTimer->thread());
		if (_stopping)
		{
			return;
		}
		_audioState->write(*_audioDevice, _audioSink->bytesFree(), _audioDevice->droppedBytes());
		_audioSinkBytesFree = _audioSink->bytesFree();
		const auto processed = _audioSink->processedUSecs();
		_audioState->updateClock(processed);
		_audioProcessedUs = processed;
		_audioWrittenUs = _audioState->writtenMicroseconds();
		_audioClockOrigin = _audioState->origin().value_or(AV_NOPTS_VALUE);
	}

	void resetAudioAfterTrackChange()
	{
		_nextAudioTimestampUs = AV_NOPTS_VALUE;
		_audioReady = false;
		_audioStartupAligned = false;
		// Only the decode worker waits. Stop joins it before stopping the audio
		// event loop, so reset can finish without involving or blocking the GUI.
		QMetaObject::invokeMethod(_audioWriteTimer.get(), [this]()
			{
				_audioState->reset([this]()
					{
						_audioSink->reset();
						_audioDevice->clear();
						_audioBufferTimestampUs = AV_NOPTS_VALUE;
					});
			}, Qt::BlockingQueuedConnection);
	}

	void closeInput(
		AVFormatContext *formatContext,
		AVIOContext *ioContext)
	{
		avformat_close_input(&formatContext);
		if (ioContext != nullptr)
		{
			// FFmpeg may replace the original buffer while probing the stream.
			av_freep(&ioContext->buffer);
		}
		avio_context_free(&ioContext);
	}

	void report(
		PlaybackEvent event,
		std::string message,
		double videoAspectRatio = 0.0)
	{
		if (_eventCallback)
		{
			_eventCallback(
				event,
				std::move(message),
				videoAspectRatio);
		}
	}

	void reportSubtitleAvailability(
		std::span<const PlaybackSubtitleSelection> streams)
	{
		if (!_subtitleAvailabilityCallback)
		{
			return;
		}
		for (const auto& stream : streams)
		{
			_subtitleAvailabilityCallback(stream);
		}
	}

	TransportStreamBuffer _input;
	TransportStreamPidFilter _pidFilter;
	mutable std::mutex _diagnosticsMutex;
	PlaybackDiagnostics _diagnostics;
	std::jthread _worker;
	std::stop_token _videoStopToken;
	std::unique_ptr<PcmAudioDevice> _audioDevice;
	std::unique_ptr<QAudioSink> _audioSink;
	// Watches for a new default output; signals reach the audio thread.
	std::unique_ptr<QMediaDevices> _mediaDevices;
	QAudioFormat _audioFormat;
	// Audio-thread state for replacing the output.
	QByteArray _audioOutputId;
	bool _audioReopenScheduled {};
	static constexpr std::chrono::milliseconds AudioReopenDelay {1000};
	std::unique_ptr<QTimer> _audioWriteTimer;
	std::unique_ptr<QThread> _audioThread;
	std::unique_ptr<PlaybackAudioState> _audioState;
	QPointer<FfmpegVideoItem> _videoItem;
	std::shared_ptr<VideoFrameQueue> _videoFrames;
	QPointer<SubtitleItem> _subtitleItem;
	SubtitleStreamEngine _subtitleEngine;
	mutable std::mutex _subtitleMutex;
	std::vector<std::pair<SubtitleCue, std::uint64_t>> _pendingSubtitleCues;
	PlaybackEventCallback _eventCallback;
	PlaybackSubtitleAvailabilityCallback _subtitleAvailabilityCallback;
	std::atomic_bool _stopping {true};
	std::atomic_bool _audioStartupAligned {};
	std::atomic_uint64_t _audioSinkStarts {};
	std::atomic<QtAudio::State> _audioSinkState {QtAudio::StoppedState};
	std::atomic<qsizetype> _audioSinkBufferSize {};
	std::atomic<qint64> _audioSinkBytesFree {};
	std::atomic_bool _firstVideoFramePresented {};
	// A/V diagnostics written by the audio thread.
	std::atomic<std::int64_t> _audioProcessedUs {};
	std::atomic<std::int64_t> _audioWrittenUs {};
	std::atomic<std::int64_t> _audioClockOrigin {AV_NOPTS_VALUE};
	// Expected timestamp of the next decoded audio frame; decode worker only.
	std::int64_t _nextAudioTimestampUs {AV_NOPTS_VALUE};
	// Written only by the video worker after session start.
	qreal _reportedDisplayAspectRatio {};

	std::shared_ptr<std::atomic_bool> _sessionActive;
	std::atomic<std::shared_ptr<std::atomic_bool>> _presentationActive;
	std::shared_ptr<std::atomic_uint64_t> _subtitlePresentationRevision;
	std::atomic<std::int64_t> _audioBufferTimestampUs {
		AV_NOPTS_VALUE
	};
	std::shared_ptr<PlaybackTimeline> _timeline;
	bool _previewFirstFrame {};
	bool _storedInputAhead {};
	bool _previewOnly {};
	std::atomic<bool> _presentationHeld {};
	std::int64_t _firstVideoTimestamp {AV_NOPTS_VALUE};
	std::atomic<std::int64_t> _firstVideoTimestampUs {AV_NOPTS_VALUE};
	struct EarlyAudio
	{
		std::int64_t timestampUs {};
		QByteArray pcm;
	};
	// Decoded audio held until the first picture; used by the audio thread.
	std::deque<EarlyAudio> _earlyAudio;
	qsizetype _earlyAudioBytes {};
	int _serviceId {};
	std::string _filePath;
	std::int64_t _fileStartMilliseconds {};
	std::atomic<std::int64_t> _fileStartTimeUs {};
	static constexpr std::int64_t FileReadLeadUs = 1'500'000;
	static constexpr std::int64_t FileStartupLeadUs = 2'000'000;
	std::atomic_int _requestedAudioPid {-1};
	std::vector<int> _audioPids;
	double _volume {0.7};
	bool _expectsVideo {true};
	bool _videoReady {};
	bool _audioReady {};
	HardwareDecoderPreference _hardwareDecoderPreference;
};
#else
class FFmpegPlaybackBackend::Impl
{
public:
	[[nodiscard]] bool start(
		const PlaybackServiceSelection&,
		FfmpegVideoItem *,
		SubtitleItem *,
		PlaybackEventCallback eventCallback,
		PlaybackSubtitleAvailabilityCallback)
	{
		if (eventCallback)
		{
			eventCallback(
				PlaybackEvent::Error,
				"FFmpeg playback is unavailable in this build",
				0.0);
		}
		return false;
	}

	void push(std::span<const std::byte>)
	{
	}
	std::size_t inputCapacity() const { return 0; }

	[[nodiscard]] bool selectAudioPid(int)
	{
		return false;
	}

	[[nodiscard]] bool selectSubtitleStream(
		std::optional<PlaybackSubtitleSelection>)
	{
		return false;
	}

	void setSubtitleStreams(
		std::span<const PlaybackSubtitleSelection>)
	{
	}

	[[nodiscard]] PlaybackDiagnostics diagnostics() const
	{
		return {
			.backend = "FFmpeg"
		};
	}

	void setHardwareDecoderPreference(const HardwareDecoderPreference&)
	{
	}

	void setVolume(double)
	{
	}

	void holdPresentation()
	{
	}

	void injectAudioOutputFailure()
	{
	}

	[[nodiscard]] std::optional<std::int64_t> mediaPositionMilliseconds() const
	{
		return std::nullopt;
	}

	void stop()
	{
	}
};
#endif

FFmpegPlaybackBackend::FFmpegPlaybackBackend()
	: _impl(std::make_unique<Impl>())
{
#ifdef OPENTV_HAS_FFMPEG
	configureFfmpegLogging();
#endif
}

FFmpegPlaybackBackend::~FFmpegPlaybackBackend() = default;

bool FFmpegPlaybackBackend::start(
	const PlaybackServiceSelection& service,
	PlaybackEventCallback eventCallback,
	PlaybackSubtitleAvailabilityCallback subtitleAvailabilityCallback)
{
	return _impl->start(
		service,
		_videoItem,
		_subtitleItem,
		std::move(eventCallback),
		std::move(subtitleAvailabilityCallback));
}

void FFmpegPlaybackBackend::push(
	std::span<const std::byte> transportStream)
{
	_impl->push(transportStream);
}

bool FFmpegPlaybackBackend::selectAudioPid(int pid)
{
	return _impl->selectAudioPid(pid);
}

bool FFmpegPlaybackBackend::selectSubtitleStream(
	std::optional<PlaybackSubtitleSelection> selection)
{
	return _impl->selectSubtitleStream(std::move(selection));
}

void FFmpegPlaybackBackend::setSubtitleStreams(
	std::span<const PlaybackSubtitleSelection> streams)
{
	_impl->setSubtitleStreams(streams);
}

PlaybackDiagnostics FFmpegPlaybackBackend::diagnostics() const
{
	return _impl->diagnostics();
}

PlaybackAudioSwitchMode FFmpegPlaybackBackend::audioSwitchMode() const
{
	return PlaybackAudioSwitchMode::InPlace;
}

void FFmpegPlaybackBackend::setHardwareDecoderPreference(
	const HardwareDecoderPreference& preference)
{
	_impl->setHardwareDecoderPreference(preference);
}

void FFmpegPlaybackBackend::setVolume(double volume)
{
	_impl->setVolume(volume);
}

void FFmpegPlaybackBackend::holdPresentation()
{
	_impl->holdPresentation();
}

void FFmpegPlaybackBackend::simulateAudioOutputFailure()
{
	_impl->injectAudioOutputFailure();
}

std::optional<std::int64_t> FFmpegPlaybackBackend::mediaPositionMilliseconds() const
{
	return _impl->mediaPositionMilliseconds();
}

void FFmpegPlaybackBackend::stop()
{
	_impl->stop();
}

std::size_t FFmpegPlaybackBackend::inputCapacity() const
{
	return _impl->inputCapacity();
}

void FFmpegPlaybackBackend::setVideoItem(FfmpegVideoItem *videoItem)
{
	_videoItem = videoItem;
}

void FFmpegPlaybackBackend::setSubtitleItem(SubtitleItem *subtitleItem)
{
	_subtitleItem = subtitleItem;
}
