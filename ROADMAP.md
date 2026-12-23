# OpenTVViewer roadmap

The ideas below carry no delivery commitments. Priorities depend on user
demand, the maintainer’s available time and community contributions.
See the [README](README.md) for what you can use today.

## Current foundation

- Discover and tune Linux DVB-S/S2 frontends, keep per-tuner satellite and
  DiSEqC configuration, try compatible tuners in a fixed order, and scan the
  configured `satellites.xml` transponders into the persistent channel list.
- Play live TV through selectable GStreamer and native FFmpeg backends, with
  automatic hardware-decoder negotiation, audio-track selection, OSCam DVBAPI
  integration, selectable DVB and teletext subtitles, cached interactive
  videotext, and bounded RAM or file-backed timeshift.
- Manage channels, favourites, per-channel audio choices, and settings through
  staged editors, and keep cached DVB service metadata keyed by stable service
  identity.
- Parse and cache EIT programme data and expose current and upcoming programme
  information through the viewer overlays.
- Inspect PAT, PMT, CAT, SDT, and EIT data and report live service, stream, and
  PID statistics including bitrate, transport share, and continuity loss.

## Channel scanning and data

- Extend the initial DVB-S/S2 scan with bounded NIT-based transponder
  discovery. Deduplicate advertised transponders, keep discovery within the
  selected satellite scope, and prevent recursive scan loops.
- Extend persistent channel-list management with a reviewed cleanup mode and
  Enigma2 bouquet import/export for ordering and favourites.
- Continue hardening DVB text decoding and channel-name normalization as
  broadcaster-specific examples are found during real scans.
- Add local picon lookup and caching by Enigma2 service reference and service
  name, followed later by an optional automatic fetch provider. The
  [picons/picons](https://github.com/picons/picons) project is a candidate
  source, but automatic fetching or redistribution must remain disabled until
  its maintainers confirm the intended use and the logo licensing, trademark,
  attribution, and redistribution requirements have been reviewed.

## Playback and viewer

- Continue stabilizing GStreamer and FFmpeg playback, especially A/V
  synchronization, mute controls, channel-change latency, robust timeshift
  seeking, and useful playback errors.
- Add a native hardware-frame renderer for FFmpeg, starting with direct VA-API
  DMABUF import into Qt Quick for progressive video. Keep the current CPU-frame
  renderer as a fallback, then add GPU colour conversion and deinterlacing
  without spreading device-specific branches through the playback controller.
- Extend the current EPG cache and programme overlays into a full guide with
  longer-range browsing and search.
- Add generic XMLTV import from user-configured URLs and local files, including
  compressed feeds, scheduled and manual refresh, stable DVB service mapping,
  and source precedence that keeps broadcast now/next information current.
  Keep provider presets opt-in, and do not bundle guide data or add a provider
  preset until its redistribution, automated-access, attribution, and refresh
  requirements have been confirmed with the provider.
- Optionally add Vim-style keyboard motions and reordering commands to
  the Bouquet Editor for users who enable them; keep conventional desktop
  shortcuts and buttons as the default.

- Schedule recordings from the programme guide and investigate whether
  supported systems can wake from sleep in time to record.
- Explore recording on a second tuner while watching another channel,
  a recordings browser and saving part of a played file.
- File playback: subtitles in non-TS containers and warm seeking without a
  backend restart.

## Inspector

- Extend DVB-S/S2 tuning coverage and expose frontend signal/statistics
  reporting in the inspector.
- Extend the searchable SI tree from the current PAT, PMT, CAT, SDT, and EIT
  support with NIT, BAT, TDT, and TOT decoding.
- Add the remaining PID workflows: scrambling and selection state, CSV export,
  filtered transport-stream capture, and hex view.
- Add preview only after the analyzer path is reliable.

## Multi-tuner and platform support

- Extend the shared tuner pool with background recordings that hold a tuner
  without a window (tray mode, scheduled recordings) and with PiP.
- Support LNB types other than the universal LNB (fixed 9750/10600 MHz
  oscillators with a 11700 MHz band switch): single-band, C-band and
  user-defined oscillators. Make the lock timeout configurable (fixed at two
  seconds) and add the DVB-S2 modulations beyond QPSK and 8PSK (16/32APSK).
- Add Unicable/SCR (EN 50494) configuration and command generation.
- Add JESS/dCSS (EN 50607) configuration and command generation.
- Allocate user bands safely across concurrent tuner sessions; keep both modes
  opt-in until tested on compatible hardware.
- Explore DVB-C cable tuner discovery, scanning and playback.
- Add Windows BDA enumeration and tuning, then Media Foundation playback. Keep
  FFmpeg available as the cross-platform comparison and fallback backend.
