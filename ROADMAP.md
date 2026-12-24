# OpenTVViewer roadmap

## Available today

- **Satellite reception.** Configure Linux DVB-S/S2 tuners, cables and DiSEqC
  switches. Scan transponders from `satellites.xml` and monitor signal quality
  during scans. Unicable/SCR (EN 50494) and JESS/dCSS (EN 50607) support
  per-tuner user bands and reject duplicate assignments on a shared cable.
  Both protocols still need testing on real hardware.
- **Channels and bouquets.** Edit channels, favourites and bouquets. Import
  Enigma2 TV and radio bouquets via OpenWebif or load M3U/M3U8 playlists.
  Import local picons by Enigma2 service reference or assign logos manually.
- **Playback.** GStreamer and FFmpeg support hardware decoding. On compatible
  systems, FFmpeg can pass progressive VA-API frames directly to libplacebo
  via DMA-BUF for GPU colour conversion and rendering. CPU fallback is available.
- **Live TV.** Choose audio tracks, DVB or teletext subtitles, use interactive
  videotext and browse current and upcoming programmes from cached EIT data.
  The viewer also supports OSCam DVBAPI and RAM or file-backed timeshift.
- **Recording and multiple windows.** Record MPEG-TS or Matroska while
  watching another channel. Channels on one transponder can share a tuner.
  Different transponders need separate compatible tuners. You can also save
  clips from the timeshift buffer or play and seek through local files.
- **Inspector.** Browse PAT, PMT, CAT, SDT and EIT data. Select a PID to
  inspect its bitrate, share of the transport stream and continuity loss.

See the [README](README.md) for setup and the [reference](docs/reference.md)
for controls and tuner configuration.

## Ideas for future work

None of these features are promised. Priorities depend on user demand,
the maintainer’s available time and community contributions.

### Channel scanning and data

- Extend the initial DVB-S/S2 scan with bounded NIT-based transponder
  discovery. Deduplicate advertised transponders, keep discovery within the
  selected satellite scope, and prevent recursive scan loops.
- Let users review services missing from a rescan before removing them.
- Import and export Enigma2 bouquet files, preserving order and favourites.
- Continue hardening DVB text decoding and channel-name normalization as
  broadcaster-specific examples are found during real scans.
- Match local picons by service name when a service reference is unavailable.
  Consider an opt-in download provider. The
  [picons/picons](https://github.com/picons/picons) project is a candidate
  source, but automatic fetching or redistribution must remain disabled until
  its maintainers confirm the intended use and the logo licensing, trademark,
  attribution, and redistribution requirements have been reviewed.

### Playback and viewer

- Continue stabilizing GStreamer and FFmpeg playback, especially A/V
  synchronization, mute controls, channel-change latency, robust timeshift
  seeking, and useful playback errors.
- Add GPU deinterlacing so interlaced video can stay in GPU memory on
  supported hardware.
- Extend the current EPG cache and programme overlays into a full guide with
  longer-range browsing and search.
- Add generic XMLTV import from user-configured URLs and local files, including
  compressed feeds, scheduled and manual refresh, stable DVB service mapping,
  and source precedence that keeps broadcast now/next information current.
  Keep provider presets opt-in, and do not bundle guide data or add a provider
  preset until its redistribution, automated-access, attribution, and refresh
  requirements have been confirmed with the provider.
- Offer optional Vim-style navigation and reordering in the Bouquet Editor
  while keeping standard desktop shortcuts and buttons as the default.

### Recording and file playback

- Schedule recordings from the programme guide and investigate whether
  supported systems can wake from sleep in time to record.
- Keep recordings running after the last viewer window closes, for example
  with a system tray mode.
- Add a recordings browser and let users save a clip from an existing file.
- Support subtitles in non-TS containers and seek without restarting the
  playback backend.

### Inspector

- Extend DVB-S/S2 tuning coverage and expose frontend signal/statistics
  reporting in the inspector.
- Add search to the service information tree and decode NIT, BAT, TDT and TOT.
- Show scrambling status per PID, support selecting groups of PIDs and add
  CSV export, filtered transport-stream capture and a hex view.
- Add preview only after the analyzer path is reliable.

### Tuners and platform support

- Add picture-in-picture playback.
- Support LNB types other than the universal LNB (fixed 9750/10600 MHz
  oscillators with a 11700 MHz band switch). Include single-band, C-band and
  user-defined oscillators. Make the lock timeout configurable (currently two
  seconds) and add the DVB-S2 modulations beyond QPSK and 8PSK (16/32APSK).
- Test Unicable and JESS on real equipment. Verify that retuning one tuner
  leaves playback and recordings on other user bands uninterrupted.
- Explore DVB-C cable tuner discovery, scanning and playback.
- Add Windows BDA enumeration and tuning, then Media Foundation playback. Keep
  FFmpeg available as the cross-platform comparison and fallback backend.
