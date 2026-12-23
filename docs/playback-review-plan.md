# Playback review and follow-up plan

Review date: 2026-09-08. Implementation subsequently authorized by the user.
Review scope: channel selection, shared session storage,
playback lifecycle, both backends, GPU presentation, timeshift and their tests.

## Performance work completed before this plan

- GStreamer demux latency reduced from 2,000 to 700 ms, matching the installed
  element's default. This removes 1,300 ms of configured pipeline delay; it is
  not a promise of an identical end-to-end improvement on every channel.
  Queue capacity, backpressure and decoder safety checks remain unchanged.
- Shared timeshift storage now maintains byte accounting incrementally and uses
  indexed lookup for memory blocks, file segments, random-access points and
  transport tables. Historical file reads no longer flush an unrelated live
  write segment. These changes apply to both playback backends.
- Existing seek-request coalescing and capacity-aware feeding are retained.
- User confirmed improved GStreamer channel switching and very good FFmpeg
  timeshift. Final feedback: GStreamer timeshift is improved but still somewhat
  slower; the user accepts it and explicitly requested no further tuning now.

A local optimized-build microbenchmark used 50,000 separate 188-byte RAM blocks
and 5,000 reads of the final 1,880 bytes. Against the committed pre-optimization
cache implementation, append time was 1,990.7 -> 1,112.1 ms and read time was
223.14 -> 0.386 ms. This demonstrates removal of linear scans; it does **not**
measure decoder restart or visible seek latency. System-memory checks dominate
much of the remaining append cost in this intentionally fragmented workload.

## Assessment

The backend abstraction and Qt/worker boundary are useful and should stay.
The main problem is overlapping state ownership, not simply file size. In the
reviewed tree, PlaybackController is about 2,850 lines, FFmpeg about 2,480,
GStreamer about 2,230, and AppController about 5,540. Splitting them mechanically
would hide the dependencies rather than resolve them.

## Recommended order

Progress: the previously validated playback fixes have been committed separately.
The first clock-consolidation slice removes FFmpeg's duplicate media/wall-clock
atomics: video deadlines, subtitle scheduling/selection and audio startup now
consult the per-session `PlaybackTimeline`. Deterministic timeline tests cover
startup, coarse audio updates, underrun limits, audio-clock release/reacquisition
and independent seek sessions. The user validated that clock slice in playback.
The next slice introduces audio-thread-owned `PlaybackAudioState` for delayed
starts, pending writes, sample accounting and timeline updates. Track changes
now finish their output-thread reset before the decoder produces new-track PCM;
the timeline is released only after the old writer is disabled and the sink is
reset. The PCM device is unbuffered to prevent Qt's hidden read-ahead surviving
a queue clear. Tests cover partial writes, old PCM removal, 50 obsolete start
callbacks, clock release ordering and GUI heartbeats while a decoder waits on a
busy output thread. Live audio-track/seek validation is still required for this
slice. Dynamic subtitle timer rescheduling and EOF draining remain follow-up
work; this does not mark item 1 complete.

### 1. Finish the FFmpeg clock and audio ownership transition — high priority

Original evidence: `FFmpegPlaybackBackend.cpp` uses `PlaybackTimeline` for queued video,
but `currentVideoPresentationTimestamp`, subtitle scheduling and audio startup
still use `_videoClockMediaTimestampUs` / `_videoClockWallNanoseconds`.
`resetAudioAfterTrackChange` releases the timeline before the audio-thread reset
runs, so the old audio writer can update it again in between.

Plan: make a per-session timeline the single presentation-time authority, and
make audio-device state exclusively audio-thread-owned. Remove obsolete clock
helpers (including the unused `invalidatePresentation`) only after all consumers
have migrated. Audit packet-queue cancellation and distinguish draining EOF
from cancelling a seek; the current decode exit cancels the video worker in both
cases. Do not reduce prebuffering to conceal lifecycle or clock bugs.

Acceptance: deterministic tests for startup, coarse audio-clock updates,
underruns, track changes, stop while queues are full, subtitles after seeks and
normal end-of-stream. Then long-running UHD and interlaced playback checks.

### 2. Repair HDR metadata propagation and diagnostics — high priority

Evidence: the same UHD1 service was HLG (`arib-std-b67`) in FFmpeg but
`bt2020-10` at GStreamer's decoded output. GStreamer diagnostics record the
post-conversion RGBA/sRGB format and append “HDR-to-SDR” unconditionally.

Plan: verify HEVC alternative-transfer-characteristics SEI propagation through
the parser and decoder using a captured fixture, then preserve explicitly
signalled transfer metadata. Do not infer HDR merely from BT.2020 or 10-bit
pixels. Report decoded format, processing input and display output separately;
distinguish conversion capability from active tone mapping. Share presentation
of these fields between backends.

Acceptance: PQ, HLG (including alternative-transfer signalling), ordinary SDR,
BT.2020 SDR and midstream changes; verify actual pixels with the toggle on/off.

### 3. Give timeshift one explicit transport/playout model — medium priority

Evidence: `seekTimeshift` fully restarts the selected backend. `seekPoint`
returns an earlier PAT/PMT/random-access byte offset together with the requested
time; these represent different positions. Feeding separately advances a
wall-clock position and adds a fixed 1,500 ms read-ahead.

Plan: represent requested time, decode-start time and presented time explicitly.
Extract a worker-owned timeshift session from PlaybackController, keeping tuner
capture independent. Add measured seek phases before attempting a warm reset.
Optionally introduce a backend reset/seek capability with full-restart fallback;
implement separately for FFmpeg and GStreamer, not as a shared flush sequence.

Acceptance: repeated seeks in both directions, rapid scrubbing, live-edge
transitions, evicted access points, RAM/file storage and audio-only services.
Measure request-to-first-presented-frame p50/p95, A/V skew and input overflow.
Keep the current reliable restart path if warm reset is not demonstrably safe.

### 4. Make lifecycle ownership explicit — medium priority

Evidence: PlaybackController manages tuner capture, descrambling, backend
replacement, timeshift, audio/subtitle selection and diagnostics. Channel,
backend, seek and subtitle revisions represent different cancellation scopes.

Plan: introduce explicit channel-session and backend-session ownership, with
destruction order and thread affinity stated in their types. Preserve distinct
cancellation scopes rather than replacing them with one ambiguous counter.
Extract timeshift first, then tuner/session orchestration and track selection.
Keep UI snapshots and the latest-request dispatcher free of backend locks.

Acceptance: the existing blocked-worker/locked-database UI test plus integration
tests for obsolete callbacks, failed tuning, partial startup and stop/restart.

### 5. Make GPU lifetime and queue policy easier to verify — medium priority

Evidence: FFmpeg rendering uses deferred fences while GStreamer texture
processing still finishes GPU work synchronously for cross-context ownership.
VideoFrameQueue exposes both waiting production and overflow-thinning append
policies; retired resources add another lifetime stage.

Plan: name and document ownership contracts for native frames, external GL
textures and retired resources. Consolidate queue policy around media deadlines
and explicit byte limits. Profile GStreamer's GPU finish before changing it;
do not remove synchronization without a verified replacement. Consider better
mixed-scan deinterlacing only after a replacement passes the backwards-timestamp
regression test; retain the currently stable fallback meanwhile.

Acceptance: context loss, resize/fullscreen, hardware fallback, rapid restart,
stalled resource destruction and mixed progressive/interlaced cadence.

### 6. Harden the new channel-data boundary — medium priority

Evidence: ChannelSessionData uses one global EPG revision, remembers only the
loaded upper time bound, and keeps snapshots for requested channels. Database
write success is asynchronous, but its `store` return currently means accepted,
not persisted. Application shutdown deliberately drains storage work.

Plan: use per-channel revisions and explicit cached time ranges; bound snapshots
with an eviction policy; distinguish accepted updates from persistence errors.
Give the application a documented shutdown policy for stalled storage. Rename
the AppController member to reflect session-data ownership rather than a direct
EPG database. Keep all property getters memory-only.

Acceptance: out-of-order read completion, concurrent EPG updates, older range
requests, many visited channels, write failures and remembered-channel restore.

### 7. Consolidate validation and documentation — alongside each change

Keep a small reproducible media-fixture matrix and phase-timing diagnostics, not
just frame counters or subjective comparisons. Test first *presented* frame,
not merely the first buffer arriving at a sink pad. Separate cold device startup
from repeated switches and same-transponder changes from retunes.

Reconcile `playback-backends.md` with implementation after the clock/lifecycle
work: its old teardown-order description no longer matches the current FFmpeg
join order. Validate and commit remaining earlier playback changes separately
before starting additional refactors. Preserve unrelated logging edits.

## Not recommended

- A single merged FFmpeg/GStreamer engine.
- Broad file splitting before state ownership is settled.
- Reducing buffers indiscriminately or skipping decoder startup validation.
- Assuming warm decoder reuse is safe just because it is faster once.
