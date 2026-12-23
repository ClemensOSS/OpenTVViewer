#include "GStreamerPlaybackBackend.hpp"

#include "SubtitleItem.hpp"
#include "SubtitleStreamEngine.hpp"
#include "TransportStreamPidFilter.hpp"
#include "TransportStreamSubtitleExtractor.hpp"

#ifdef OPENTV_HAS_GSTREAMER
#include "GStreamerDeinterlace.hpp"
#include "GStreamerPostProcessing.hpp"

#include <QFileInfo>
#include <QLoggingCategory>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>

#include <gst/app/gstappsrc.h>
#include <gst/base/gstbasesink.h>
#include <gst/gst.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <optional>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

Q_LOGGING_CATEGORY(playbackLog, "opentv.playback.gstreamer", QtWarningMsg)

namespace
{
	constexpr guint64 AppSourceMaximumBytes = 16U * 1024U * 1024U;
	constexpr guint DefaultDemuxLatencyMilliseconds = 700;

	// OPENTV_GSTREAMER_DEMUX_LATENCY_MS overrides the tsdemux latency for
	// diagnosing services whose audio or video arrives late for its PCR.
	[[nodiscard]] guint demuxLatencyMilliseconds()
	{
		bool valid = false;
		const auto value = qEnvironmentVariableIntValue(
			"OPENTV_GSTREAMER_DEMUX_LATENCY_MS", &valid);
		return valid && value >= 0 && value <= 10000
			? static_cast<guint>(value)
			: DefaultDemuxLatencyMilliseconds;
	}
	constexpr guint64 BranchQueueDuration = 3 * GST_SECOND;
	constexpr gint64 AudioBufferMicroseconds = 500000;
	constexpr gint64 AudioLatencyMicroseconds = 20000;
	constexpr std::int64_t NoTransportTimestamp =
		std::numeric_limits<std::int64_t>::min();

	[[nodiscard]] GstElement *makeElement(const char *factory, const char *name)
	{
		return gst_element_factory_make(factory, name);
	}

	[[nodiscard]] std::string missingElementMessage(const char *factory)
	{
		return std::string {"Required GStreamer element is unavailable: "} + factory;
	}

	[[nodiscard]] QString padCapsDescription(GstPad *pad)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		if (caps == nullptr)
		{
			return QStringLiteral("<no caps>");
		}
		auto *description = gst_caps_to_string(caps);
		const auto result = QString::fromUtf8(description);
		g_free(description);
		gst_caps_unref(caps);
		return result;
	}

	[[nodiscard]] double capsDisplayAspectRatio(const GstCaps *caps)
	{
		if (caps == nullptr || gst_caps_get_size(caps) == 0)
		{
			return 0.0;
		}
		const auto *structure = gst_caps_get_structure(caps, 0);
		int width = 0;
		int height = 0;
		int pixelAspectNumerator = 1;
		int pixelAspectDenominator = 1;
		gst_structure_get_int(structure, "width", &width);
		gst_structure_get_int(structure, "height", &height);
		gst_structure_get_fraction(
			structure,
			"pixel-aspect-ratio",
			&pixelAspectNumerator,
			&pixelAspectDenominator);
		if (width <= 0 || height <= 0 || pixelAspectDenominator <= 0)
		{
			return 0.0;
		}
		return static_cast<double>(width)
			* pixelAspectNumerator
			/ (static_cast<double>(height) * pixelAspectDenominator);
	}

	[[nodiscard]] double videoDisplayAspectRatio(GstPad *pad)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		const auto aspectRatio = capsDisplayAspectRatio(caps);
		if (caps != nullptr)
		{
			gst_caps_unref(caps);
		}
		return aspectRatio;
	}

	void refreshRuntimePlugin(
		const char *pluginName,
		const char *expectedFeature)
	{
		auto *registry = gst_registry_get();
		auto *feature = gst_registry_lookup_feature(registry, expectedFeature);
		if (feature != nullptr)
		{
			gst_object_unref(feature);
			return;
		}
		auto *plugin = gst_registry_find_plugin(registry, pluginName);
		if (plugin == nullptr || gst_plugin_is_loaded(plugin))
		{
			if (plugin != nullptr)
			{
				gst_object_unref(plugin);
			}
			return;
		}
		const auto *filename = gst_plugin_get_filename(plugin);
		const std::string pluginPath = filename != nullptr ? filename : "";
		gst_registry_remove_plugin(registry, plugin);
		gst_object_unref(plugin);
		if (pluginPath.empty())
		{
			return;
		}
		GError *error = nullptr;
		auto *loadedPlugin = gst_plugin_load_file(pluginPath.c_str(), &error);
		if (loadedPlugin != nullptr)
		{
			qCInfo(playbackLog)
				<< "Refreshed runtime-dependent GStreamer plugin"
				<< pluginName;
			gst_object_unref(loadedPlugin);
		}
		else
		{
			qCDebug(playbackLog)
				<< "Runtime-dependent GStreamer plugin" << pluginName
				<< "is unavailable:"
				<< (error != nullptr ? error->message : "unknown error");
		}
		if (error != nullptr)
		{
			g_error_free(error);
		}
	}
}

class GStreamerPlaybackBackend::Impl
{
public:
	~Impl()
	{
		stop();
	}

	[[nodiscard]] bool start(
		const PlaybackServiceSelection& service,
		QQuickItem *videoItem,
		SubtitleItem *subtitleItem,
		EventCallback eventCallback,
		PlaybackSubtitleAvailabilityCallback subtitleAvailabilityCallback)
	{
		stop();
		_previewOnly = service.previewOnly;
		_previewFrameShown = false;
		_presentationHeld = false;
		_reportedDisplayAspectRatio = 0.0;
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics = {};
			_diagnostics.backend = "GStreamer";
			_diagnostics.renderingPath =
				"GStreamer video conversion to Qt Quick OpenGL sink";
		}
		_eventCallback = std::move(eventCallback);
		_subtitleAvailabilityCallback =
			std::move(subtitleAvailabilityCallback);
		_lastAudioBufferEnd = GST_CLOCK_TIME_NONE;
		_minimumAudioHeadroom = std::numeric_limits<GstClockTimeDiff>::max();
		_lateAudioBuffers = 0;
		_effectiveLatency = GST_CLOCK_TIME_NONE;
		_actualAudioSink = nullptr;
		_inputFailed = false;
		_firstVideoTransportTimestampUs = NoTransportTimestamp;
		_latestVideoTransportTimestampUs = NoTransportTimestamp;
		_videoTimestampExtractor.reset(
			service.expectsVideo ? service.videoPid : -1);
		_subtitleVideoTimestampExtractor.reset(
			service.expectsVideo ? service.videoPid : -1);
		_latestSubtitleTransportTimestampUs = NoTransportTimestamp;
		_subtitleEngine.reset(service);
		{
			const std::scoped_lock lock {_subtitleClockMutex};
			_videoSubtitleClockReady = false;
			_videoTimestampOffsetUs = 0;
			_videoSubtitleTimestampUs = 0;
			_pendingSubtitleCues.clear();
		}
		_serviceId = service.serviceId;
		_audioPid = service.audioPid;
		_subtitleItem = subtitleItem;
		_subtitlePresentationActive =
			std::make_shared<std::atomic_bool>(true);
		_subtitlePresentationRevision =
			std::make_shared<std::atomic_uint64_t>(1);
		if (_subtitleItem != nullptr)
		{
			_subtitleItem->clearCue();
		}
		_expectsVideo = service.expectsVideo;
		_startupFilter.reset(
			service,
			service.startAlignment == PlaybackStartAlignment::VideoRandomAccess
				? TransportStreamStartMode::VideoRandomAccess
				: service.startAlignment
					== PlaybackStartAlignment::VideoPayloadUnit
						? TransportStreamStartMode::VideoPayloadUnit
						: TransportStreamStartMode::Immediate,
			service.storedInputAhead);
		_filteringStartup = _startupFilter.waitingForVideoStart();
		qCInfo(playbackLog)
			<< "Starting pipeline for service" << service.serviceId
			<< "with" << hardwareDecoderSelectionDescription()
			<< "video decoder selection";
		if (service.expectsVideo && videoItem == nullptr)
		{
			report(Event::Error, "The Qt Quick video output is unavailable");
			return false;
		}
		const auto expectsVideo = service.expectsVideo;
		const auto fileInput = !service.filePath.empty();
		const auto expectsAudio = !fileInput || service.expectsAudio;
		_fileInput = fileInput;
		_fileAudioPads = 0;
		_pendingFileSeek = fileInput && service.fileStartMilliseconds > 0
			? service.fileStartMilliseconds * GST_MSECOND
			: GST_CLOCK_TIME_NONE;
		_fileEndReported = false;

		auto *pipeline = gst_pipeline_new("opentv-playback");
		auto *source = fileInput
			? makeElement("filesrc", "fileSource")
			: makeElement("appsrc", "transportSource");
		auto *demux = fileInput
			? makeElement("parsebin", "fileDemux")
			: makeElement("tsdemux", "serviceDemux");
		auto *videoQueue = makeElement("queue", "videoQueue");
		auto *videoDecoder = makeElement("decodebin", "videoDecoder");
		auto *videoSystemMemory = makeElement("capsfilter", "videoSystemMemory");
		auto *videoConvert = makeElement("videoconvert", "videoConvert");
		auto *videoDeinterlace = makeElement("deinterlace", "videoDeinterlace");
		auto *glUpload = makeElement("glupload", "videoUpload");
		auto *videoSink = makeElement("qml6glsink", "videoSink");
		// Preserve the existing clock and Qt sink, with an explicit legacy
		// escape hatch for drivers unable to negotiate high-precision GL textures.
		auto *postProcessing = !qEnvironmentVariableIsSet("OPENTV_GSTREAMER_LEGACY_COLOR")
			? createGStreamerPostProcessing(_toneMappingEnabled)
			: makeElement("glcolorconvert", "videoColorConvert");
		auto *audioQueue = makeElement("queue", "audioQueue");
		auto *audioDecoder = makeElement("decodebin", "audioDecoder");
		auto *audioConvert = makeElement("audioconvert", "audioConvert");
		auto *audioResample = makeElement("audioresample", "audioResample");
		auto *audioVolume = makeElement("volume", "audioVolume");
		auto *audioSink = makeElement("autoaudiosink", "audioSink");

		const std::pair<const char *, GstElement *> requiredElements[] {
			{"pipeline", pipeline},
			{fileInput ? "filesrc" : "appsrc", source},
			{fileInput ? "parsebin" : "tsdemux", demux},
			{"queue", videoQueue},
			{"decodebin", videoDecoder},
			{"capsfilter", videoSystemMemory},
			{"videoconvert", videoConvert},
			{"deinterlace", videoDeinterlace},
			{"glupload", glUpload},
			{"qml6glsink", videoSink},
			{"video post-processing", postProcessing},
			{"queue", audioQueue},
			{"decodebin", audioDecoder},
			{"audioconvert", audioConvert},
			{"audioresample", audioResample},
			{"volume", audioVolume},
			{"autoaudiosink", audioSink}
		};
		for (const auto& [factory, element] : requiredElements)
		{
			if (element == nullptr)
			{
				for (const auto& [ignoredFactory, createdElement] : requiredElements)
				{
					Q_UNUSED(ignoredFactory)
					if (createdElement != nullptr
						&& GST_OBJECT_PARENT(createdElement) == nullptr)
					{
						gst_object_unref(createdElement);
					}
				}
				report(Event::Error, missingElementMessage(factory));
				return false;
			}
		}
		if (fileInput)
		{
			g_object_set(source, "location", service.filePath.c_str(), nullptr);
		}
		auto *caps = fileInput ? nullptr : gst_caps_new_simple(
			"video/mpegts",
			"systemstream", G_TYPE_BOOLEAN, TRUE,
			"packetsize", G_TYPE_INT, 188,
			nullptr);
		// Stored input (a file, or timeshift well behind live) plays like a
		// file: a pipeline that is not live prerolls and shows the first
		// picture as soon as it is decoded, without the live latency.
		const auto liveSource = !service.storedInputAhead;
		if (!fileInput)
		{
			g_object_set(
				source,
				"caps", caps,
				"is-live", liveSource ? TRUE : FALSE,
				"format", liveSource ? GST_FORMAT_TIME : GST_FORMAT_BYTES,
				"block", FALSE,
				// Stamp live tuner input with its arrival time on the pipeline clock,
				// as a live capture source does; tsdemux then maps PCR onto arrival
				// times. Without it the stream timeline starts at the first PCR while
				// the pipeline clock starts only once video is ready, so audio decoded
				// meanwhile reaches the sink late. The sink then starts without a
				// buffer reserve and PulseAudio underflows for the whole session.
				// Timeshift input is delivered ahead of presentation, so arrival
				// times do not describe it and PCR timing alone is used.
				"do-timestamp", service.liveInput ? TRUE : FALSE,
				"max-bytes", AppSourceMaximumBytes,
				"leaky-type", GST_APP_LEAKY_TYPE_NONE,
				nullptr);
			gst_caps_unref(caps);
			const auto demuxLatency = demuxLatencyMilliseconds();
			qCInfo(playbackLog)
				<< "Service" << service.serviceId
				<< "uses a demux latency of" << demuxLatency << "ms";
			g_object_set(
				demux,
				"program-number", service.serviceId,
				"latency", demuxLatency,
				nullptr);
		}
		else
		{
			qCInfo(playbackLog).noquote()
				<< "Playing file" << QString::fromStdString(service.filePath)
				<< "from" << service.fileStartMilliseconds << "ms";
		}
		g_object_set(
			videoQueue,
			"max-size-buffers", 0,
			"max-size-bytes", static_cast<guint>(AppSourceMaximumBytes),
			"max-size-time", BranchQueueDuration,
			nullptr);
		g_object_set(
			audioQueue,
			"max-size-buffers", 0,
			"max-size-bytes", static_cast<guint>(AppSourceMaximumBytes),
			"max-size-time", BranchQueueDuration,
			nullptr);
		if (service.expectsVideo)
		{
			g_object_set(
				videoSink,
				"widget", videoItem,
				"force-aspect-ratio", TRUE,
				"show-preroll-frame", TRUE,
				"enable-last-sample", FALSE,
				nullptr);
			configureGStreamerDeinterlace(videoDeinterlace, true);
		}
		g_object_set(
			audioVolume,
			"volume", _previewOnly ? 0.0 : _volume,
			nullptr);
		gst_bin_add_many(GST_BIN(pipeline), source, demux, nullptr);
		if (expectsAudio)
		{
			gst_bin_add_many(
				GST_BIN(pipeline),
				audioQueue,
				audioDecoder,
				audioConvert,
				audioResample,
				audioVolume,
				audioSink,
				nullptr);
		}
		else
		{
			gst_object_unref(audioQueue);
			gst_object_unref(audioDecoder);
			gst_object_unref(audioConvert);
			gst_object_unref(audioResample);
			gst_object_unref(audioVolume);
			gst_object_unref(audioSink);
			audioQueue = nullptr;
			audioDecoder = nullptr;
			audioConvert = nullptr;
			audioResample = nullptr;
			audioVolume = nullptr;
			audioSink = nullptr;
		}
		if (expectsVideo)
		{
			gst_bin_add_many(
				GST_BIN(pipeline),
				videoQueue,
				videoDecoder,
				videoSystemMemory,
				videoConvert,
				videoDeinterlace,
				glUpload,
				postProcessing,
				videoSink,
				nullptr);
		}
		else
		{
			gst_object_unref(videoQueue);
			gst_object_unref(videoDecoder);
			gst_object_unref(videoSystemMemory);
			gst_object_unref(videoConvert);
			gst_object_unref(videoDeinterlace);
			gst_object_unref(glUpload);
			gst_object_unref(postProcessing);
			gst_object_unref(videoSink);
		}
		const auto commonElementsLinked =
			gst_element_link(source, demux)
			&& (!expectsAudio
				|| (gst_element_link(audioQueue, audioDecoder)
					&& gst_element_link_many(
						audioConvert,
						audioResample,
						audioVolume,
						audioSink,
						nullptr)));
		const auto videoElementsLinked =
			!expectsVideo
			|| (gst_element_link(videoQueue, videoDecoder)
				&& gst_element_link_many(
					glUpload,
					postProcessing,
					videoSink,
					nullptr));
		if (!commonElementsLinked || !videoElementsLinked)
		{
			gst_element_set_state(pipeline, GST_STATE_NULL);
			gst_object_unref(pipeline);
			report(Event::Error, "Unable to link the GStreamer playback pipeline");
			return false;
		}

		_videoQueue = expectsVideo ? videoQueue : nullptr;
		_audioQueue = audioQueue;
		_videoSystemMemory = expectsVideo ? videoSystemMemory : nullptr;
		_videoConvert = expectsVideo ? videoConvert : nullptr;
		_videoDeinterlace = expectsVideo ? videoDeinterlace : nullptr;
		_glUpload = expectsVideo ? glUpload : nullptr;
		_audioConvert = audioConvert;
		_audioVolume = audioVolume;
		g_signal_connect(
			demux,
			"pad-added",
			G_CALLBACK(onDemuxPadAdded),
			this);
		if (expectsVideo)
		{
			g_signal_connect(
				videoDecoder,
				"autoplug-select",
				G_CALLBACK(onVideoDecoderAutoplugSelect),
				this);
			g_signal_connect(
				videoDecoder,
				"pad-added",
				G_CALLBACK(onVideoDecodedPadAdded),
				this);
		}
		if (expectsVideo)
		{
			g_signal_connect(
				videoDecoder,
				"element-added",
				G_CALLBACK(onVideoDecoderElementAdded),
				this);
		}
		if (expectsAudio)
		{
			g_signal_connect(
				audioDecoder,
				"pad-added",
				G_CALLBACK(onAudioDecodedPadAdded),
				this);
			g_signal_connect(
				audioDecoder,
				"element-added",
				G_CALLBACK(onAudioDecoderElementAdded),
				this);
			if (g_signal_lookup("element-added", G_OBJECT_TYPE(audioSink)) != 0)
			{
				g_signal_connect(
					audioSink,
					"element-added",
					G_CALLBACK(onAudioSinkElementAdded),
					this);
			}
		}
		if (expectsVideo)
		{
			auto *videoSinkPad = gst_element_get_static_pad(videoSink, "sink");
			gst_pad_add_probe(
				videoSinkPad,
				GST_PAD_PROBE_TYPE_BUFFER,
				recordVideoSinkBuffer,
				this,
				nullptr);
			gst_pad_add_probe(
				videoSinkPad,
				GST_PAD_PROBE_TYPE_BUFFER,
				reportFirstVideoSinkBuffer,
				this,
				nullptr);
			gst_pad_add_probe(
				videoSinkPad,
				GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM,
				reportVideoSinkCaps,
				this,
				nullptr);
			gst_object_unref(videoSinkPad);
		}
		auto *audioVolumePad = expectsAudio
			? gst_element_get_static_pad(audioVolume, "sink")
			: nullptr;
		if (audioVolumePad != nullptr)
		{
			gst_pad_add_probe(
				audioVolumePad,
				GST_PAD_PROBE_TYPE_BUFFER,
				recordAudioOutputBuffer,
				this,
				nullptr);
			if (!expectsVideo)
			{
				gst_pad_add_probe(
					audioVolumePad,
					GST_PAD_PROBE_TYPE_BUFFER,
					reportFirstRadioAudioBuffer,
					this,
					nullptr);
			}
			gst_object_unref(audioVolumePad);
		}

		if (expectsVideo)
		{
			// qml6glsink must establish Qt's GL display before other GL elements.
			gst_element_set_state(videoSink, GST_STATE_READY);
		}

		auto *bus = gst_element_get_bus(pipeline);
		{
			const std::scoped_lock lock {_mutex};
			_pipeline = pipeline;
			_source = fileInput ? nullptr : GST_APP_SRC(source);
			_audioSink = audioSink;
			_videoSink = expectsVideo ? videoSink : nullptr;
		}
		_busThread = std::jthread(
			[this, bus, pipeline](std::stop_token stopToken)
			{
				monitorBus(bus, pipeline, stopToken);
				gst_object_unref(bus);
			});
		report(
			Event::Starting,
			fileInput
				? "Opening the file…"
				: _expectsVideo
				? "Buffering live television…"
				: "Buffering live radio…");
		// A file starting later prerolls first; the bus thread then seeks and
		// starts playing.
		const auto stateResult = gst_element_set_state(
			pipeline,
			_pendingFileSeek != GST_CLOCK_TIME_NONE
				? GST_STATE_PAUSED
				: GST_STATE_PLAYING);
		if (stateResult == GST_STATE_CHANGE_FAILURE)
		{
			stop();
			report(Event::Error, "GStreamer rejected the playback pipeline");
			return false;
		}
		return true;
	}

	void push(std::span<const std::byte> transportStream)
	{
		if (_inputFailed)
		{
			return;
		}
		for (const auto timestamp :
			_subtitleVideoTimestampExtractor.push(transportStream))
		{
			_latestSubtitleTransportTimestampUs = timestamp;
		}
		SubtitleStreamPushResult subtitleResult;
		std::uint64_t subtitleRevision = 0;
		{
			const std::scoped_lock lock {_subtitleMutex};
			subtitleRevision = _subtitlePresentationRevision
				? _subtitlePresentationRevision->load()
				: 0;
			const auto videoTimestamp =
				_latestSubtitleTransportTimestampUs.load();
			subtitleResult = _subtitleEngine.push(
				transportStream,
				videoTimestamp != NoTransportTimestamp ? videoTimestamp : 0);
		}
		reportSubtitleAvailability(subtitleResult.newlyAvailableStreams);
		std::vector<std::byte> alignedTransportStream;
		if (_filteringStartup)
		{
			alignedTransportStream = _startupFilter.filter(transportStream);
			if (!_startupFilter.waitingForVideoStart())
			{
				// Later input bypasses the filter; forward the packet it split.
				const auto pending = _startupFilter.takePendingBytes();
				alignedTransportStream.insert(
					alignedTransportStream.end(), pending.begin(), pending.end());
			}
			transportStream = alignedTransportStream;
			if (!_startupFilter.waitingForVideoStart())
			{
				_filteringStartup = false;
				qCInfo(playbackLog)
					<< "Service" << _serviceId
					<< "started playback at an aligned clear video payload";
			}
		}
		if (transportStream.empty())
		{
			presentSubtitleCues(
				std::move(subtitleResult.selectedCues),
				subtitleRevision);
			return;
		}
		for (const auto timestamp : _videoTimestampExtractor.push(transportStream))
		{
			auto expected = NoTransportTimestamp;
			_firstVideoTransportTimestampUs.compare_exchange_strong(
				expected,
				timestamp);
			_latestVideoTransportTimestampUs = timestamp;
		}
		presentSubtitleCues(
			std::move(subtitleResult.selectedCues),
			subtitleRevision);
		const std::scoped_lock lock {_mutex};
		if (_source == nullptr)
		{
			return;
		}
		const auto bufferedBytes = gst_app_src_get_current_level_bytes(_source);
		if (bufferedBytes > AppSourceMaximumBytes
			|| transportStream.size() > AppSourceMaximumBytes - bufferedBytes)
		{
			_inputFailed = true;
			report(Event::Error,
				"Playback stopped because the GStreamer input buffer is full");
			return;
		}
		auto *buffer = gst_buffer_new_allocate(
			nullptr,
			transportStream.size(),
			nullptr);
		if (buffer == nullptr)
		{
			return;
		}
		gst_buffer_fill(
			buffer,
			0,
			transportStream.data(),
			transportStream.size());
		const auto result = gst_app_src_push_buffer(_source, buffer);
		if (result != GST_FLOW_OK)
		{
			qCWarning(playbackLog)
				<< "Transport stream push failed for service"
				<< _serviceId << "with" << gst_flow_get_name(result);
		}
	}

	std::size_t inputCapacity() const
	{
		const std::scoped_lock lock {_mutex};
		if (!_source || _inputFailed)
		{
			return 0;
		}
		const auto buffered = gst_app_src_get_current_level_bytes(_source);
		constexpr guint64 reserve = 64 * 1024;
		return buffered + reserve < AppSourceMaximumBytes
			? AppSourceMaximumBytes - buffered - reserve : 0;
	}

	[[nodiscard]] bool selectSubtitleStream(
		std::optional<PlaybackSubtitleSelection> selection)
	{
		if (selection
			&& (selection->pid < 0 || selection->pid >= 0x1fff))
		{
			return false;
		}
		auto selectionTimestamp = currentVideoPresentationTimestamp();
		if (!selectionTimestamp)
		{
			const auto latestTimestamp =
				_latestVideoTransportTimestampUs.load();
			if (latestTimestamp != NoTransportTimestamp)
			{
				selectionTimestamp = latestTimestamp;
			}
		}
		SubtitleStreamSelectionResult selectionResult;
		std::uint64_t subtitleRevision = 0;
		{
			const std::scoped_lock lock {_subtitleMutex};
			if (_subtitlePresentationRevision)
			{
				subtitleRevision = ++*_subtitlePresentationRevision;
			}
			{
				const std::scoped_lock clockLock {_subtitleClockMutex};
				_pendingSubtitleCues.clear();
			}
			if (_subtitleItem != nullptr)
			{
				_subtitleItem->clearCue();
			}
			selectionResult = _subtitleEngine.select(
				selection,
				selectionTimestamp);
		}
		if (selectionResult.currentCue && _subtitleItem != nullptr)
		{
			_subtitleItem->showCue(std::move(*selectionResult.currentCue));
		}
		presentSubtitleCues(
			std::move(selectionResult.futureCues),
			subtitleRevision);
		qCInfo(playbackLog)
			<< "Service" << _serviceId
			<< "switched live subtitle PID to"
			<< (selection ? selection->pid : -1);
		return selectionResult.ready;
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
		GstClockTimeDiff minimumAudioHeadroom {};
		std::uint64_t lateAudioBuffers {};
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			diagnostics = _diagnostics;
			minimumAudioHeadroom = _minimumAudioHeadroom;
			lateAudioBuffers = _lateAudioBuffers;
			_minimumAudioHeadroom = std::numeric_limits<GstClockTimeDiff>::max();
		}
		refreshEffectiveLatency();

		GObject *selectedSink = nullptr;
		{
			const std::scoped_lock lock {_mutex};
			diagnostics.inputQueueStatistics =
				queueStatistics(
					_source != nullptr ? G_OBJECT(_source) : nullptr);
			if (_videoSink != nullptr && GST_IS_BASE_SINK(_videoSink))
			{
				auto *statistics = gst_base_sink_get_stats(GST_BASE_SINK(_videoSink));
				if (statistics != nullptr)
				{
					guint64 rendered = 0;
					gst_structure_get_uint64(statistics, "rendered", &rendered);
					diagnostics.renderedFrames = rendered;
					gst_structure_free(statistics);
				}
			}
			diagnostics.videoQueueStatistics =
				queueStatistics(
					_videoQueue != nullptr ? G_OBJECT(_videoQueue) : nullptr);
			diagnostics.audioQueueStatistics =
				queueStatistics(
					_audioQueue != nullptr ? G_OBJECT(_audioQueue) : nullptr);
			if (_audioSink != nullptr
				&& GST_IS_CHILD_PROXY(_audioSink)
				&& gst_child_proxy_get_children_count(
					GST_CHILD_PROXY(_audioSink)) > 0)
			{
				selectedSink = gst_child_proxy_get_child_by_index(
					GST_CHILD_PROXY(_audioSink),
					0);
			}
		}
		if (selectedSink != nullptr)
		{
			auto *objectClass = G_OBJECT_GET_CLASS(selectedSink);
			if (g_object_class_find_property(objectClass, "stats") != nullptr)
			{
				GstStructure *statistics = nullptr;
				g_object_get(selectedSink, "stats", &statistics, nullptr);
				if (statistics != nullptr)
				{
					guint64 rendered = 0;
					guint64 dropped = 0;
					gst_structure_get_uint64(
						statistics,
						"rendered",
						&rendered);
					gst_structure_get_uint64(
						statistics,
						"dropped",
						&dropped);
					diagnostics.audioSinkStatistics =
						std::to_string(rendered)
						+ " rendered / "
						+ std::to_string(dropped)
						+ " dropped";
					if (minimumAudioHeadroom
						!= std::numeric_limits<GstClockTimeDiff>::max())
					{
						diagnostics.audioSinkStatistics +=
							" · headroom min "
							+ std::to_string(minimumAudioHeadroom / GST_MSECOND)
							+ " ms · "
							+ std::to_string(lateAudioBuffers)
							+ " late";
					}
					gst_structure_free(statistics);
				}
			}
			g_object_unref(selectedSink);
		}
		if (!qEnvironmentVariableIsSet("OPENTV_GSTREAMER_LEGACY_COLOR"))
		{
			diagnostics.renderingPath += " + libplacebo HDR-to-SDR";
		}
		if (minimumAudioHeadroom != std::numeric_limits<GstClockTimeDiff>::max())
		{
			const auto latency = _effectiveLatency.load();
			qCDebug(playbackLog)
				<< "Service" << _serviceId
				<< "audio headroom min" << minimumAudioHeadroom / GST_MSECOND << "ms,"
				<< lateAudioBuffers << "late buffers, pipeline latency"
				<< (GST_CLOCK_TIME_IS_VALID(latency)
					? static_cast<qint64>(latency / GST_MSECOND) : -1) << "ms,"
				<< diagnostics.renderedFrames << "video frames rendered; queues input"
				<< diagnostics.inputQueueStatistics.c_str()
				<< "video" << diagnostics.videoQueueStatistics.c_str()
				<< "audio" << diagnostics.audioQueueStatistics.c_str();
		}
		return diagnostics;
	}

	// The pipeline's effective latency, used for the audio headroom
	// diagnostic. Queried outside streaming threads.
	void refreshEffectiveLatency() const
	{
		GstElement *pipeline = nullptr;
		{
			const std::scoped_lock lock {_mutex};
			if (_pipeline != nullptr)
			{
				pipeline = GST_ELEMENT(gst_object_ref(_pipeline));
			}
		}
		if (pipeline == nullptr)
		{
			_effectiveLatency = GST_CLOCK_TIME_NONE;
			return;
		}
		// The query traverses the pipeline; no backend lock is held meanwhile.
		auto *query = gst_query_new_latency();
		if (gst_element_query(pipeline, query))
		{
			gboolean live = FALSE;
			GstClockTime minimum = GST_CLOCK_TIME_NONE;
			gst_query_parse_latency(query, &live, &minimum, nullptr);
			_effectiveLatency = live ? minimum : GST_CLOCK_TIME_NONE;
		}
		gst_query_unref(query);
		gst_object_unref(pipeline);
	}

	void setHardwareDecoderPreference(
		const HardwareDecoderPreference& preference)
	{
		_hardwareDecoderPreference = preference;
	}

	void stop()
	{
		if (_subtitlePresentationActive)
		{
			*_subtitlePresentationActive = false;
		}
		if (_subtitleItem != nullptr)
		{
			_subtitleItem->clearCue();
		}
		if (_subtitlePresentationRevision)
		{
			++*_subtitlePresentationRevision;
		}
		{
			const std::scoped_lock lock {_subtitleClockMutex};
			_pendingSubtitleCues.clear();
			_videoSubtitleClockReady = false;
		}
		{
			const std::scoped_lock lock {_subtitleMutex};
			_subtitleEngine.clear();
		}
		GstElement *pipeline = nullptr;
		{
			const std::scoped_lock lock {_mutex};
			pipeline = _pipeline;
			_pipeline = nullptr;
			_source = nullptr;
			_audioSink = nullptr;
			_actualAudioSink = nullptr;
		}
		if (pipeline == nullptr)
		{
			return;
		}
		qCInfo(playbackLog) << "Stopping pipeline for service" << _serviceId;
		if (_busThread.joinable())
		{
			_busThread.request_stop();
		}
		gst_element_send_event(pipeline, gst_event_new_flush_start());
		gst_element_send_event(pipeline, gst_event_new_flush_stop(TRUE));
		gst_element_set_state(pipeline, GST_STATE_NULL);
		if (_busThread.joinable())
		{
			_busThread.join();
		}
		if (_videoSink != nullptr)
		{
			g_object_set(_videoSink, "widget", nullptr, nullptr);
		}
		{
			const std::scoped_lock lock {_mutex};
			_videoQueue = nullptr;
			_audioQueue = nullptr;
			_videoSystemMemory = nullptr;
			_videoConvert = nullptr;
			_videoDeinterlace = nullptr;
			_glUpload = nullptr;
			_audioConvert = nullptr;
			_audioVolume = nullptr;
			_videoSink = nullptr;
		}
		gst_object_unref(pipeline);
		_subtitleItem = nullptr;
	}

	void setToneMappingEnabled(bool enabled)
	{
		_toneMappingEnabled = enabled;
	}

	void setVolume(double volume)
	{
		const std::scoped_lock lock {_mutex};
		_volume = std::clamp(volume, 0.0, 1.0);
		if (_audioVolume != nullptr)
		{
			g_object_set(_audioVolume, "volume", _previewOnly || _presentationHeld ? 0.0 : _volume, nullptr);
		}
	}

	[[nodiscard]] std::optional<std::int64_t> mediaPositionMilliseconds() const
	{
		if (!_fileInput || _pendingFileSeek != GST_CLOCK_TIME_NONE)
		{
			return std::nullopt;
		}
		GstElement *pipeline = nullptr;
		{
			const std::scoped_lock lock {_mutex};
			if (_pipeline != nullptr)
			{
				pipeline = GST_ELEMENT(gst_object_ref(_pipeline));
			}
		}
		if (pipeline == nullptr)
		{
			return std::nullopt;
		}
		gint64 position = -1;
		const auto known = gst_element_query_position(
			pipeline, GST_FORMAT_TIME, &position);
		gst_object_unref(pipeline);
		if (!known || position < 0)
		{
			return std::nullopt;
		}
		return position / static_cast<gint64>(GST_MSECOND);
	}

	void holdPresentation()
	{
		GstElement *pipeline = nullptr;
		{
			const std::scoped_lock lock {_mutex};
			_presentationHeld = true;
			if (_subtitlePresentationActive)
			{
				*_subtitlePresentationActive = false;
			}
			if (_audioVolume != nullptr)
			{
				g_object_set(_audioVolume, "volume", 0.0, nullptr);
			}
			if (_pipeline != nullptr)
			{
				pipeline = GST_ELEMENT(gst_object_ref(_pipeline));
			}
		}
		if (pipeline != nullptr)
		{
			// Pausing stops the audio sink at once; audio already past the
			// volume element would otherwise remain audible. The video probe
			// drops any frame that is still in flight.
			gst_element_set_state(pipeline, GST_STATE_PAUSED);
			gst_object_unref(pipeline);
		}
	}

private:
	[[nodiscard]] QString hardwareDecoderSelectionDescription() const
	{
		if (_hardwareDecoderPreference.mode == HardwareDecoderMode::Software)
		{
			return QStringLiteral("software-only");
		}
		if (_hardwareDecoderPreference.mode == HardwareDecoderMode::Automatic)
		{
			return QStringLiteral("automatic");
		}
		return _hardwareDecoderPreference.device.has_value()
			? _hardwareDecoderPreference.device->label
			: QStringLiteral("unavailable selected-device");
	}

	[[nodiscard]] bool factoryMatchesSelectedDevice(
		GstElementFactory *factory) const
	{
		if (!_hardwareDecoderPreference.device.has_value())
		{
			return false;
		}
		const auto& selectedDevice = *_hardwareDecoderPreference.device;
		const auto *pluginName = gst_plugin_feature_get_plugin_name(
			GST_PLUGIN_FEATURE(factory));
		if (pluginName == nullptr)
		{
			return false;
		}
		const auto *expectedPlugin = selectedDevice.api
			== HardwareDecoderApi::Cuda
				? "nvcodec"
				: "va";
		if (std::strcmp(pluginName, expectedPlugin) != 0)
		{
			return false;
		}
		auto *element = gst_element_factory_create(factory, nullptr);
		if (element == nullptr)
		{
			return false;
		}
		bool matches = false;
		auto *objectClass = G_OBJECT_GET_CLASS(element);
		if (selectedDevice.api == HardwareDecoderApi::Cuda
			&& g_object_class_find_property(
				objectClass,
				"cuda-device-id") != nullptr)
		{
			guint deviceIndex = 0;
			g_object_get(element, "cuda-device-id", &deviceIndex, nullptr);
			matches = static_cast<int>(deviceIndex)
				== selectedDevice.deviceIndex;
		}
		else if (selectedDevice.api == HardwareDecoderApi::Vaapi
			&& g_object_class_find_property(
				objectClass,
				"device-path") != nullptr)
		{
			gchar *devicePath = nullptr;
			g_object_get(element, "device-path", &devicePath, nullptr);
			if (devicePath != nullptr)
			{
				matches = QFileInfo(QString::fromUtf8(devicePath))
					.canonicalFilePath() == selectedDevice.devicePath;
				g_free(devicePath);
			}
		}
		gst_object_unref(element);
		return matches;
	}

	[[nodiscard]] static std::string queueStatistics(GObject *element)
	{
		if (element == nullptr)
		{
			return {};
		}
		auto *objectClass = G_OBJECT_GET_CLASS(element);
		if (g_object_class_find_property(
			objectClass,
			"current-level-buffers") == nullptr)
		{
			return {};
		}
		guint64 buffers = 0;
		guint64 bytes = 0;
		guint64 duration = 0;
		g_object_get(
			element,
			"current-level-buffers", &buffers,
			"current-level-bytes", &bytes,
			"current-level-time", &duration,
			nullptr);
		return std::to_string(buffers)
			+ " buffers / "
			+ std::to_string(bytes / 1024)
			+ " KiB / "
			+ std::to_string(duration / GST_MSECOND)
			+ " ms";
	}

	static gint onVideoDecoderAutoplugSelect(
		GstElement *,
		GstPad *,
		GstCaps *,
		GstElementFactory *factory,
		gpointer userData)
	{
		constexpr gint TryFactory = 0;
		constexpr gint SkipFactory = 2;
		auto *implementation = static_cast<Impl *>(userData);
		const auto *classification = gst_element_factory_get_metadata(
			factory,
			GST_ELEMENT_METADATA_KLASS);
		const auto hardware = classification != nullptr
			&& g_strrstr(classification, "Hardware") != nullptr;
		if (!hardware
			|| implementation->_hardwareDecoderPreference.mode
				== HardwareDecoderMode::Automatic)
		{
			return TryFactory;
		}
		if (implementation->_hardwareDecoderPreference.mode
			== HardwareDecoderMode::Software
			|| !implementation->factoryMatchesSelectedDevice(factory))
		{
			qCDebug(playbackLog)
				<< "Service" << implementation->_serviceId
				<< "skipping hardware decoder"
				<< GST_OBJECT_NAME(factory)
				<< "because it does not match the decoder selection";
			return SkipFactory;
		}
		return TryFactory;
	}

	static void onDemuxPadAdded(
		GstElement *,
		GstPad *pad,
		gpointer userData)
	{
		static_cast<Impl *>(userData)->linkDemuxPad(pad);
	}

	static void onVideoDecodedPadAdded(
		GstElement *,
		GstPad *pad,
		gpointer userData)
	{
		static_cast<Impl *>(userData)->linkVideoDecodedPad(pad);
	}

	static void onAudioDecodedPadAdded(
		GstElement *,
		GstPad *pad,
		gpointer userData)
	{
		auto *implementation = static_cast<Impl *>(userData);
		implementation->recordDecodedAudioFormat(pad);
		implementation->linkDecodedPad(
			pad,
			implementation->_audioConvert,
			"audio/");
	}

	static void onVideoDecoderElementAdded(
		GstBin *,
		GstElement *element,
		gpointer userData)
	{
		auto *implementation = static_cast<Impl *>(userData);
		qCDebug(playbackLog).noquote()
			<< "Service" << implementation->_serviceId
			<< "video decodebin added"
			<< GST_ELEMENT_NAME(element)
			<< "(" << G_OBJECT_TYPE_NAME(element) << ")";
		auto *objectClass = G_OBJECT_GET_CLASS(element);
		auto *factory = gst_element_get_factory(element);
		const auto *classification = factory != nullptr
			? gst_element_factory_get_metadata(
				factory,
				GST_ELEMENT_METADATA_KLASS)
			: nullptr;
		if (classification != nullptr
			&& g_strrstr(classification, "Decoder/Video") != nullptr)
		{
			const auto *longName = gst_element_factory_get_metadata(
				factory,
				GST_ELEMENT_METADATA_LONGNAME);
			const auto hardware =
				g_strrstr(classification, "Hardware") != nullptr;
			const std::scoped_lock lock {
				implementation->_diagnosticsMutex
			};
			implementation->_diagnostics.decoder = longName != nullptr
				? longName
				: GST_OBJECT_NAME(factory);
			if (hardware
				&& implementation->_hardwareDecoderPreference.mode
					== HardwareDecoderMode::Device
				&& implementation->_hardwareDecoderPreference.device.has_value())
			{
				implementation->_diagnostics.decodingDevice =
					implementation->_hardwareDecoderPreference.device
						->label.toStdString();
			}
			else
			{
				implementation->_diagnostics.decodingDevice = hardware
					? "Hardware decoder selected by GStreamer"
					: "CPU";
			}
			implementation->_diagnostics.hardwareDecoding = hardware;
			implementation->_diagnostics.hardwareDecodingKnown = true;
		}
		if (g_object_class_find_property(
			objectClass,
			"disable-passthrough") != nullptr)
		{
			g_object_set(element, "disable-passthrough", TRUE, nullptr);
		}
		if (g_object_class_find_property(objectClass, "drop") != nullptr)
		{
			g_object_set(element, "drop", TRUE, nullptr);
		}
		const auto isVideoDecoder =
			g_object_class_find_property(objectClass, "output-corrupt") != nullptr;
		if (isVideoDecoder)
		{
			g_object_set(element, "output-corrupt", FALSE, nullptr);
		}
		if (g_object_class_find_property(
			objectClass,
			"discard-corrupted-frames") != nullptr)
		{
			g_object_set(element, "discard-corrupted-frames", TRUE, nullptr);
		}
	}

	static void onAudioDecoderElementAdded(
		GstBin *,
		GstElement *element,
		gpointer userData)
	{
		auto *implementation = static_cast<Impl *>(userData);
		qCDebug(playbackLog).noquote()
			<< "Service" << implementation->_serviceId
			<< "audio decodebin added"
			<< GST_ELEMENT_NAME(element)
			<< "(" << G_OBJECT_TYPE_NAME(element) << ")";
		auto *factory = gst_element_get_factory(element);
		const auto *classification = factory != nullptr
			? gst_element_factory_get_metadata(
				factory,
				GST_ELEMENT_METADATA_KLASS)
			: nullptr;
		if (classification != nullptr
			&& g_strrstr(classification, "Decoder/Audio") != nullptr)
		{
			const auto *longName = gst_element_factory_get_metadata(
				factory,
				GST_ELEMENT_METADATA_LONGNAME);
			const std::scoped_lock lock {
				implementation->_diagnosticsMutex
			};
			implementation->_diagnostics.audioDecoder = longName != nullptr
				? longName
				: GST_OBJECT_NAME(factory);
		}
	}

	// Time by which an audio buffer reaches the sink input ahead of its
	// presentation deadline: base time + running time + pipeline latency.
	// Negative values mean the sink receives it late and must resynchronize.
	[[nodiscard]] std::optional<GstClockTimeDiff> audioHeadroom(
		GstPad *pad,
		GstBuffer *buffer) const
	{
		auto *actualSink = _actualAudioSink.load();
		const auto latency = actualSink != nullptr
			? gst_base_sink_get_latency(GST_BASE_SINK(actualSink))
			: _effectiveLatency.load();
		if (!GST_CLOCK_TIME_IS_VALID(latency) || !GST_BUFFER_PTS_IS_VALID(buffer))
		{
			return std::nullopt;
		}
		// Runs on a streaming thread while stop() may clear _pipeline.
		GstElement *pipeline = nullptr;
		{
			const std::scoped_lock lock {_mutex};
			if (_pipeline != nullptr)
			{
				pipeline = GST_ELEMENT(gst_object_ref(_pipeline));
			}
		}
		if (pipeline == nullptr)
		{
			return std::nullopt;
		}
		const auto headroom = audioHeadroom(pipeline, pad, buffer, latency);
		gst_object_unref(pipeline);
		return headroom;
	}

	[[nodiscard]] static std::optional<GstClockTimeDiff> audioHeadroom(
		GstElement *pipeline,
		GstPad *pad,
		GstBuffer *buffer,
		GstClockTime latency)
	{
		auto *segmentEvent = gst_pad_get_sticky_event(pad, GST_EVENT_SEGMENT, 0);
		if (segmentEvent == nullptr)
		{
			return std::nullopt;
		}
		const GstSegment *segment = nullptr;
		gst_event_parse_segment(segmentEvent, &segment);
		const auto runningTime = gst_segment_to_running_time(
			segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
		gst_event_unref(segmentEvent);
		auto *clock = gst_element_get_clock(pipeline);
		if (clock == nullptr || !GST_CLOCK_TIME_IS_VALID(runningTime))
		{
			if (clock != nullptr)
			{
				gst_object_unref(clock);
			}
			return std::nullopt;
		}
		const auto now = gst_clock_get_time(clock);
		gst_object_unref(clock);
		const auto deadline = gst_element_get_base_time(pipeline)
			+ runningTime + latency;
		return GST_CLOCK_DIFF(now, deadline);
	}

	static GstPadProbeReturn recordAudioOutputBuffer(
		GstPad *pad,
		GstPadProbeInfo *information,
		gpointer userData)
	{
		auto *buffer = GST_PAD_PROBE_INFO_BUFFER(information);
		if (buffer == nullptr)
		{
			return GST_PAD_PROBE_OK;
		}
		auto *implementation = static_cast<Impl *>(userData);
		const auto headroom = implementation->audioHeadroom(pad, buffer);
		const std::scoped_lock lock {
			implementation->_diagnosticsMutex
		};
		if (headroom.has_value())
		{
			implementation->_minimumAudioHeadroom = std::min(
				implementation->_minimumAudioHeadroom, *headroom);
			if (*headroom < 0)
			{
				++implementation->_lateAudioBuffers;
			}
		}
		if (GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_CORRUPTED))
		{
			++implementation->_diagnostics.audioCorruptedBuffers;
			return GST_PAD_PROBE_OK;
		}
		if (GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DISCONT))
		{
			++implementation->_diagnostics.audioDiscontinuities;
		}
		if (GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_GAP))
		{
			++implementation->_diagnostics.audioGapBuffers;
		}
		const auto timestamp = GST_BUFFER_PTS(buffer);
		const auto duration = GST_BUFFER_DURATION(buffer);
		if (GST_CLOCK_TIME_IS_VALID(timestamp))
		{
			if (GST_CLOCK_TIME_IS_VALID(implementation->_lastAudioBufferEnd))
			{
				const auto difference = GST_CLOCK_DIFF(
					implementation->_lastAudioBufferEnd,
					timestamp);
				if (std::abs(difference) > 5 * GST_MSECOND)
				{
					++implementation->_diagnostics.audioTimestampJumps;
					implementation->_diagnostics
						.lastAudioTimestampJumpMilliseconds =
							static_cast<double>(difference) / GST_MSECOND;
				}
			}
			implementation->_lastAudioBufferEnd =
				GST_CLOCK_TIME_IS_VALID(duration)
					? timestamp + duration
					: timestamp;
		}
		++implementation->_diagnostics.decodedAudioFrames;
		return GST_PAD_PROBE_OK;
	}

	static void recordAudioOutput(
		GstElement *element,
		gpointer userData)
	{
		auto *implementation = static_cast<Impl *>(userData);
		if (GST_IS_BASE_SINK(element))
		{
			implementation->_actualAudioSink = element;
		}
		auto *objectClass = G_OBJECT_GET_CLASS(element);
		if (g_object_class_find_property(objectClass, "buffer-time") != nullptr)
		{
			g_object_set(
				element,
				"buffer-time", AudioBufferMicroseconds,
				nullptr);
		}
		if (g_object_class_find_property(objectClass, "latency-time") != nullptr)
		{
			g_object_set(
				element,
				"latency-time", AudioLatencyMicroseconds,
				nullptr);
		}
		qCInfo(playbackLog).noquote()
			<< "Service" << implementation->_serviceId
			<< "audio output selected"
			<< GST_ELEMENT_NAME(element)
			<< "(" << G_OBJECT_TYPE_NAME(element) << ")";
		auto *factory = gst_element_get_factory(element);
		const auto *longName = factory != nullptr
			? gst_element_factory_get_metadata(
				factory,
				GST_ELEMENT_METADATA_LONGNAME)
			: nullptr;
		const std::scoped_lock lock {
			implementation->_diagnosticsMutex
		};
		implementation->_diagnostics.audioOutput = longName != nullptr
			? longName
			: G_OBJECT_TYPE_NAME(element);
	}

	static void onAudioSinkElementAdded(
		GstBin *,
		GstElement *element,
		gpointer userData)
	{
		recordAudioOutput(element, userData);
	}

	static GstPadProbeReturn reportFirstVideoSinkBuffer(
		GstPad *pad,
		GstPadProbeInfo *information,
		gpointer userData)
	{
		auto *buffer = GST_PAD_PROBE_INFO_BUFFER(information);
		if (buffer == nullptr
			|| GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_CORRUPTED))
		{
			return GST_PAD_PROBE_OK;
		}
		auto *implementation = static_cast<Impl *>(userData);
		qCInfo(playbackLog)
			<< "Service" << implementation->_serviceId
			<< "received its first valid video buffer";
		const auto aspectRatio = videoDisplayAspectRatio(pad);
		implementation->_reportedDisplayAspectRatio = aspectRatio;
		implementation->report(
			Event::VideoReady,
			"Playing live television",
			aspectRatio);
		return GST_PAD_PROBE_REMOVE;
	}

	// Reports display aspect changes after the first frame, for example on a
	// 4:3/16:9 switch. The first frame reports its ratio with VideoReady.
	static GstPadProbeReturn reportVideoSinkCaps(
		GstPad *,
		GstPadProbeInfo *information,
		gpointer userData)
	{
		auto *event = GST_PAD_PROBE_INFO_EVENT(information);
		if (event == nullptr || GST_EVENT_TYPE(event) != GST_EVENT_CAPS)
		{
			return GST_PAD_PROBE_OK;
		}
		GstCaps *caps = nullptr;
		gst_event_parse_caps(event, &caps);
		const auto aspectRatio = capsDisplayAspectRatio(caps);
		auto *implementation = static_cast<Impl *>(userData);
		const auto reported = implementation->_reportedDisplayAspectRatio.load();
		if (reported > 0.0 && aspectRatio > 0.0
			&& std::abs(aspectRatio - reported) > 0.01)
		{
			implementation->_reportedDisplayAspectRatio = aspectRatio;
			implementation->report(
				Event::VideoAspectRatioChanged,
				"Video aspect ratio changed",
				aspectRatio);
		}
		return GST_PAD_PROBE_OK;
	}

	static GstPadProbeReturn recordVideoSinkBuffer(
		GstPad *pad,
		GstPadProbeInfo *information,
		gpointer userData)
	{
		auto *buffer = GST_PAD_PROBE_INFO_BUFFER(information);
		if (buffer == nullptr
			|| GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_CORRUPTED))
		{
			return GST_PAD_PROBE_OK;
		}
		auto *implementation = static_cast<Impl *>(userData);
		if (implementation->_presentationHeld
			|| (implementation->_previewOnly
				&& implementation->_previewFrameShown.exchange(true)))
		{
			return GST_PAD_PROBE_DROP;
		}
		{
			const std::scoped_lock lock {
				implementation->_diagnosticsMutex
			};
			++implementation->_diagnostics.decodedFrames;
		}
		implementation->recordVideoFormat(pad);
		implementation->recordVideoPresentation(pad, buffer);
		return GST_PAD_PROBE_OK;
	}

	void recordVideoPresentation(GstPad *pad, GstBuffer *buffer)
	{
		if (buffer == nullptr || !GST_BUFFER_PTS_IS_VALID(buffer))
		{
			return;
		}
		const auto firstTransportTimestamp = _firstVideoTransportTimestampUs.load();
		if (firstTransportTimestamp == NoTransportTimestamp)
		{
			return;
		}
		const auto normalizedTimestamp = static_cast<std::int64_t>(
			GST_TIME_AS_USECONDS(GST_BUFFER_PTS(buffer)));
		auto presentationTime = std::chrono::steady_clock::now();
		auto *sink = gst_pad_get_parent_element(pad);
		auto *segmentEvent = gst_pad_get_sticky_event(
			pad,
			GST_EVENT_SEGMENT,
			0);
		const GstSegment *segment = nullptr;
		if (segmentEvent != nullptr)
		{
			gst_event_parse_segment(segmentEvent, &segment);
		}
		const auto runningTime = segment != nullptr
			? gst_segment_to_running_time(
				segment,
				GST_FORMAT_TIME,
				GST_BUFFER_PTS(buffer))
			: GST_CLOCK_TIME_NONE;
		auto *clock = sink != nullptr ? gst_element_get_clock(sink) : nullptr;
		if (sink != nullptr
			&& clock != nullptr
			&& GST_CLOCK_TIME_IS_VALID(runningTime)
			&& GST_IS_BASE_SINK(sink))
		{
			const auto targetClockTime = gst_element_get_base_time(sink)
				+ runningTime
				+ gst_base_sink_get_latency(GST_BASE_SINK(sink));
			const auto currentClockTime = gst_clock_get_time(clock);
			if (targetClockTime > currentClockTime)
			{
				presentationTime += std::chrono::nanoseconds {
					static_cast<std::int64_t>(
						targetClockTime - currentClockTime)
				};
			}
		}
		if (clock != nullptr)
		{
			gst_object_unref(clock);
		}
		if (segmentEvent != nullptr)
		{
			gst_event_unref(segmentEvent);
		}
		if (sink != nullptr)
		{
			gst_object_unref(sink);
		}
		std::vector<std::pair<SubtitleCue, std::uint64_t>> pendingCues;
		{
			const std::scoped_lock lock {_subtitleClockMutex};
			if (!_videoSubtitleClockReady)
			{
				_videoTimestampOffsetUs =
					firstTransportTimestamp - normalizedTimestamp;
				_videoSubtitleClockReady = true;
			}
			_videoSubtitleTimestampUs = normalizedTimestamp
				+ _videoTimestampOffsetUs;
			_videoSubtitleClockTime = presentationTime;
			pendingCues.swap(_pendingSubtitleCues);
		}
		for (auto& [cue, revision] : pendingCues)
		{
			presentSubtitleCue(
				std::move(cue),
				revision);
		}
	}

	[[nodiscard]] std::optional<std::int64_t>
		currentVideoPresentationTimestamp() const
	{
		const auto now = std::chrono::steady_clock::now();
		const std::scoped_lock lock {_subtitleClockMutex};
		if (!_videoSubtitleClockReady)
		{
			return std::nullopt;
		}
		return _videoSubtitleTimestampUs
			+ std::chrono::duration_cast<std::chrono::microseconds>(
				now - _videoSubtitleClockTime).count();
	}

	static GstPadProbeReturn recordDecodedVideoMemory(
		GstPad *pad,
		GstPadProbeInfo *,
		gpointer userData)
	{
		auto *implementation = static_cast<Impl *>(userData);
		auto *caps = gst_pad_get_current_caps(pad);
		const auto *features = caps != nullptr && gst_caps_get_size(caps) > 0
			? gst_caps_get_features(caps, 0)
			: nullptr;
		std::string renderingPath =
			"Decoder system memory to Qt Quick OpenGL sink";
		if (features != nullptr
			&& gst_caps_features_contains(features, "memory:GLMemory"))
		{
			renderingPath =
				"Decoder GL memory to Qt Quick OpenGL sink (zero-copy)";
		}
		else if (features != nullptr
			&& gst_caps_features_contains(features, "memory:CUDAMemory"))
		{
			renderingPath =
				"Decoder CUDA memory to Qt Quick OpenGL sink";
		}
		{
			const std::scoped_lock lock {
				implementation->_diagnosticsMutex
			};
			implementation->_diagnostics.renderingPath =
				std::move(renderingPath);
		}
		if (caps != nullptr)
		{
			gst_caps_unref(caps);
		}
		return GST_PAD_PROBE_REMOVE;
	}

	static GstPadProbeReturn reportFirstRadioAudioBuffer(
		GstPad *,
		GstPadProbeInfo *information,
		gpointer userData)
	{
		auto *buffer = GST_PAD_PROBE_INFO_BUFFER(information);
		if (buffer == nullptr
			|| GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_CORRUPTED))
		{
			return GST_PAD_PROBE_OK;
		}
		auto *implementation = static_cast<Impl *>(userData);
		qCInfo(playbackLog)
			<< "Service" << implementation->_serviceId
			<< "radio audio is ready";
		implementation->report(Event::AudioReady, "Playing live radio");
		return GST_PAD_PROBE_REMOVE;
	}

	void recordEncodedVideoFormat(GstPad *pad)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		if (caps == nullptr || gst_caps_get_size(caps) == 0)
		{
			if (caps != nullptr)
			{
				gst_caps_unref(caps);
			}
			return;
		}
		const auto *structure = gst_caps_get_structure(caps, 0);
		const auto *capsName = gst_structure_get_name(structure);
		const auto *profile = gst_structure_get_string(structure, "profile");
		std::string codec = capsName != nullptr ? capsName : "Unknown";
		if (g_strcmp0(capsName, "video/mpeg") == 0)
		{
			int mpegVersion = 0;
			if (gst_structure_get_int(structure, "mpegversion", &mpegVersion))
			{
				codec = "MPEG-" + std::to_string(mpegVersion);
			}
		}
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics.codec = std::move(codec);
			_diagnostics.profile = profile != nullptr ? profile : "Unknown";
		}
		gst_caps_unref(caps);
	}

	void recordEncodedAudioFormat(GstPad *pad)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		if (caps == nullptr || gst_caps_get_size(caps) == 0)
		{
			if (caps != nullptr)
			{
				gst_caps_unref(caps);
			}
			return;
		}
		const auto *structure = gst_caps_get_structure(caps, 0);
		const auto *capsName = gst_structure_get_name(structure);
		std::string codec = capsName != nullptr ? capsName : "Unknown";
		if (g_strcmp0(capsName, "audio/mpeg") == 0)
		{
			int mpegVersion = 0;
			int layer = 0;
			gst_structure_get_int(structure, "mpegversion", &mpegVersion);
			gst_structure_get_int(structure, "layer", &layer);
			if (mpegVersion == 1 && layer > 0)
			{
				codec = "MPEG-1 Layer " + std::to_string(layer);
			}
			else if (mpegVersion == 1)
			{
				codec = "MPEG audio";
			}
			else if (mpegVersion == 2 || mpegVersion == 4)
			{
				codec = "AAC (MPEG-" + std::to_string(mpegVersion) + ")";
			}
		}
		else if (g_strcmp0(capsName, "audio/x-ac3") == 0)
		{
			codec = "AC-3";
		}
		else if (g_strcmp0(capsName, "audio/x-eac3") == 0)
		{
			codec = "E-AC-3";
		}
		else if (g_strcmp0(capsName, "audio/x-dts") == 0)
		{
			codec = "DTS";
		}
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics.audioCodec = std::move(codec);
		}
		gst_caps_unref(caps);
	}

	void recordDecodedAudioFormat(GstPad *pad)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		if (caps == nullptr || gst_caps_get_size(caps) == 0)
		{
			if (caps != nullptr)
			{
				gst_caps_unref(caps);
			}
			return;
		}
		const auto *structure = gst_caps_get_structure(caps, 0);
		int sampleRate = 0;
		int channels = 0;
		gst_structure_get_int(structure, "rate", &sampleRate);
		gst_structure_get_int(structure, "channels", &channels);
		const auto *sampleFormat = gst_structure_get_string(structure, "format");
		const std::scoped_lock lock {_diagnosticsMutex};
		_diagnostics.audioFormat =
			std::to_string(sampleRate)
			+ " Hz / "
			+ std::to_string(channels)
			+ " channels / "
			+ (sampleFormat != nullptr ? sampleFormat : "Unknown format");
		gst_caps_unref(caps);
	}

	void recordVideoFormat(GstPad *pad)
	{
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			if (_diagnostics.decodedWidth > 0)
			{
				return;
			}
		}
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr || gst_caps_get_size(caps) == 0)
		{
			if (caps != nullptr)
			{
				gst_caps_unref(caps);
			}
			return;
		}
		const auto *structure = gst_caps_get_structure(caps, 0);
		int width = 0;
		int height = 0;
		int frameRateNumerator = 0;
		int frameRateDenominator = 1;
		gst_structure_get_int(structure, "width", &width);
		gst_structure_get_int(structure, "height", &height);
		gst_structure_get_fraction(
			structure,
			"framerate",
			&frameRateNumerator,
			&frameRateDenominator);
		const auto *pixelFormat = gst_structure_get_string(structure, "format");
		const auto *colorimetry = gst_structure_get_string(
			structure,
			"colorimetry");
		const auto *colorRange = gst_structure_get_string(
			structure,
			"color-range");
		const auto *interlaceMode = gst_structure_get_string(
			structure,
			"interlace-mode");
		{
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics.decodedWidth = width;
			_diagnostics.decodedHeight = height;
			_diagnostics.frameRate = frameRateDenominator > 0
				? static_cast<double>(frameRateNumerator) / frameRateDenominator
				: 0.0;
			_diagnostics.pixelFormat = pixelFormat != nullptr
				? pixelFormat
				: "Unknown";
			_diagnostics.colorSpace = colorimetry != nullptr
				? colorimetry
				: "Unknown";
			_diagnostics.colorRange = colorRange != nullptr
				? colorRange
				: "Unknown";
			_diagnostics.scanType = interlaceMode != nullptr
				? interlaceMode
				: "Unknown";
		}
		gst_caps_unref(caps);
	}

	// Links a parsebin pad of a file: the first video stream, the selected
	// audio stream, and a discarding sink for every other stream.
	void linkFilePad(GstPad *pad)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		const auto *structure = caps != nullptr && gst_caps_get_size(caps) > 0
			? gst_caps_get_structure(caps, 0) : nullptr;
		const std::string media = structure != nullptr
			? gst_structure_get_name(structure) : "";
		if (caps != nullptr)
		{
			gst_caps_unref(caps);
		}
		qCDebug(playbackLog).noquote()
			<< "File demux pad" << GST_PAD_NAME(pad) << "caps:" << padCapsDescription(pad);
		GstElement *target = nullptr;
		if (media.starts_with("video/") && _videoQueue != nullptr)
		{
			auto *sinkPad = gst_element_get_static_pad(_videoQueue, "sink");
			if (!gst_pad_is_linked(sinkPad))
			{
				target = _videoQueue;
				recordEncodedVideoFormat(pad);
			}
			gst_object_unref(sinkPad);
		}
		else if (media.starts_with("audio/") && _audioQueue != nullptr)
		{
			const auto ordinal = _fileAudioPads++;
			auto *sinkPad = gst_element_get_static_pad(_audioQueue, "sink");
			if (!gst_pad_is_linked(sinkPad)
				&& (_audioPid < 0 || _audioPid == ordinal))
			{
				target = _audioQueue;
				recordEncodedAudioFormat(pad);
				qCInfo(playbackLog) << "Linked file audio stream" << ordinal;
			}
			gst_object_unref(sinkPad);
		}
		if (target == nullptr)
		{
			// Unused streams must still be consumed, or the demuxer can stall.
			auto *discard = gst_element_factory_make("fakesink", nullptr);
			if (discard == nullptr)
			{
				return;
			}
			g_object_set(discard, "sync", FALSE, "async", FALSE, nullptr);
			GstElement *pipeline = nullptr;
			{
				const std::scoped_lock lock {_mutex};
				if (_pipeline != nullptr)
				{
					pipeline = GST_ELEMENT(gst_object_ref(_pipeline));
				}
			}
			if (pipeline == nullptr)
			{
				gst_object_unref(discard);
				return;
			}
			gst_bin_add(GST_BIN(pipeline), discard);
			// Neither synchronised nor prerolling, the sink can run at once.
			// Following the parent can leave it flushing while the pipeline
			// prerolls, and a flushing pad stops the whole demuxer.
			gst_element_set_state(discard, GST_STATE_PLAYING);
			gst_object_unref(pipeline);
			target = discard;
		}
		auto *sinkPad = gst_element_get_static_pad(target, "sink");
		const auto result = gst_pad_link(pad, sinkPad);
		gst_object_unref(sinkPad);
		if (result != GST_PAD_LINK_OK)
		{
			qCWarning(playbackLog) << "Could not link file pad"
				<< GST_PAD_NAME(pad) << "result" << result;
		}
	}

	void linkDemuxPad(GstPad *pad)
	{
		if (_fileInput)
		{
			linkFilePad(pad);
			return;
		}
		const auto *name = GST_PAD_NAME(pad);
		qCDebug(playbackLog).noquote()
			<< "Service" << _serviceId << "demux pad" << name
			<< "caps:" << padCapsDescription(pad);
		if (g_str_has_prefix(name, "audio_"))
		{
			const auto padName = QString::fromUtf8(name);
			bool pidValid = false;
			const auto padPid = padName.mid(
				padName.lastIndexOf(QLatin1Char {'_'}) + 1).toInt(
					&pidValid,
					16);
			if (!pidValid)
			{
				return;
			}
			if (_audioPid >= 0 && _audioPid != padPid)
			{
				qCDebug(playbackLog)
					<< "Service" << _serviceId
					<< "ignored unselected audio PID" << padPid;
				return;
			}
			if (_audioPid < 0)
			{
				_audioPid = padPid;
			}
			recordEncodedAudioFormat(pad);
			auto *sinkPad = gst_element_get_static_pad(_audioQueue, "sink");
			const auto result = gst_pad_link(pad, sinkPad);
			gst_object_unref(sinkPad);
			if (result != GST_PAD_LINK_OK)
			{
				qCWarning(playbackLog)
					<< "Service" << _serviceId
					<< "could not link audio PID" << padPid
					<< "result" << result;
			}
			else
			{
				qCInfo(playbackLog)
					<< "Service" << _serviceId
					<< "linked selected audio PID" << padPid;
			}
			return;
		}
		if (g_str_has_prefix(name, "subpicture_"))
		{
			return;
		}
		auto *target = g_str_has_prefix(name, "video_")
			? _videoQueue
			: nullptr;
		if (target == nullptr)
		{
			return;
		}
		recordEncodedVideoFormat(pad);
		auto *sinkPad = gst_element_get_static_pad(target, "sink");
		if (!gst_pad_is_linked(sinkPad))
		{
			const auto result = gst_pad_link(pad, sinkPad);
			if (result != GST_PAD_LINK_OK)
			{
				qCWarning(playbackLog)
					<< "Service" << _serviceId << "could not link demux pad"
					<< name << "result" << result;
			}
		}
		else
		{
			qCDebug(playbackLog)
				<< "Service" << _serviceId
				<< "ignored additional video pad" << name;
		}
		gst_object_unref(sinkPad);
	}

	void presentSubtitleCues(
		std::vector<SubtitleCue> cues,
		std::uint64_t subtitleRevision)
	{
		if (cues.empty() || _subtitleItem == nullptr)
		{
			return;
		}
		for (auto& cue : cues)
		{
			presentSubtitleCue(
				std::move(cue),
				subtitleRevision);
		}
	}

	void presentSubtitleCue(
		SubtitleCue cue,
		std::uint64_t subtitleRevision)
	{
		auto delay = std::chrono::milliseconds {cue.startMilliseconds};
		if (cue.presentationTimestampMicroseconds > 0)
		{
			const auto now = std::chrono::steady_clock::now();
			std::chrono::steady_clock::time_point target;
			{
				const std::scoped_lock lock {_subtitleClockMutex};
				if (!_videoSubtitleClockReady)
				{
					_pendingSubtitleCues.emplace_back(
						std::move(cue),
						subtitleRevision);
					return;
				}
				target = _videoSubtitleClockTime
					+ std::chrono::microseconds {
						cue.presentationTimestampMicroseconds
						- _videoSubtitleTimestampUs
					}
					+ delay;
			}
			delay = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::max(target - now, std::chrono::steady_clock::duration::zero()));
		}
		const QPointer item {_subtitleItem};
		const auto presentationActive = _subtitlePresentationActive;
		const auto presentationRevision = _subtitlePresentationRevision;
		QTimer::singleShot(
			delay,
			Qt::PreciseTimer,
			item,
			[item,
			 presentationActive,
			 presentationRevision,
			 subtitleRevision,
			 cue = std::move(cue)]() mutable
			{
				if (item != nullptr
					&& presentationActive
					&& *presentationActive
					&& presentationRevision
					&& presentationRevision->load() == subtitleRevision)
				{
					item->showCue(std::move(cue));
				}
			});
	}

	void linkVideoDecodedPad(GstPad *pad)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		const auto *structure = caps != nullptr && gst_caps_get_size(caps) > 0
			? gst_caps_get_structure(caps, 0)
			: nullptr;
		const auto *interlaceMode = structure != nullptr
			? gst_structure_get_string(structure, "interlace-mode")
			: nullptr;
		const auto progressive = g_strcmp0(interlaceMode, "progressive") == 0;
		const std::string scanType = interlaceMode != nullptr
			? interlaceMode
			: "unknown scan type";
		if (caps != nullptr)
		{
			gst_caps_unref(caps);
		}

		GstElement *target = _glUpload;
		if (progressive)
		{
			qCInfo(playbackLog)
				<< "Service" << _serviceId
				<< "selected the direct GPU/GL video path";
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics.renderingPath =
				"Decoded frame to Qt Quick OpenGL sink (zero-copy when supported)";
			gst_pad_add_probe(
				pad,
				GST_PAD_PROBE_TYPE_BUFFER,
				recordDecodedVideoMemory,
				this,
				nullptr);
		}
		else
		{
			// The CPU deinterlacer keeps previous frames as references, so the
			// decoder must output system memory here. Constrain the branch entry,
			// not only the deinterlacer input: a decoder that negotiated device
			// memory before this pad was linked then renegotiates. Otherwise
			// videoconvert accepts the device frames, the deinterlacer pins the
			// decoder's few output surfaces, and every later frame fails to decode.
			// A further decoded pad reuses the chain built for the first one;
			// linking it again would fail.
			auto *systemMemoryOutput = gst_element_get_static_pad(_videoSystemMemory, "src");
			const auto chainBuilt = gst_pad_is_linked(systemMemoryOutput);
			gst_object_unref(systemMemoryOutput);
			auto linked = true;
			if (!chainBuilt)
			{
				configureGStreamerDeinterlace(_videoDeinterlace, scanType != "interleaved");
				auto *systemMemoryCaps = gst_caps_from_string("video/x-raw");
				g_object_set(_videoSystemMemory, "caps", systemMemoryCaps, nullptr);
				linked = gst_element_link(_videoSystemMemory, _videoConvert)
					&& gst_element_link_filtered(_videoConvert,
						_videoDeinterlace, systemMemoryCaps)
					&& gst_element_link(_videoDeinterlace, _glUpload);
				gst_caps_unref(systemMemoryCaps);
			}
			if (!linked)
			{
				report(
					Event::Error,
					"Unable to link the GStreamer deinterlacing path");
				return;
			}
			target = _videoSystemMemory;
			qCInfo(playbackLog)
				<< "Service" << _serviceId
				<< "selected the system-memory deinterlacing path for"
				<< scanType;
			const std::scoped_lock lock {_diagnosticsMutex};
			_diagnostics.renderingPath =
				"System-memory conversion and deinterlacing to Qt Quick OpenGL sink";
		}
		linkDecodedPad(pad, target, "video/");
	}

	void linkDecodedPad(
		GstPad *pad,
		GstElement *target,
		const char *capsPrefix)
	{
		auto *caps = gst_pad_get_current_caps(pad);
		if (caps == nullptr)
		{
			caps = gst_pad_query_caps(pad, nullptr);
		}
		const auto *structure = caps != nullptr && gst_caps_get_size(caps) > 0
			? gst_caps_get_structure(caps, 0)
			: nullptr;
		const auto *name = structure != nullptr
			? gst_structure_get_name(structure)
			: "";
		qCDebug(playbackLog).noquote()
			<< "Service" << _serviceId << "decoded pad"
			<< GST_PAD_NAME(pad) << "caps:"
			<< padCapsDescription(pad);
		if (!g_str_has_prefix(name, capsPrefix))
		{
			if (caps != nullptr)
			{
				gst_caps_unref(caps);
			}
			return;
		}
		auto *sinkPad = gst_element_get_static_pad(target, "sink");
		if (!gst_pad_is_linked(sinkPad))
		{
			const auto result = gst_pad_link(pad, sinkPad);
			if (result != GST_PAD_LINK_OK)
			{
				qCWarning(playbackLog)
					<< "Service" << _serviceId << "could not link decoded pad"
					<< GST_PAD_NAME(pad) << "result" << result;
			}
		}
		gst_object_unref(sinkPad);
		if (caps != nullptr)
		{
			gst_caps_unref(caps);
		}
	}

	void monitorBus(
		GstBus *bus,
		GstElement *pipeline,
		std::stop_token stopToken)
	{
		while (!stopToken.stop_requested())
		{
			auto *message = gst_bus_timed_pop_filtered(
				bus,
				100 * GST_MSECOND,
				static_cast<GstMessageType>(
					GST_MESSAGE_ERROR
					| GST_MESSAGE_WARNING
					| GST_MESSAGE_EOS
					| GST_MESSAGE_ASYNC_DONE
					| GST_MESSAGE_STATE_CHANGED));
			if (message == nullptr)
			{
				continue;
			}
			if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR)
			{
				GError *error = nullptr;
				char *debugDetails = nullptr;
				gst_message_parse_error(message, &error, &debugDetails);
				qCCritical(playbackLog).noquote()
					<< "Service" << _serviceId << "GStreamer error from"
					<< GST_OBJECT_NAME(GST_MESSAGE_SRC(message)) << ":"
					<< (error != nullptr ? error->message : "unknown error")
					<< (debugDetails != nullptr ? debugDetails : "");
				report(
					Event::Error,
					error != nullptr ? error->message : "Unknown GStreamer error");
				g_clear_error(&error);
				g_free(debugDetails);
			}
			else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_WARNING)
			{
				GError *error = nullptr;
				char *debugDetails = nullptr;
				gst_message_parse_warning(message, &error, &debugDetails);
				qCWarning(playbackLog).noquote()
					<< "Service" << _serviceId << "GStreamer warning from"
					<< GST_OBJECT_NAME(GST_MESSAGE_SRC(message)) << ":"
					<< (error != nullptr ? error->message : "unknown warning")
					<< (debugDetails != nullptr ? debugDetails : "");
				g_clear_error(&error);
				g_free(debugDetails);
			}
			else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS)
			{
				if (_fileInput)
				{
					qCInfo(playbackLog) << "The file reached its end";
					_fileEndReported = true;
					report(Event::EndOfStream, "End of the file");
				}
				else
				{
					qCWarning(playbackLog)
						<< "Service" << _serviceId << "reached end of stream";
					report(Event::Stopped, "The live transport stream ended");
				}
			}
			else if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ASYNC_DONE)
			{
				const auto seek = _pendingFileSeek.exchange(GST_CLOCK_TIME_NONE);
				if (seek != GST_CLOCK_TIME_NONE && !_presentationHeld)
				{
					// Prerolled at the start of the file: move to the
					// requested position, then play.
					if (!gst_element_seek_simple(
						pipeline,
						GST_FORMAT_TIME,
						static_cast<GstSeekFlags>(
							GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT),
						static_cast<gint64>(seek)))
					{
						qCWarning(playbackLog) << "Unable to seek the file to"
							<< seek / GST_MSECOND << "ms";
					}
					gst_element_set_state(pipeline, GST_STATE_PLAYING);
				}
			}
			else if (GST_MESSAGE_SRC(message) == GST_OBJECT(pipeline))
			{
				GstState previousState {};
				GstState currentState {};
				GstState pendingState {};
				gst_message_parse_state_changed(
					message,
					&previousState,
					&currentState,
					&pendingState);
				qCDebug(playbackLog)
					<< "Service" << _serviceId << "pipeline state"
					<< gst_element_state_get_name(previousState) << "->"
					<< gst_element_state_get_name(currentState)
					<< "pending"
					<< gst_element_state_get_name(pendingState);
				if (currentState == GST_STATE_PLAYING)
				{
					report(
						Event::Playing,
						_expectsVideo
							? "Playing live television"
							: "Playing live radio");
				}
			}
			gst_message_unref(message);
		}
	}

	void report(
		Event event,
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

	mutable std::mutex _mutex;
	mutable std::mutex _diagnosticsMutex;
	mutable std::mutex _subtitleMutex;
	mutable std::mutex _subtitleClockMutex;
	PlaybackDiagnostics _diagnostics;
	TransportStreamPidFilter _startupFilter;
	GstElement *_pipeline {};
	GstAppSrc *_source {};
	GstElement *_videoQueue {};
	GstElement *_audioQueue {};
	GstElement *_audioSink {};
	GstElement *_videoSystemMemory {};
	GstElement *_videoConvert {};
	GstElement *_videoDeinterlace {};
	GstElement *_glUpload {};
	GstElement *_audioConvert {};
	GstElement *_audioVolume {};
	GstElement *_videoSink {};
	std::atomic_bool _toneMappingEnabled {true};
	GstClockTime _lastAudioBufferEnd {GST_CLOCK_TIME_NONE};
	// Audio headroom diagnostics, guarded by _diagnosticsMutex; the minimum
	// covers the interval since the previous diagnostics refresh.
	mutable GstClockTimeDiff _minimumAudioHeadroom {
		std::numeric_limits<GstClockTimeDiff>::max()
	};
	std::uint64_t _lateAudioBuffers {};
	mutable std::atomic<GstClockTime> _effectiveLatency {GST_CLOCK_TIME_NONE};
	// The audio sink inside autoaudiosink; its configured latency is the
	// deadline used by the audio headroom diagnostic.
	std::atomic<GstElement *> _actualAudioSink {};
	std::jthread _busThread;
	EventCallback _eventCallback;
	PlaybackSubtitleAvailabilityCallback _subtitleAvailabilityCallback;
	QPointer<SubtitleItem> _subtitleItem;
	SubtitleStreamEngine _subtitleEngine;
	TransportStreamTimestampExtractor _videoTimestampExtractor;
	TransportStreamTimestampExtractor _subtitleVideoTimestampExtractor;
	std::vector<std::pair<SubtitleCue, std::uint64_t>> _pendingSubtitleCues;
	std::atomic_int64_t _firstVideoTransportTimestampUs {
		NoTransportTimestamp
	};
	std::atomic_int64_t _latestVideoTransportTimestampUs {
		NoTransportTimestamp
	};
	std::atomic_int64_t _latestSubtitleTransportTimestampUs {
		NoTransportTimestamp
	};
	std::chrono::steady_clock::time_point _videoSubtitleClockTime;
	std::int64_t _videoTimestampOffsetUs {};
	std::int64_t _videoSubtitleTimestampUs {};
	bool _videoSubtitleClockReady {};
	std::shared_ptr<std::atomic_bool> _subtitlePresentationActive;
	std::shared_ptr<std::atomic_uint64_t> _subtitlePresentationRevision;
	int _serviceId {};
	int _audioPid {-1};
	double _volume {0.7};
	bool _previewOnly {};
	std::atomic<bool> _previewFrameShown {};
	std::atomic<bool> _presentationHeld {};
	bool _fileInput {};
	int _fileAudioPads {};
	std::atomic<GstClockTime> _pendingFileSeek {GST_CLOCK_TIME_NONE};
	std::atomic<bool> _fileEndReported {};
	std::atomic<double> _reportedDisplayAspectRatio {};
	HardwareDecoderPreference _hardwareDecoderPreference;
	bool _expectsVideo {true};
	bool _filteringStartup {};
	bool _inputFailed {};
};

GStreamerPlaybackBackend::GStreamerPlaybackBackend()
	: _impl(std::make_unique<Impl>())
{
}

GStreamerPlaybackBackend::~GStreamerPlaybackBackend() = default;

std::string GStreamerPlaybackBackend::initializeQtQuickVideo()
{
	gst_init(nullptr, nullptr);
	refreshRuntimePlugin("nvcodec", "nvh265dec");
	guint major = 0;
	guint minor = 0;
	guint micro = 0;
	guint nano = 0;
	gst_version(&major, &minor, &micro, &nano);
	qCInfo(playbackLog)
		<< "Initialized GStreamer"
		<< QStringLiteral("%1.%2.%3.%4")
			.arg(major)
			.arg(minor)
			.arg(micro)
			.arg(nano);
	auto *sink = gst_element_factory_make("qml6glsink", nullptr);
	if (sink == nullptr)
	{
		return missingElementMessage("qml6glsink");
	}
	gst_object_unref(sink);
	return {};
}

bool GStreamerPlaybackBackend::start(
	const PlaybackServiceSelection& service,
	EventCallback eventCallback,
	PlaybackSubtitleAvailabilityCallback subtitleAvailabilityCallback)
{
	return _impl->start(
		service,
		_videoItem,
		_subtitleItem,
		std::move(eventCallback),
		std::move(subtitleAvailabilityCallback));
}

void GStreamerPlaybackBackend::push(
	std::span<const std::byte> transportStream)
{
	_impl->push(transportStream);
}

PlaybackDiagnostics GStreamerPlaybackBackend::diagnostics() const
{
	return _impl->diagnostics();
}

PlaybackAudioSwitchMode GStreamerPlaybackBackend::audioSwitchMode() const
{
	return PlaybackAudioSwitchMode::Restart;
}

bool GStreamerPlaybackBackend::selectSubtitleStream(
	std::optional<PlaybackSubtitleSelection> selection)
{
	return _impl->selectSubtitleStream(std::move(selection));
}

void GStreamerPlaybackBackend::setSubtitleStreams(
	std::span<const PlaybackSubtitleSelection> streams)
{
	_impl->setSubtitleStreams(streams);
}

void GStreamerPlaybackBackend::setHardwareDecoderPreference(
	const HardwareDecoderPreference& preference)
{
	_impl->setHardwareDecoderPreference(preference);
}

void GStreamerPlaybackBackend::setToneMappingEnabled(bool enabled)
{
	_impl->setToneMappingEnabled(enabled);
}

void GStreamerPlaybackBackend::setVolume(double volume)
{
	_impl->setVolume(volume);
}

void GStreamerPlaybackBackend::holdPresentation()
{
	_impl->holdPresentation();
}

std::optional<std::int64_t> GStreamerPlaybackBackend::mediaPositionMilliseconds() const
{
	return _impl->mediaPositionMilliseconds();
}

void GStreamerPlaybackBackend::stop()
{
	_impl->stop();
}

std::size_t GStreamerPlaybackBackend::inputCapacity() const
{
	return _impl->inputCapacity();
}

void GStreamerPlaybackBackend::setVideoItem(QQuickItem *videoItem)
{
	_videoItem = videoItem;
}

void GStreamerPlaybackBackend::setSubtitleItem(SubtitleItem *subtitleItem)
{
	_subtitleItem = subtitleItem;
}

#else

class GStreamerPlaybackBackend::Impl
{
};

GStreamerPlaybackBackend::GStreamerPlaybackBackend()
	: _impl(std::make_unique<Impl>())
{
}

GStreamerPlaybackBackend::~GStreamerPlaybackBackend() = default;

std::string GStreamerPlaybackBackend::initializeQtQuickVideo()
{
	return {};
}

bool GStreamerPlaybackBackend::start(
	const PlaybackServiceSelection&,
	EventCallback eventCallback,
	PlaybackSubtitleAvailabilityCallback)
{
	if (eventCallback)
	{
		eventCallback(
			Event::Error,
			"GStreamer playback is unavailable on this platform",
			0.0);
	}
	return false;
}

void GStreamerPlaybackBackend::push(std::span<const std::byte>)
{
}

PlaybackDiagnostics GStreamerPlaybackBackend::diagnostics() const
{
	return {
		.backend = "GStreamer"
	};
}

PlaybackAudioSwitchMode GStreamerPlaybackBackend::audioSwitchMode() const
{
	return PlaybackAudioSwitchMode::Restart;
}

bool GStreamerPlaybackBackend::selectSubtitleStream(
	std::optional<PlaybackSubtitleSelection>)
{
	return false;
}

void GStreamerPlaybackBackend::setSubtitleStreams(
	std::span<const PlaybackSubtitleSelection>)
{
}

void GStreamerPlaybackBackend::setHardwareDecoderPreference(
	const HardwareDecoderPreference&)
{
}

void GStreamerPlaybackBackend::setToneMappingEnabled(bool)
{
}

void GStreamerPlaybackBackend::setVolume(double)
{
}

void GStreamerPlaybackBackend::holdPresentation()
{
}

std::optional<std::int64_t> GStreamerPlaybackBackend::mediaPositionMilliseconds() const
{
	return std::nullopt;
}

void GStreamerPlaybackBackend::stop()
{
}

std::size_t GStreamerPlaybackBackend::inputCapacity() const
{
	return 0;
}

void GStreamerPlaybackBackend::setVideoItem(QQuickItem *videoItem)
{
	_videoItem = videoItem;
}

void GStreamerPlaybackBackend::setSubtitleItem(SubtitleItem *subtitleItem)
{
	_subtitleItem = subtitleItem;
}

#endif
