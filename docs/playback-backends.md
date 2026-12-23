# Playback backends

OpenTVViewer has two live-playback backends: GStreamer and FFmpeg. They receive
the same selected channel, volume, hardware-decoding preference, event callback,
and transport-stream bytes through `PlaybackBackend`. The implementations remain
separate after that boundary because their demuxing, clocks, buffering, audio
output, and rendering models are fundamentally different.

The former `QMediaPlayer` backend was removed. It was not reliable with the
non-seekable, continuously growing MPEG transport stream used for live DVB. The
FFmpeg backend still uses Qt's low-level `QAudioSink` as a cross-platform PCM
device. This does not use Qt for transport-stream parsing, codec selection,
decoding, synchronization, or video rendering.

## Shared input and control

### UI execution boundary

Channel selection must not wait for tuning, decoder startup, old-session cleanup,
or storage. `PlaybackController` submits immutable request snapshots through
`LatestTaskDispatcher` to `PlaybackWorker`; it never calls the opening sequence
inline. Superseded requests are discarded before teardown or startup begins.
An in-progress request also checks the requested generation before publishing
or starting the replacement stream. New selections remain available throughout.

Qt programme properties read `ChannelSessionData` memory snapshots. Its worker
owns the SQLite connection and persists the selected channel in
`channel-session.ini`, separate from UI-owned settings. An uncached programme
query returns immediately and emits a change notification when data arrives.
Only application shutdown drains pending storage writes synchronously.

`opentv-channel-responsiveness-tests` deliberately stalls backend execution and
locks database writes while the Qt event loop submits further selections and
reads programme snapshots. Keep these tests when changing the opening path;
moving a blocking call into a queued **GUI** callback does not satisfy this
boundary.

The live data path before either backend is:

```text
Linux DVB tuner
    -> full transponder transport stream
    -> optional DVBAPI ECM/CW handling and CSA descrambling
    -> selected PlaybackBackend
```

Packets that remain marked as scrambled after the descrambling step are replaced
with null packets. Consequently, neither backend should receive encrypted PES
payload as codec input. This is especially important during channel startup,
before the first usable control word arrives.

For encrypted GStreamer television playback, backend input is additionally held
until the next clear video payload-unit boundary. The startup filter then emits
the selected PAT and PMT followed by that complete video PES start. This prevents
the dynamic pipeline from being initialized with the middle of a payload that
became clear partway through, without adding a fixed multi-second startup delay.

The worker-side implementation of `PlaybackController` owns both backends and
routes the following common behavior through `PlaybackBackend`:

- start, input delivery, diagnostics, volume, hardware-decoding mode, and stop;
- holding the presentation for a pause: GStreamer drops further frames and
  pauses its pipeline, FFmpeg stops queueing frames and suspends its audio
  sink. A held session is never resumed; the controller restarts playback at
  the paused position through the normal timeshift seek;
- the audio-track switching capability: FFmpeg switches in place, while
  GStreamer restarts its pipeline without retuning the DVB frontend.

The viewer does not receive `PlaybackController` directly. `PlaybackViewModel`
copies controller state in response to controller signals and turns UI commands
into request signals. `PlaybackVideoOutput` is the only adapter that knows about
both renderer items and the Qt Quick surface. It owns renderer creation, sizing,
visibility, and window updates. The controller selects an abstract renderer and
does not inspect the QML object tree or calculate UI geometry.

`PlaybackController` itself remains on the GUI thread as a non-blocking facade.
It snapshots each channel and tuner request, posts playback commands to one
serialized `PlaybackWorker` thread, and publishes worker state back through
queued signals. Tuning, backend startup and teardown, decoder joins, and audio
shutdown therefore cannot stall Qt Quick input or bindings. Generation numbers
invalidate superseded channel requests. Teardown stops the backend before
joining the tuner capture thread. FFmpeg cancels input and presentation, joins
its decode workers, then resets the audio sink on its audio thread before
stopping that thread and releasing the devices.

The backend choice, hardware-decoding mode, and decoder device are staged in
Settings until Apply is pressed. Applying any of these changes restarts the
active channel. A saved value for the removed Qt backend is interpreted as
GStreamer.

Initial application playback is requested after the Qt Quick scene graph has
been initialized. Later starts are posted directly to the playback worker and do
not wait for another rendered frame, because minimized XWayland windows may stop
emitting frame-completion notifications while audio must remain active.

## Development hooks

These environment variables support reproducible investigation without changing
stored settings:

- `OPENTV_PLAYBACK_BACKEND=gstreamer|ffmpeg` selects the backend for one run.
- `OPENTV_AUTOMATION="channel:<identity>;wait:<s>;seek:<s back>;live;quit"` runs
  a scripted sequence after startup. Channel identities use the
  `namespace:tsid:onid:sid` form shown in the log. Further steps: `pause`,
  `resume`, `record` (toggles), `save:<from s back>:<to s back>`,
  `open:<path>`, `stop`, `backend:<gstreamer|ffmpeg>`, `timeshift:<on|off>` and
  `fault:<backend|silence|audio>`, which injects a backend error, drops tuner
  data, or makes the FFmpeg backend reopen its audio output, to exercise
  recovery. `scan:<tuner>:<position>:<kHz>` searches one transponder
  and logs the search status; it rewrites the channel list, so run it with a
  copy of the data directory (`XDG_DATA_HOME`).
  `backend` and `timeshift` store the setting like the settings window, so run
  them against a copy of the configuration (`XDG_CONFIG_HOME`). `quit` stops an active recording first, because quitting
  while recording otherwise asks for confirmation.
  `window` opens another window and targets it, `target:<index>` targets a
  window, `action:<objectName>` triggers a window action, and
  `grab:<path>` saves an image of what the targeted window shows.
- `OPENTV_CAPTURE_TS=<prefix>` writes each backend session's exact input to
  `<prefix>-<service>-<session>.ts`, with push times in a `.times` file, for
  offline replay.
- `OPENTV_GSTREAMER_DEMUX_LATENCY_MS=<ms>` overrides the `tsdemux` latency.

With `--log playback=debug`, both backends log frame counts once per second.
The GStreamer backend also logs audio headroom (time by which audio reaches the
sink before its deadline), late audio buffers and queue levels.

## Viewer windows and tuners

`ViewerWindowManager` owns the viewer windows. Each window has a
`ViewerSession` (its channel), a `PlaybackController`, a video output and a
window state; `AppController`, the OSCam process manager and the `TunerPool`
are shared. A further launch connects to the running viewer through a local
socket and asks it to open a window.

`TunerPool` keeps one DVB session per frontend. A controller acquires a
lease for one service of its channel's transponder: a frontend already
receiving the transponder is shared, otherwise the first idle enabled
frontend is tuned. Each service on a tuner has one `ServiceStream`, shared by
every lease of that service: on its own thread it descrambles the
transponder through OSCam when the service is encrypted (one DVBAPI
connection per stream, with its own adapter and CA device number), reduces
it to the service's PIDs, and delivers the result to each lease. A busy frontend is never
retuned for another viewer. The capture thread calls subscribers while
holding the entry lock, so a released subscriber is never called again; the
session stops when its last lease is released. A window always switches to
the channel it is asked for: when no tuner is free, it shows a black picture
with a notice and waits in the pool's line, and it starts on its own when a
tuner it can use becomes free. Free tuners go to waiters first come, first
served, among those that can use them. A channel change keeps the previous
lease until the new channel has acquired, so zapping within a transponder
never loses the tuner to a waiting window. `ViewerSession` asks the pool
whether a channel is receivable for its window (an idle frontend, one on the
same transponder, or one used only by this window), which the favourites
views use to dim channels.

## Recording and file playback

`RecordingManager` (one per process, next to the tuner pool) runs the
recordings on its own thread. Each recording holds its own `TunerPool` lease of
the service, owned by the recording rather than a window, so it continues when
the window that started it changes channel, plays a file, stops or closes; only
quitting ends it (after asking). It receives the shared, descrambled and
service-filtered `ServiceStream` (single-program PAT, PMT, PCR, video, audio,
subtitle and teletext PIDs) and starts at the next video random-access point,
with the programme tables first. A window shows and controls the recording of
its current channel; the window that started a recording gets its notices.

Saved timeshift ranges come from the window's cache. `TransportStreamFileWriter`
writes on its own thread with a bounded queue, so slow storage cannot block
anything upstream; an overflow or write error ends the recording and is
reported. A save that is still running when the cache is reset (channel
change, stop) keeps the part it needs and finishes in the background.

With the Matroska format, `MatroskaRecordingWriter` demultiplexes the same
stream with libavformat on its writer thread and remuxes it without
re-encoding. Streams Matroska cannot hold (teletext, LATM AAC) are left out;
packets before the first timestamp or with non-increasing timestamps are
dropped, because Matroska requires monotonic timestamps per stream.

Transport-stream file playback opens the file as read-only `TimeshiftBuffer`
storage. The
programme is taken from the first PAT/PMT in the file, the file is indexed for
PCR time and video access points in small steps while it plays, and the
timeshift feed, seek and pause logic is reused unchanged, so both backends
behave identically. The end of the file holds the bar at the end; Play then
restarts from the beginning.

Other files are probed with libavformat (`MediaFileProbe`) and passed to the
backend as a file path. GStreamer reads them with `filesrc` and `parsebin`,
links the first video and the selected audio stream to its usual branches and
consumes unused streams with fakesinks; a start position is applied by a
key-unit seek after preroll. FFmpeg opens the file with libavformat, seeks to
the start position and paces reading to 1.5 s ahead of its presentation
clock, because its PCM queue is bounded. Audio tracks are selected by their
ordinal among the file's audio streams. Seeking, pausing and resuming restart
the backend at a position, exactly as for timeshift; both backends report the
presented position and the end of the file.

## GStreamer

### Pipeline

```text
appsrc (live MPEG-TS, 16 MiB queue; arrival timestamps for live tuner input)
    -> tsdemux (selected program, 700 ms latency)
        |-> video queue (up to 3 s)
        |   -> decodebin
        |       |-> progressive: glupload
        |       `-> interlaced/unknown: capsfilter (system memory) -> videoconvert
        |                             -> deinterlace -> glupload
        |   -> glcolorconvert -> qml6glsink -> Qt Quick scene graph
        |
        `-> selected audio PID -> audio queue (up to 3 s)
            -> decodebin -> audioconvert -> audioresample -> volume
            -> autoaudiosink
```

The selected GStreamer audio sink is given a 500 ms device buffer and a 20 ms
target latency when it exposes those properties. These values, the 700 ms
`tsdemux` latency, and balanced 3-second audio/video branch queues are intentional
live-TV stability settings.

Live tuner input is pushed with `do-timestamp`, as GStreamer's own live capture
sources do: each buffer carries its arrival time on the pipeline clock and
`tsdemux` maps PCR onto those times. Without arrival timestamps the stream
timeline started at the first PCR while the pipeline clock started only once
video could be decoded. Audio decoded meanwhile reached the sink late, the sink
started without a buffer reserve, and PulseAudio underflowed for the whole
session. This was the intermittent GStreamer-only audio stutter, worst on
services with long keyframe intervals. Timeshift input is delivered ahead of
presentation, so it keeps PCR-only timing.

The interlaced branch accepts only system memory at its entry. A hardware
decoder that negotiated device memory before its pad was linked must then
renegotiate. Otherwise its few output surfaces can be pinned downstream.

Backends always receive whole transport packets. Timeshift reads are rounded to
188-byte packets, and the GStreamer startup filter forwards a packet it split
when it stops filtering. A lost partial packet removed one field of interlaced
H.264 video; GStreamer's H.264 decoder does not recover from that before the
next IDR picture, which froze video after timeshift seeks.

`decodebin` chooses the decoder installed for the stream. Automatic device
selection resolves to Qt's active rendering GPU when its physical device is
known; otherwise the local GStreamer registry and driver stack choose it.
Software-only mode rejects factories marked as hardware decoders.
A resolved or explicitly selected device admits only the
matching NVDEC device index or VA-API DRM render node; if it does not support
the stream, software decoding is used instead of another GPU. Progressive video
can retain GPU-backed memory through the GL upload path when the decoder and
plugins negotiate compatible memory. The current interlaced path deliberately
converts to system memory for YADIF before uploading the result to the Qt Quick
OpenGL sink.

### Strengths

- Best current hardware-decoding and potential zero-copy rendering path.
- GStreamer owns pipeline clocking, A/V synchronization, decoder negotiation,
  and audio-device selection.
- Codec and GPU support can improve through installed plugins without adding
  GPU-vendor branches to OpenTVViewer.
- Queue, sink, decoder, timing, and memory-path information is exposed in the
  playback diagnostics overlay.

### Limitations

- Runtime behavior depends on a complete and compatible plugin installation,
  including `tsdemux`, codec decoders, GL support, `qml6glsink`, and an audio
  sink.
- Interlaced video currently leaves GPU memory for system-memory deinterlacing,
  so hardware decoding does not make the complete video path zero-copy.
- Changing the audio PID requires rebuilding the GStreamer pipeline. The tuner
  remains tuned, but playback buffers and decoder state start again.
- The deliberate demux and audio buffering improve stability at the cost of
  startup latency.
- `autoaudiosink` can select different audio implementations on different
  systems; the requested buffer properties are applied only when supported.

## FFmpeg

### Pipeline

```text
transport-stream PID filter and single-program PAT rewrite
    -> blocking custom AVIO buffer
    -> libavformat MPEG-TS demuxer and selected AVProgram
        |-> libavcodec video decoder
        |   -> optional hardware frame
        |   -> transfer to system memory
        |   -> libavfilter YADIF for interlaced frames
        |   -> libswscale BGRA conversion
        |   -> timestamp-scheduled QImage
        |   -> QQuickPaintedItem -> Qt Quick scene graph
        |
        `-> selected libavcodec audio decoder
            -> libswresample (48 kHz, stereo, signed 16-bit PCM)
            -> bounded PCM buffer -> dedicated audio event thread
            -> push writer -> QAudioSink
```

The PID filter passes the selected service's PAT, PMT, PCR, video, audio, and
associated stream PIDs. It rewrites PAT data to advertise only the selected
program. FFmpeg then confirms the matching `AVProgram` and discards unrelated
programs and streams.

Automatic hardware decoding uses the same renderer-based device recommendation
as GStreamer. If the renderer cannot be identified, it tries the available
device APIs in a platform preference order: CUDA, VA-API, Vulkan, then VDPAU on Linux.
The source also defines D3D12VA, D3D11VA, DXVA2, CUDA, and Vulkan preferences for
Windows, and VideoToolbox for macOS, but the current build enables the real
FFmpeg backend only for Linux. A detected device can instead be selected
explicitly: FFmpeg receives its exact VA-API render node or CUDA device index.
Decoder initialization falls back to software when the selected device, or all
automatic candidates, cannot provide a compatible codec configuration.

Compatible VA-API/DRM frames can be imported by libplacebo; other hardware paths
download native video planes for GPU upload. BGRA/QImage rendering remains the
software fallback. Interlaced frames use YADIF. Each session has one
`PlaybackTimeline` for video deadlines, subtitle scheduling and audio startup.
The timeline starts with 700 ms of latency, then follows the audio output clock,
interpolating coarse device updates without advancing past submitted audio.
Audio begins after at least 100 ms of PCM is buffered, uses a requested 1-second
device buffer, and aligns its first PTS to that timeline. The
PCM queue is bounded to three seconds. Audio state changes are observed for
diagnostics but not overridden; Qt's sink returns from a temporary idle state
when more PCM becomes available. A precise timer on a dedicated Qt event thread
writes available PCM according to the sink's free capacity, independently of
window-system presentation events.

Audio missing from the stream, for example during a descrambling outage, must
not disappear from the audio clock. Gaps up to 250 ms are filled with silence.
Longer gaps and timestamp discontinuities restart audio output and re-anchor
the timeline to the new timestamps, so audio starts after its normal prebuffer
rather than after the length of the gap. The bounded PCM queue reports audio it
drops, and the start timestamp of the queued audio moves by the same amount;
otherwise the clock would start early and video would lag the audio.

`PlaybackAudioState` owns delayed-start revisions, the output device pointer,
partial writes and submitted-sample accounting on that audio thread. The decoder
only appends to the bounded, mutex-protected PCM queue and publishes the initial
PCM timestamp. Audio startup is checked by the audio-thread timer. On a track
change, the decoder waits for an ordered audio-thread reset: invalidate old
starts/writes, reset the sink, clear PCM and its origin timestamp, then release
the audio clock. It cannot publish new-track PCM until that operation completes.
This wait never runs on the GUI thread. Teardown keeps the audio event loop alive
until the decoder has joined, so an in-flight track reset can finish.

Video decoding has a separate worker with a bounded packet queue, so frame
download and conversion do not run inline with audio decoding. Cancellation
wakes blocked queue operations. Normal EOF draining remains a separate
lifecycle follow-up in the playback review plan.

### Strengths

- Stable comparison and fallback path with explicit control over demuxing,
  decoder selection, PID selection, presentation timing, and error reporting.
- Uses the FFmpeg libraries directly rather than depending on a runtime media
  plugin graph.
- Audio tracks can be changed in place without restarting video or retuning.
- The selected-service PID filter reduces unrelated multiplex traffic before
  probing and decoding.

### Limitations

- Hardware decoding saves codec work but not the system-memory transfer,
  deinterlacing, BGRA conversion, texture upload, or painted scaling. UHD
  playback can therefore retain substantial CPU and memory-bandwidth cost.
- A direct hardware-frame-to-Qt-RHI rendering path does not exist yet.
- A/V synchronization and buffering are application code and require more
  maintenance than GStreamer's clocked pipeline.
- Audio is always converted to 48 kHz stereo signed 16-bit PCM; passthrough and
  native multichannel output are not implemented.
- `QAudioSink` keeps the Qt Multimedia library as a build/runtime dependency,
  although the removed high-level Qt playback backend is no longer present.

## Comparison and selection

| Concern | GStreamer | FFmpeg |
| --- | --- | --- |
| Recommended use | Hardware-accelerated daily playback | Stable comparison and fallback |
| Decoder choice | Dynamic `decodebin` negotiation | Explicit libavcodec/device probing |
| Progressive GPU path | Can remain GPU-backed | Native-plane GPU rendering; VA-API DMA-BUF import where supported |
| Interlaced path | System-memory deinterlacing, then GL upload | System-memory YADIF, then GPU upload or BGRA fallback |
| A/V clock | GStreamer pipeline clock | OpenTVViewer timestamp scheduler |
| Audio output | GStreamer `autoaudiosink` | Qt `QAudioSink` fed with decoded PCM |
| Audio-track change | Pipeline restart; tuner stays active | In-place decoder change |
| Runtime dependencies | GStreamer plugin set and GPU integration | FFmpeg libraries plus Qt audio |
| Main debugging value | Negotiated graph and queue behavior | Explicit decode/presentation control |

The Q-key diagnostics overlay is the first place to verify a path. In
particular, inspect Hardware decode, Decoder, Rendering, the three queue rows,
audio timing, process CPU, and GPU/video-decode utilization. A hardware decoder
name alone does not prove that deinterlacing, conversion, scaling, and rendering
remain on the GPU; the Rendering row describes the negotiated downstream path.

## Deliberate abstraction boundary

The shared backend interface should remain limited to lifecycle, configuration,
events, diagnostics, and capabilities. Renderer-item integration belongs in the
video-output adapter. Sharing the following
implementation details would hide important differences and make either backend
harder to diagnose:

- FFmpeg's PID filtering versus GStreamer's program-aware `tsdemux`;
- GStreamer's pipeline clock versus FFmpeg's application presentation clock;
- GStreamer audio sinks versus FFmpeg's decoded PCM device;
- GL-memory negotiation versus FFmpeg's explicit frame transfer and painting.

Reusable DVB, conditional-access, channel/audio selection, settings, and resource
monitoring behavior belongs above this boundary. Backend-specific codec and
rendering policy belongs below it.

## Next improvements

1. Keep a small set of representative clear and descrambled MPEG-2, H.264, and
   HEVC transport-stream fixtures for repeatable startup, A/V sync, corruption,
   and channel-change tests.
2. Investigate a GPU-capable deinterlacing path for GStreamer without weakening
   the currently stable audio/video buffering.
3. Add a direct hardware-frame renderer for FFmpeg before treating its hardware
   decode as an end-to-end GPU path.
4. Report the concrete GStreamer hardware memory type and audio sink more
   consistently across plugin implementations.
5. Probe backend runtime availability independently so an unavailable optional
   backend does not prevent the other backend from starting.
