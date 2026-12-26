# OpenTVViewer reference

[Back to the project](../README.md)

## Playback

The repository contains a dependency-free MPEG transport-stream inspector core,
Linux DVB frontend discovery, live satellite tuning, and clear-channel
playback through selectable GStreamer and native FFmpeg backends. The Qt viewer
automatically tries enabled tuners in configured order and selects the requested
DVB service from the full transponder stream. GStreamer renders through its Qt
6 scene-graph sink; the FFmpeg path decodes with libavcodec, deinterlaces with
libavfilter, draws converted frames in Qt Quick, and sends decoded PCM through
Qt's low-level audio sink. The former high-level Qt Multimedia playback backend
has been removed. The complete GStreamer and FFmpeg pipeline design, tradeoffs,
and debugging notes are documented in
[Playback backends](playback-backends.md). Encrypted services can use an
externally built OSCam process:
the viewer sends CA-PMT and OSCam-requested ECM sections over a loopback DVBAPI
socket, receives PID mappings and control words, and descrambles normal CSA
with libdvbcsa before either playback backend sees the transport stream. OSCam
is started as a viewer-owned child and stopped with the viewer. The Playback
settings page stages the backend, decoding mode, and dynamically detected
hardware-decoder device until Apply is pressed and then restarts the active
channel. Both backends recommend the GPU behind Qt's active rendering context.
Automatic device selection uses that GPU when it can be identified; otherwise
it retains the backend's default selection. Manual choices are preserved.
A resolved device falls back to software, rather than another GPU, for
unsupported streams. The shared viewer/inspector settings page marks the
rendering GPU as recommended without changing pending settings edits.

## Audio and subtitles

Audio languages and formats discovered across cached full-channel-list metadata form
a global preference list. Its view can be filtered to favourites without
changing that global order, and reports how much of either scope has cached
audio metadata.
Moving AC-3, a language, or another discovered attribute above
“(Broadcaster preference)” applies that preference to every channel
automatically. Channel Editor provides staged per-channel exceptions and shows
the track currently resolved by Auto. The Playback menu switches FFmpeg audio
in place; GStreamer restarts only its playback pipeline and leaves the tuner
tuned to the current channel. A temporary choice can be remembered for the
current channel. The mouse wheel over the video adjusts a persistent volume
setting and displays a temporary volume bar. It also
offers each DVB subtitle service discovered in the PMT under Playback →
Subtitles. A shared engine continuously decodes every advertised DVB and
teletext subtitle track for both playback backends. Tracks remain selectable
while greyed until their first visible cue arrives. The selected track keeps
its transmitted placement, palette, transparency, and timing and is rendered
in a separate Qt Quick overlay. Enabling, disabling, or changing that subtitle
track leaves video playback running in place. Subtitle settings
include a live text preview, filtered font previews, pixel sizing, foreground
and background opacity, padding, adjustable line spacing, and block or
per-line backgrounds. The DVB presentation is preserved by default;
accessibility options can replace bitmap colors with a chosen foreground and
can independently add a configurable background. These text appearance
settings also control teletext subtitle pages such as page 888. On-screen
display settings provide their own live preview and unrestricted color pickers.
Signalled normal or hearing-impaired teletext subtitle pages are used directly.
For legacy services such as VRT 1 that do not signal the active subtitle page,
subtitle-flagged page headers are confirmed by actual text rows before the page
is offered. Interactive videotext is available separately from the subtitle
track list through the Playback menu or the V key. It continuously caches all
broadcast pages while tuned and can be shown over the player or in an
independent window. Three-digit keyboard and numpad entry, clickable page
references, browser-style back/forward history, direct page-number stepping,
and persisted background-transparency stages are supported. The in-player mode
hides programme overlays and subtitles while active without stopping playback.

## Channels and bouquets

The viewer provides a persistent, filterable, sortable channel-list window and a
tuner-aware satellite channel search. Searches can cover all transponders, a
selected range, or one transponder, and update the stored channel list.
Starting a search stops viewer playback before the selected tuner is opened.
Services absent from a scan are retained so a temporarily offline channel does
not disappear. Channel deletions and tuner/DiSEqC edits are
staged until their window's Apply button is pressed; deleted channels can be
restored before applying, and a discard warning is shown on close.
Channel-list header checkboxes select which columns participate in text
filtering; only the channel name is enabled by default.
Favourites are one ordered list, added to with the star in Channel Editor; it
numbers the channels for the number keys and the on-screen display. Bouquets
are further named, ordered lists with an optional icon, independent of the
favourites: a channel may be in any number of bouquets, whether it is a
favourite or not. The Bouquet Editor shows Favourites first and the bouquets
after it. It adds, renames, reorders and removes bouquets, sets their icons
and reorders the channels of any list. Open **Icon** to choose a symbol, enter
up to three characters, select an image or restore the bouquet number.
**Add Channels** lets you pick from favourites or all channels. Drag a handle
to either edge to scroll through a long list, or use Alt+↑ and Alt+↓.
Its edits remain a draft until Apply is pressed; Restore returns to
the last applied lists, and closing with pending changes requires
confirmation.
The channel pane shows tabs at its bottom: ★ Favourites on the left, one tab
per bouquet (its icon, or its number), and All channels on the right; the
outer two can be hidden while there are bouquets. Every tab shows the
favourite numbers, + and − step through the open bouquet, and the Favourites
menu offers Favourites and each bouquet as submenus. Clicking a service makes
it the active channel and highlights it in every tab; startup selects the
remembered channel when available and otherwise the first available favourite.
The window title shows the active channel.

### Channel picons

In **Channel Editor → Picons**, select a folder for the primary or secondary
set. Place the PNG files directly in that folder. Each import replaces the
selected set, so keep service reference (SRP) and service name (SNP) files
together if you want both. A manual assignment takes priority. Automatic
matching tries SRP first, then the channel name. For example, `Demo HD` can
use `demo hd.png`, `demohd.png` or `demo.png`, in that order.

**Clear** removes the selected set, including manual assignments.
**Restore** undoes pending changes. **Apply** saves them to the viewer's
own picon folders and leaves the original import folder untouched.

## Timeshift and recording

The bottom bar pauses and resumes timeshift playback (also Space). Pausing
keeps the current picture while live input continues to fill the timeshift
cache; resuming restarts playback at the paused position, and seeking while
paused shows a still picture at the new position. The seek bar maps the entire
buffer linearly. The last ten pixels are reserved for returning to live TV.
The record button (also R)
writes the current service as an MPEG transport stream to the recordings
folder, which defaults to `~/Videos/OpenTVViewer` and is configured under
Settings → Recording. A recording starts at the latest cached access point,
stops when the channel changes, playback stops or the viewer exits, and
quitting while recording asks for confirmation. The save button selects part
of the timeshift buffer, preselecting the programme being watched, and saves
it in the background. Recordings are written as MPEG-TS or, selected under
Settings → Recording, remuxed without re-encoding into Matroska (.mkv); each
can get a JSON metadata file with the channel, times and programmes.

## Media files

File → Open Media File (Ctrl+O), a file dropped on the viewer, or a file given
on the command line plays recordings and other audio and video files with the
same controls in both backends: the bar then shows the elapsed time and
length, and Live TV returns to the channel. Transport streams keep DVB and
teletext subtitles; other containers are demultiplexed by the backend itself.
The FFmpeg backend does not yet play files without an audio stream.

## Multiple windows

Several viewer windows run in one process: File → New Window (Ctrl+N) or
starting the viewer again opens another window, and closing the last window
quits. With channel remembering enabled, closing a window keeps a channel
from a remaining TV window for the next launch.
Each window has its own channel, timeshift, recording, volume and
audio; channel data, favourites and settings are shared. Tuners are assigned
first come, first served: windows on the same transponder share one tuner, so
the same channel can be watched live in one window and time-shifted in
another, and a running tuner is never taken over. Channels no tuner can
receive for a window are dimmed in its favourites, and selecting one shows
an on-screen message instead of stopping the current channel. A new window
starts on the first favourite after the current window's channel that a tuner
can receive, wrapping to the start of the list, or on the same channel.
Encrypted channels use one OSCam process with a DVBAPI connection per window.

## Inspector

The QML inspector lists every tuner,
imports Enigma2 `satellites.xml` data, tunes selected transponders, and displays
live service, stream, and PID statistics. TS-file inspection remains available
through the command-line interface. Each frontend remains an independent
resource so later PiP and recording work can reserve multiple tuners safely.

## Build and test

~~~sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
# Tests that open an OpenGL window, best on a headless compositor:
OPENTV_GL_WINDOW_TESTS=1 ctest --test-dir build -R qt-sink
./build/opentv-viewer
./build/opentv-viewer movie.mkv
./build/opentv-inspector
./build/opentv-inspector --cli --list-adapters
./build/opentv-inspector --cli --file recording.ts
./build/opentv-inspector --cli --tune-satellite /dev/dvb/adapter0/frontend0 10729000 23500000 V 3 1 2 A
~~~

## Logging

OpenTVViewer logs warnings and critical errors by default. FFmpeg library
diagnostics use a stricter critical-only default, and Qt framework debug and
info messages are disabled. The graphical applications provide a compact
Logging settings page with a persistent level for each category. Applying a
change updates the running application immediately; Restore defaults returns
every category to its displayed built-in level. Existing command-line
selections take precedence over the saved levels.

Logs are always appended to the per-user state file shown on the Logging
settings page. On Linux this is normally
`~/.local/state/OpenTVViewer/OpenTVViewer.log`. Optional terminal output can be
enabled persistently from the same page and is disabled by default. Both
graphical applications and the inspector command-line interface accept
repeatable `--log <category>=<level>` options. Thresholds include the selected
level and everything more severe; the available levels are `debug`, `info`,
`warning`, `critical`, and `off`. Omitting the category applies the level to every
OpenTVViewer category.

Categories are hierarchical. For example, `playback` covers the controller and
both playback backends, while `playback.ffmpeg` selects only the FFmpeg backend.
FFmpeg codec and filter diagnostics are routed through
`playback.ffmpeg.library` instead of being written directly to standard error.
That child category inherits explicit `playback.ffmpeg` thresholds but remains
quiet during normal recoverable stream errors by default.
Later options override earlier options, making broad settings easy to refine:

~~~sh
./build/opentv-viewer --log playback=info --log playback.ffmpeg=debug
./build/opentv-inspector --log all=critical --log dvb=debug
./build/opentv-inspector --cli --log inspection=info --file recording.ts
./build/opentv-viewer --log-categories
~~~

Use `--log-categories` with either executable to list every category and its
purpose. Qt framework debug and info messages are also disabled by default;
use the `qt` or `qt.multimedia` categories when framework diagnostics are
needed.

## Dependencies and rendering

Install Qt 6 Core, Gui, Multimedia, Qml, and Quick development packages
together with the XKB, GStreamer, and FFmpeg development headers. On Debian,
these are provided by `qt6-base-dev`, `qt6-declarative-dev`,
`qt6-multimedia-dev`, `libxkbcommon-dev`, `libgstreamer1.0-dev`,
`libgstreamer-plugins-base1.0-dev`, `libavcodec-dev`, `libavfilter-dev`,
`libavformat-dev`, `libavutil-dev`, `libswresample-dev`, and
`libswscale-dev`. The native-format GPU renderer additionally requires
`libplacebo-dev` (7.349 or newer), `libegl-dev`, and `libqt6opengl6-dev`.
Teletext decoding and interactive page rendering require
`libzvbi-dev`. GStreamer playback also needs the base, good, bad, libav,
Qt 6, and system audio runtime plugins. Both video paths automatically
apply YADIF deinterlacing to interlaced streams and leave progressive streams
unchanged.
FFmpeg video uses libplacebo for native-plane colour conversion and scaling
when Qt Quick has a working OpenGL renderer. Progressive VAAPI frames are
imported through DMA-BUF/EGL when the driver permits it. CUDA frames currently
use a CPU download followed by native-plane upload; this is not zero-copy.
Interlaced frames retain CPU YADIF processing. Unsupported GPU rendering falls
back to the existing BGRA renderer. Playback diagnostics distinguish these paths.
The GPU output target is SDR sRGB, not native HDR; native frame colour/HDR
metadata is retained for libplacebo's colour management.
GStreamer uses the same libplacebo colour-processing policy in a GL filter before
`qml6glsink`. The filter takes native YUV/RGB GL textures (including 10-bit YUV)
and produces SDR sRGB textures without downloading video to the CPU or first
converting HDR to intermediate RGB. GStreamer retains audio,
clock synchronization and presentation; scaling remains with its Qt sink.
HDR tone mapping is enabled by default in both GPU paths. Press `T` to compare
it with unmapped (clipped) highlights; gamut and colour-space conversion remain
active in both modes. The toggle lasts for the application session. The shared
policy uses stream HDR metadata and library fallbacks, not dynamic peak detection.
The FFmpeg CPU fallback has no tone mapping. For GStreamer driver regressions,
start with `OPENTV_GSTREAMER_LEGACY_COLOR=1` to restore the original GL colour
conversion and Qt sink path (without libplacebo or the tone-mapping toggle).
The Qt Multimedia package is used only by the FFmpeg backend's low-level
`QAudioSink`; transport parsing, decoding, synchronization, and video rendering
do not use the removed Qt playback backend.
`libdvbcsa-dev` is required for CSA descrambling.

## OSCam and conditional access

Conditional access is opt-in under Settings → Conditional access. Enabling it
requires accepting the lawful-use and user-responsibility notice each time an
option is switched on; acceptance is not stored. DVBAPI descrambling and OSCam
automatic startup are separate options, so OpenTVViewer can connect to an
OSCam instance it does not own. The DVBAPI server address and port are
configurable and default to `127.0.0.1:17992`.

Automatic startup accepts either an absolute path to an externally built OSCam
executable or a command name available through `PATH`. No OSCam files are
created on a fresh installation or when settings are applied. The explicit
example-configuration initializer creates `oscam.conf`, `oscam.user`,
`oscam.server`, and `oscam.dvbapi` below the application settings directory.
It uses the applied DVBAPI port, binds OSCam services to loopback, and includes
a disabled fake network reader. If any target file exists, the settings window
asks before overwriting all four files. The example WebIf listens on
`127.0.0.1:17891`.

The system libdvbcsa supports normal CSA. Alternate CSA mode additionally
requires the `dvbcsa_bs_key_set_ecm` API from current VideoLAN libdvbcsa
sources, and OSCam must be built with `WITH_EXTENDED_CW` enabled. OpenTVViewer
uses ECM selector 4 with that API. The implementation keeps the original
control word for the stream schedule and uses the hardcoded alternate
permutation only for block-schedule bytes 0 and 4. The entry point is detected
at runtime; normal CSA remains available with an older distribution library,
while an alternate request is left scrambled and reported if the entry point
is absent.

Some conditional-access systems do not use the standard control-word checksum.
For those systems, configure the reader's `disablecrccws_only_for` value for
the exact CAID/provider combinations involved. A missing entry can make OSCam
log an ECM as found without sending PID mappings or control words to the DVBAPI
client. Avoid disabling the check globally.

## Data and compatibility

The satellite channel database uses the Enigma2 `lamedb` format. It stores a
channel against its DVB namespace, satellite, transponder, network, and service
identifiers rather than against the tuner used to discover it. This makes a
scanned service database directly reusable with current OpenATV/Enigma2 tools.
Complete PMT stream metadata—including video, audio, DVB subtitle, and teletext
PIDs, stream types, descriptions, languages, subtitle page identifiers and
types, and teletext page information—is cached in the versioned
`lamedb.opentv.json` sidecar. Existing channels populate this cache
automatically when first played, so rescanning is optional. The Enigma2
`lamedb` contents remain compatible and independent of this cache.
By default, complete live service information refreshes the canonical channel
name, provider, stream, and conditional-access metadata while a channel is
watched. This persistence can be disabled in the general Metadata settings;
playback still reads the live tables without saving them. Because favourites
refer to the canonical DVB service identity, a live channel-name update is
reflected in the channel list, favourites, editors, and viewer title.
The ordered favourites are stored separately in a versioned `favourites.json`
file using the same DVB namespace, transport-stream, network, and service
identity fields as Enigma2 service references. The `lamedb` file remains
untouched by favourite metadata. The editor stores bouquet
membership separately from the service database.

Channels imported from an Enigma2 receiver or an M3U/M3U8 playlist
(Channel Search, Network Streams tab) are stream channels: they are stored
with their source and their scanned PIDs in the versioned
`stream-channels.json` file, and their identity adds `@<source>` to the DVB
service identity taken from the Enigma2 service reference in the stream URL,
so they stay separate from the satellite channel of the same service. Each
stream is scanned once during the import; playback starts with the stored
PIDs and updates them from the live PMT.
Per-channel audio exceptions are stored separately in the versioned
`channel-preferences.json` file and are also keyed by stable DVB service
identity. Global audio preference ordering remains part of the application
settings.
Settings follow the platform configuration location. On Linux, configuration
is stored below `~/.config/OpenTVViewer` and imported data below
`~/.local/share/OpenTVViewer`.
Tuners can be disabled individually. Each enabled tuner has its own cable,
shares a cable with another tuner through a splitter, or has a separate cable
set up like another tuner. A cable carries a universal LNB with an optional
DiSEqC 1.0 switch (Direct or inputs A-D), Unicable (EN 50494) or JESS (EN 50607)
with a user band per tuner. The channel-search window offers only satellites
configured for its selected tuner. The channel pane appears when the pointer
reaches the right 20-pixel screen edge and remains visible while hovered. Its
Pin button keeps the pane open and remembers that state across launches. Its
search field can be always visible, disabled, or opened from a button on the
scroll bar; All channels always provides search. The pane's tabs, start tab,
numbering and wrapping are set on the Channel pane settings page.
Playback, recording and further viewer windows take the first free tuner that
can receive the channel; tuners sharing a DiSEqC cable are busy while another
needs a different satellite, polarisation or band. Unicable and JESS have been
tested only against their specifications, not yet on real hardware.

## Packaging

[Debian builds and releases](debian-releases.md) explains how to download
tested Debian 13 packages, publish tested binaries and matching
sources to the shared ClemensOSS APT repository with a version tag.

- Debian: the repository is a native Debian source package. Build its source
  package with `dpkg-buildpackage -S -us -uc`, then pass the generated `.dsc`
  file to `sbuild` for a clean binary build. Installed packages include the
  OpenTVViewer licence and third-party dependency notices.
- Follow the [AppImage build instructions](../README.md#build-an-appimage)
  to stage the viewer and its dependencies. The notice collector uses Debian
  package records and ELF build IDs to identify relocated libraries. Inspect
  the final image and review the [distribution checklist](../THIRD_PARTY_NOTICES.md#distributor-checklist)
  before publishing it. The Debian workflow tests the collector separately
  from building an AppImage.
