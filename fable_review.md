# OpenTVViewer review (Fable)

Review date: 2026-11-15, tree at `e6c5a4c` (0.2.1), branch `fix/gpu-playback-timeshift-stability`.

## Status (2026-11-15, after review)

Fixed on this branch: everything in section 2 except L17 (per-window volume
is the agreed design), plus a bug found later: a second window on an already
descrambled encrypted service stayed black (OSCam got the same adapter/CA
device from every window). L15 is on the roadmap.

Verified in a headless viewer: H1 audio reopen (injected), H2, H3, H4 (both
backends), M1 (injected backend error, injected silence, give-up), M3, M4, M5,
M6 (seeks), M7 (90 s at 50 fps with the usual A/V offset, no corrections),
M11, L2, L5, L7, L9, L10, L13, multi-window encrypted playback. By unit tests
only: H1 clock watchdog, M2, M6 jumps, M7 drift and drops, M8, M10, L3, L6,
L16. M9 was not run live (a channel search would rewrite the real channel
list). A real output-device change was not tested (it would switch the
user's default device).

Open: section 1 (UI offset; waits for the `xwininfo` check when it happens)
and the DVBAPI desync seen once at 15:31 (not reproduced since the device
fix).

## Scope and method

Read in full: `src/playback` controller, both backends, timeshift, tuner pool,
frame queue/clock/audio state, PID filter, subtitle extractor, OSCam client,
descrambler; `src/dvb`; `src/viewer` C++ and `Viewer.qml`/menu chrome;
`CMakeLists.txt`.

Also read: recording writers (TS and Matroska), `ViewerSession`, OSCam manager.

Only sampled (targeted functions, not the whole file): `AppController.cpp`.

Not read: `src/core` sources (fuzzed instead, see below), channel scanner
internals, EPG cache, picon store, Enigma2 database, subtitle/teletext
decoders, libplacebo renderer and GStreamer post-processing, most QML.

Checks run:

- Fresh build with `-Wall -Wextra` and ASan + UBSan (GCC 14, RelWithDebInfo):
  builds; 39/39 tests pass (1 skipped: dmabuf bridge), **no sanitizer reports**.
- Warnings in project code are minor: sign-compare in `DmaBufPlaneBridge.cpp:78`
  and `TransportStreamSubtitleExtractor.cpp:69,184`; the rest is
  missing-field-initializers in tests.

- Fuzzed `TsStreamInspector` under ASan/UBSan: 6 seeds × 400 streams × 3,000
  packets of random payloads on PAT/SDT/EIT/PMT PIDs with random section
  headers, split at random chunk sizes: no crash, no sanitizer report. This is
  shallow (random sections rarely pass the CRC), so it tests the framing and
  bounds checks, not the descriptor parsers.
- The three editor windows (Settings, Channel Editor, Favourites Editor) have
  Apply, Restore and pending-change handling as `AGENTS.md` requires, and are
  registered with the close guard in `Viewer.qml`. I did not test the
  behaviour.

Everything below is from reading the code unless marked "verified by run".
Severity is my estimate of user impact × likelihood.

---

## Overall assessment

Good, and better than most projects of this size, with one clear weakness:
about **7/10**. The rating rests on the playback, tuner and viewer code, which
was read in full; `AppController.cpp` and the decoders were only sampled or
skipped.

**Strong**

- **Threading discipline.** The GUI/worker boundary is clean: no place where the
  GUI thread touches worker state, and the tuner capture thread never blocks on
  a consumer. This is the hardest part of a live-TV application, and it is right.
- **Testing.** 39 suites, system-call wrapping for the DVB and socket code, a
  clean run under ASan/UBSan, and a short fuzz of the TS parser that found
  nothing.
- **Cancellation.** Separate generation, backend and seek revisions mean stale
  requests are dropped rather than raced.
- **Self-awareness.** `docs/playback-review-plan.md` already names the main
  structural problem and declines the cheap fix of mechanically splitting files.

**Weak**

- **Failure handling.** Almost every error path ends in "stop playback": input
  overflow, a backend error, a tuner error. A TV application should drop,
  resync and retry. This is the biggest gap between how the code reads and how
  it will feel in daily use.
- **Two classes hold too much.** The playback controller's implementation
  (~2,750 lines) and `AppController` (~5,650 lines) each own many features'
  state. Most high-severity bugs below are one feature's reset path silently
  clobbering another's.
- **Feature state as booleans.** Timeshift alone is five flags rather than one
  state; the pause/settings and recording/stop bugs follow directly from that.
- **Duplication.** TS packet parsing is hand-written in at least six places, and
  the two backends differ in behaviour, not just implementation.

| Area | Rating |
|---|---|
| Concurrency and lifetime safety | 8–9 |
| Tests and tooling | 8 |
| Low-level code (DVB, descrambling, buffers) | 8 |
| Architecture / separation of concerns | 5–6 |
| Robustness to real-world failures | 5 |

The foundations are sound and the problems are concentrated, not spread.
Extracting recording and timeshift into their own sessions and adding a retry
policy would address most of what was found, without a rewrite.

---

## 1. The shifted UI / shifted OSD problem

**Symptom:** drawn UI sometimes offset from where clicks land; in fullscreen the
OSD is shifted and partly off screen.

**What I found**

- Your setup is GNOME/Mutter on Wayland with the viewer on XWayland
  (`qtPlatformMode=xwayland`, the default in `QtPlatformSelection.cpp`).
- Inside Qt Quick, drawing and hit-testing use the same item geometry, so QML
  cannot produce a draw-vs-click offset. I checked `Viewer.qml` for a layout
  cause (menu chrome, `reservedMenuHeight`, popups, overlay insets) and found
  none. The offset must come from the window-system level.
- The window changes its server-side decoration while mapped in three places:
  entering fullscreen, leaving fullscreen, and Minimal View
  (`ViewerWindowState::setMinimalView` flips `Qt::FramelessWindowHint`). Each
  one changes the client window's offset inside Mutter's frame by exactly the
  title-bar height.
- The repo already contains a workaround for this class of bug, in one
  direction only: `ViewerWindowState::refreshXcbSurfaceAfterFullScreen`
  (commit `e39eb72`, "Mutter can sporadically retain the fullscreen buffer
  offset after restoring an XWayland decoration"). It resizes the window by
  1 px and back, 250 ms after leaving fullscreen.

**Gaps in the existing workaround** (`src/viewer/ViewerWindowState.cpp`)

| Transition | Covered? |
|---|---|
| Fullscreen → windowed | Yes (line 147–151) |
| Fullscreen → **maximized** | No: only `QWindow::Windowed` starts the timer, and a maximized window cannot be nudged by resizing |
| Windowed → **fullscreen** | No. A stale decorated offset here gives exactly "OSD shifted down, bottom cut off" |
| **Minimal View on/off** (frameless flip) | No |
| Slow compositor | Fixed 250 ms settle + 34 ms hold; a later configure is missed |

So the symptom you describe matches the uncovered transitions. I have **not
reproduced it** (it is sporadic and compositor-side), so treat the diagnosis as
the most likely explanation, not a proven one.

**Recommendations, in order of robustness**

1. **Stop changing decorations on a mapped window.** Make the viewer window
   permanently frameless and draw the title strip yourself. Most of it exists
   already: `startSystemMove`, the eight `WindowResizeHandle`s and the menu
   chrome with its mode buttons. Without a Mutter frame there is no client
   offset to get stale, in any of the three transitions. Cost: you lose the
   native title bar and need close/minimize/maximize buttons in the chrome.
2. If the native title bar must stay: extend the nudge to Minimal View toggles
   and to fullscreen → maximized (unmaximize is not acceptable there, so this
   case needs option 1 or 3), and trigger it from the window's actual
   `ConfigureNotify`/frame-extents change instead of a fixed timer.
3. For entering fullscreen there is no resize to nudge with. The only
   client-side fix I see is recreating the platform window
   (`QWindow::destroy()` + `create()`), which also rebuilds the GL swapchain
   and needs the video sinks to survive `sceneGraphInvalidated`. Risky.
4. Native Wayland avoids XWayland entirely, but you lose always-on-top, which
   you use.

**To confirm the diagnosis cheaply:** when it happens, run
`xwininfo -tree -id <viewer window>` and `xprop _NET_FRAME_EXTENTS`. If X
reports the client at the correct position and size while the picture is
offset, it is the compositor's buffer placement (this theory). If X itself
reports a wrong client position/size, it is Qt's geometry and the fix is
different.

---

## 2. Bugs

### High

**H1. Audio is the only clock, with no escape when audio stops**
`PlaybackTimeline.hpp:86` clamps the position to `_audioEnd` while audio owns
the clock; only a reset releases it (`PlaybackAudioState::reset`).
If the sink stops accepting data, or the audio stream has a real outage:

1. the position freezes, so no video frame becomes due (`VideoFrameQueue::Frame::due`);
2. the frame queue fills (64), `appendWait` blocks the video decoder;
3. the packet queue fills (128), the demux thread blocks in `videoPackets.push`
   (`FFmpegPlaybackBackend.cpp:1423`);
4. audio is decoded on that same demux thread, so the next audio packet is never
   reached and `handleAudioTimestampGap` never runs;
5. live without timeshift ends with "FFmpeg input buffer is full" (fatal); with
   timeshift it silently switches to delayed mode and stays frozen.

An audio outage longer than roughly 4–7 s of video (64 frames + 128 packets) is
enough. Triggers: audio PID change at a programme boundary (the controller's
`selectAudioPid` is only read by the blocked demux thread), or an output device
that goes away. `QAudioSink` is bound to the device that was default at session
start (`FFmpegPlaybackBackend.cpp:418,434`) and its `stateChanged` handler only
logs; whether PipeWire migrates the stream on device loss I did not test.
*Fix:* a watchdog that releases the audio clock (free-run on wall time) when it
has not advanced for ~500 ms while frames are waiting; restart the sink on
error/`audioOutputsChanged`.

**H2. A phantom recording survives Stop Playback and failed restarts**
`PlaybackController::stop()` → `Impl::stop(generation)` → `stopPipeline(true)`
never calls `finishRecording` (only `Impl::stop()` without argument does,
`PlaybackController.cpp:584–597`). The tuner lease is dropped, no data reaches
the writer, but REC keeps counting, the file is not finalized, and closing still
asks about a recording. Same after `drainTransportInbox` overflow, after a
backend error, and when a restart of the recorded channel finds no free tuner.
(Also reported by your `/code-review` run.)

**H3. Settings changes during file playback throw the file away**
`playbackConfigurationChanged` and `conditionalAccessSettingsChanged`
(`PlaybackController.cpp:3024, 3098`) call `requestPlayback()`, which starts with
`clearMediaFile()` and tunes the last live channel. Changing the backend,
decoder or CA settings in any window ends file playback in all windows.

**H4. Changing a timeshift setting while paused leaves a frozen, un-resumable picture**
`applySettings` → `resetTimeshift()` clears `_timeshiftPaused`/`_timeshiftDelayed`
(`PlaybackController.cpp:625, 2096`) but the backend stays in the held state
(`holdPresentation` is one-way by contract). UI shows "not paused",
`resumeTimeshift()` returns early. Only a channel change recovers.

### Medium

**M1. Backend/tuner errors are terminal; nothing retries**
Any `PlaybackEvent::Error`/`Stopped` → `stopPipeline()` (`PlaybackController.cpp:1169`).
A GStreamer bus error on a corrupt burst, or one 16 MiB input overflow, stops
playback until the user restarts. A DVR error (`"DVR device disconnected"`,
`LinuxDvbTuner.cpp`) only sets `active=false` and keeps the lease, so the pool
entry stays `Active` with a dead session: other windows asking for that
transponder get "no free tuner" (`TunerPool.cpp:133` skips it, the tune loop
skips non-idle). There is also no stall detection: a frontend that loses lock
just produces poll timeouts forever. *Fix:* bounded auto-restart with backoff on
live errors; release the lease when the session dies; a no-data watchdog.

**M2. A superseded channel request cannot cancel tuning**
`TunerPool::acquire` tries every candidate (2 s lock timeout each, plus DiSEqC
delays) with no cancellation hook; the generation is only checked afterwards
(`PlaybackController.cpp:1872`). Fast zapping across a transponder that does not
lock stalls for N tuners × 2 s. Pass a cancel predicate into `acquire` and into
the lock-wait loop.

**M3. Long synchronous work on the playback worker**
- `resetTimeshift()` → `advanceTimeshiftSave(true)` writes the whole pending
  save, sleep-polling, before a channel change proceeds — and inside the GUI's
  `BlockingQueuedConnection` on window close (`PlaybackController.cpp:2095, 3148`).
- `indexMediaFile()` reads and scans 32 MiB per 100 ms tick on the thread that
  feeds the backend (`:2244`, `MediaIndexChunkBytes`); stutter on slow storage.
- Any worker stall > ~2.5 s at full-transponder bitrate overflows the 16 MiB
  `TransportStreamInbox`, which is fatal (see M1) rather than a dropped burst.

**M4. FFmpeg live playback requires an audio stream**
`FFmpegPlaybackBackend.cpp:1301`: no audio stream, or the cached audio PID no
longer exists in the PMT → "FFmpeg did not find the selected service streams".
GStreamer plays the video silently in the same situation. Fall back to any
audio stream, and allow video-only.

**M5. Random-access detection ignores the codec**
The same heuristic is duplicated in `TimeshiftBuffer::videoRandomAccess` and
`TransportStreamPidFilter::isVideoRandomAccess`: it tests the byte after a start
code as both an H.264 and an H.265 NAL header, without knowing the stream type.
False positives:
- MPEG-2: slice start codes for rows 5 and 32–47 match, so almost every picture
  of an SD channel is a "random access point";
- H.264: `0x21` (non-IDR slice, `nal_ref_idc=1`) and `0x27/0x28` (SPS/PPS) match
  the H.265 range 16–23.
Effect: seek points and timeshift/recording starts land on non-keyframes; the
decoder then shows nothing until the next real keyframe, so seeks land late and
still-picture previews are off. *Fix:* one shared function that takes the PMT
stream type (MPEG-2: sequence header `00 00 01 B3`; H.264: IDR or recovery-point
SEI; HEVC: 16–21).

**M6. PCR discontinuities poison the timeshift timeline**
`TimeshiftBuffer::scanPacket` handles the 33-bit wrap only. After a backward
jump, every point is rejected (`milliseconds <= back()`), so the timeline and
the "live" position freeze until PCR catches up; after a forward glitch (also
possible from one false sync byte, since `scan` does not validate sync) the same
happens for the length of the jump. The discontinuity indicator is not read.
Affects joined recordings and broadcaster-side resets.

**M7. No drift compensation in the FFmpeg backend, and dropped PCM is not accounted**
Live input arrives at the broadcaster's rate; output runs at the sound card's.
If the card is slower, queues grow until `PcmAudioDevice::append` drops the
oldest PCM. The code then adjusts `_audioBufferTimestampUs`
(`FFmpegPlaybackBackend.cpp:2217–2227`), but that value is only read when the
sink starts; the running clock origin in `PlaybackAudioState` is not moved, so
each drop leaves video late by the dropped amount. Also
`PlaybackTimeline::updateAudio` only ever moves forward (`max(...)`), so the
clock follows the upper envelope of `processedUSecs()` jitter. This needs hours
of uninterrupted playback to matter (50 ppm ≈ 0.18 s/h).

**M8. Scrambled packets without payload are turned into null packets**
`DvbCsaDescrambler::descramble` skips adaptation-only packets, leaving their
scrambling bits set; `replaceRemainingEncryptedPackets`
(`OscamDvbApiClient.cpp`) then overwrites them with PID 0x1FFF. On muxes that
set the bits on PCR-only packets, PCR is lost. Clear the bits instead when the
packet has no payload.

**M9. Channel scan and multi-window: the scan can start while other windows still hold tuners**
`AppController` emits `playbackStopRequested` to every window, and every
window's `stopped` is connected to `AppController::playbackStopped()`
(`PlaybackController.cpp:3103–3112`). The first window to finish stopping
starts the scan (`AppController.cpp:5325`); the others are still stopping on
their own worker threads. `ChannelScanner` opens its own `LinuxDvbSession`
(`ChannelScanner.cpp:318`) and does not go through `TunerPool`, so it can hit a
frontend that is still open, and the pool does not know the scanner is using a
tuner afterwards. Wait for all windows, or better, make the scanner take a pool
lease so only the scanned tuner is affected.

**M10. Matroska recordings silently stop growing after a backward timestamp jump**
`MatroskaRecordingWriter.cpp:365` drops every packet whose DTS is not above the
stream's last DTS. After a broadcaster-side PCR/PTS reset all later packets are
dropped, the writer never fails, and the UI keeps showing an active recording.
The stream set is also fixed at header time, so an audio track that appears
later is not recorded. Re-base the origin on a discontinuity instead.

**M11. Selecting the channel you were on does not leave file playback**
`ViewerSession::selectChannel` returns `true` without emitting anything when the
identity equals the session's channel (`ViewerSession.cpp:106`), and
`openMediaFile` leaves that identity in place. Clicking the previous channel
while a recording plays does nothing; only another channel or "Return to Live
TV" works.

**M12. Linear channel lookups on the GUI thread, several times per second**
`AppController::channel()` builds an identity string for every entry until it
matches (`AppController.cpp:1587`, `Channel.cpp:118`). It runs:
- every 500 ms per window from `updateChannelMetadata` (the tuner statistics
  callback publishes the PMT each time, changed or not);
- for every entry on each EPG batch in `cacheEpgEvents` (`:1731`);
- per favourites row on every `availabilityRevision` bump in
  `ViewerSession::channelAvailable`, which fires on every `settingsChanged` and
  every `TunerPool::changed`.
With a few thousand scanned channels this is steady GUI-thread work and causes
jank on channel switches. Store the identity in `ChannelEntry` and keep a
`QHash<identity, index>`; publish the PMT only when it changed. When metadata
does change, the whole channel database is rewritten synchronously on the GUI
thread (`saveChannels`).

### Low

- **L1** `FFmpegPlaybackBackend.cpp:1695`: `min(lastVideoUs, lastAudioUs) - 100'000`
  overflows (`INT64_MIN - 100000`, UB) when a stream produced no packet after a
  seek near the end. Falls through to the 1 s no-progress exit in practice.
- **L2** `TunerPool::acquire`: after waiting on a `Stopping` entry or failing on
  candidate 1, the "share an active tuner" phase is not re-evaluated; a tuner
  that started the same transponder meanwhile is skipped as "not idle".
- **L3** `LinuxDvbSession::Impl::signalStatistics()` reads `_frontend` unlocked
  while `stop()` closes it (ioctl on a closed/reused fd). Currently only
  reachable if a caller polls statistics during stop.
- **L4** `Impl::jumpToLive()` clears `_timeshiftPaused` before it knows the seek
  succeeds; on failure the backend stays held but the state says "playing".
- **L5** Stale frames after a backward PTS jump stay at the tail of
  `VideoFrameQueue` (sorted by timestamp, never due) and reduce the queue from
  64 to ~30 slots until the session restarts.
- **L6** Subtitle PTS is not unwrapped (`TransportStreamSubtitleExtractor.cpp`),
  FFmpeg's video timestamps are; after a 33-bit wrap cues show immediately.
- **L7** `GStreamerPlaybackBackend::linkVideoDecodedPad` decides progressive vs
  interlaced once. Mixed streams get no deinterlacing; a second decoded pad on
  the interlaced path re-links already linked elements and reports a fatal error.
- **L8** `audioHeadroom` reads `_pipeline` from a streaming thread without the
  mutex that `stop()` uses to clear it (benign race, formally UB).
- **L9** Launch socket `opentv-viewer-$USER` lives in the temp directory
  (`QLocalServer` default): another local user can pre-create it, blocking
  `listen` and receiving the forwarded file path. Use `$XDG_RUNTIME_DIR`.
- **L10** `ViewerWindowManager::forwardLaunch` + `readLine`: a path containing a
  newline is truncated. Cosmetic.
- **L11** `opentv-gstreamer-qt-sink-tests` is built but has no `add_test`
  (`CMakeLists.txt:830`), so CTest never runs it.
- **L12** `-Wall -Wextra` is only enabled for `opentv-core`; the app and viewer
  targets compile without warnings.
- **L13** `OscamDvbApiClient` announces itself as "OpenTVViewer 0.1"; blocking
  `getaddrinfo` in the connection thread delays `stop()` (and so channel changes
  and shutdown) when a host name does not resolve.
- **L14** With unknown service PIDs the PID filter is disabled and recordings
  and the timeshift cache contain the whole transponder (~18 GB/h). Worth a
  visible notice.
- **L16** `setViewerVolume` calls `QSettings::sync()` on every volume step
  (`AppController.cpp:1289`), i.e. a settings-file write per wheel notch on the
  GUI thread. Debounce it.
- **L17** Volume is a shared setting but each window only reads it at start, so
  windows drift apart and the last one to change wins on the next launch.
- **L15** LNB handling is universal-LNB only (9750/10600, 11700 switch), 2 s
  fixed lock timeout, modulation limited to QPSK/8PSK. Fine for Astra; note for
  the roadmap.

---

## 3. Architecture

**What works well** (keep it)

- The Qt/worker boundary: `PlaybackController` holds only GUI-thread snapshots;
  `Impl` lives on its own thread; everything crosses via queued calls with a
  context object. I found no GUI-thread access to worker state.
- Generation + backend-revision + seek-revision as separate cancellation scopes,
  and `LatestTaskDispatcher` dropping superseded requests.
- The capture thread never blocks on consumers: `TunerPool` fan-out →
  `TransportStreamInbox` → queued drain. Lease release waits on the fan-out
  mutex, so no callback runs after release.
- Frame presentation is driven by a GUI timer, not by rendering, so a hidden or
  minimized window does not stall decoding.
- Test discipline is unusually good for this size (39 suites, syscall wrapping
  for DVB/socket code, sanitizer-clean).

**Structural problems**

1. **`PlaybackController::Impl` is the whole product in one class** (~2,750
   lines, ~60 members): tuner orchestration, descrambling, PID filtering,
   timeshift, recording, save jobs, file playback, track selection, videotext,
   diagnostics. H2–H4 above are all the same bug shape: one feature's reset path
   (`stopPipeline`, `resetTimeshift`, `requestPlayback`) silently owns another
   feature's state. Your own plan (`docs/playback-review-plan.md` §4) already
   says this. Concretely I would extract, in this order:
   - a **RecordingSession** that owns its writer and decides for itself what a
     stop, restart or channel change means (fixes H2 structurally and is the
     prerequisite for "recording survives channel change" in your notes);
   - a **TimeshiftSession** (buffer + read cursor + paused/delayed/preview state
     + save job) with one explicit state enum instead of five booleans
     (`_timeshiftPaused/_Delayed/_PreviewOnly/_SessionAvailable`, `_mediaFileEnded`);
   - a **source** abstraction: live tuner, TS file, native file. Today
     `_mediaFileMode`/`_nativeFile` are checked in ~20 places.
2. **Position is wall-clock arithmetic, not what is presented.**
   `timeshiftPosition()` = seek target + elapsed time. Pause stores the live
   edge, not the frame on screen, so resume skips about one pipeline latency.
   The backends know the presented timestamp (`PlaybackTimeline::position`,
   GStreamer position query); expose it through `PlaybackBackend` for TS input
   as it already is for native files.
3. **Failure policy is "stop".** Input overflow, backend error and tuner error
   all end in `stopPipeline()`. A live TV application should degrade (drop,
   resync, retry) and only stop on repeated failure. This is the single biggest
   robustness gap.
4. **Two backends diverge in behaviour, not just implementation:** audio switch
   (in place vs restart), missing audio (fatal vs silent), output device
   following (fixed vs default), mixed scan handling, error reporting. A short
   shared contract test per behaviour would keep them honest.
5. **Duplicated TS parsing.** Sync search + PID extraction + adaptation-field
   skipping is hand-written in at least six places (TimeshiftBuffer, PidFilter,
   two extractors, bootstrap buffer, OSCam client, descrambler), each with its
   own resync rule. One `forEachPacket` helper in `opentv-core` plus the shared
   random-access function (M5) would remove most of it.
6. **Per-window duplication of shared work.** Each window runs its own OSCam
   connection, its own EPG caching of the same transponder, and its own 5 ms GUI
   timer (`FfmpegVideoItem`, running even when idle or when GStreamer is the
   backend: 200 wake-ups/s per window).
7. **Build:** `opentv-viewer` is one target with all playback sources, so every
   playback test recompiles its own subset by listing source files. A
   `opentv-playback` static library would cut build time and remove the
   per-test source lists.

---

## 4. Findings from the parallel `/code-review` run

Your `/code-review` finished while I was working. Status of its ten findings
against my own reading:

| # | Finding | My status |
|---|---|---|
| 1 | Settings change during file playback tunes live TV | Confirmed (H3) |
| 2 | Timeshift setting change while paused | Confirmed (H4) |
| 3 | Recording survives Stop Playback | Confirmed independently (H2) |
| 4 | `acquire` not cancellable | Confirmed (M2) |
| 5 | Synchronous timeshift-save drain | Confirmed (M3) |
| 6 | Matroska writer drops everything after a backward DTS jump | Confirmed (M10) |
| 7 | `selectChannel` of the active channel does not leave file playback | Confirmed (M11) |
| 8 | Favourites menu highlights the shared active channel | Line exists as described (`ViewerFavouritesMenu.qml:105` uses `modelData.active`); behaviour not tested |
| 9 | `channelAvailable` is O(rows × channels) per revision | Confirmed, part of M12 |
| 10 | 32 MiB indexing per tick | Confirmed (M3) |

---

## 5. Suggested order of work

1. H2, H3, H4 — small, local fixes with clear tests.
2. H1 watchdog + M1 retry policy — the two changes that turn "playback stopped"
   into "playback recovered".
3. UI offset: decide between permanent frameless (recommended) and extending the
   nudge; confirm with the `xwininfo` check first.
4. M5 + M6 — one shared, codec-aware TS helper with fixture tests.
5. Extract RecordingSession, then TimeshiftSession (enables the planned
   "recording survives channel change").

## Coverage

Areas listed as "not read" or "only sampled" at the top have few or no findings
here because they were not examined, not because they are clean. The largest
gap is `AppController.cpp` (5,650 lines), followed by the subtitle/teletext
decoders and the libplacebo/GStreamer GPU path.

The UI offset diagnosis in section 1 is not reproduced. A headless GNOME Shell
session with XWayland would be the way to try; I did not get to it.
