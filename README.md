# OpenTVViewer

Watch, pause and record live TV on Linux. Tune a satellite dish with a DVB
adapter, stream from an Enigma2 receiver or import an M3U playlist. You can
also open a recording without setting up a tuner.

[Install on Debian or Ubuntu](#install-on-debian) · [Build from source](#build-from-source) · [Build an AppImage](#build-an-appimage) · [Illustrated user manual](https://clemensoss.github.io/OpenTVViewer/) · [YouTube](https://www.youtube.com/@OpenTVViewer) · [Roadmap](ROADMAP.md) · [Support on Ko-fi](https://ko-fi.com/clemensoss)

![OpenTVViewer tuned to BBC One HD via satellite, showing The Repair Shop at Christmas and the next programme](docs/screenshots/viewer.png)

**OpenTVViewer was written entirely with AI.** Development began in August 2026.
The initial public commit includes work produced with GPT-6.1 Sol, GPT-6 Astra,
Opus 5.5 and Fable 5.2.

**Published 23 December 2026.** Earlier development history is archived privately.
Starting with [v0.5.3](https://github.com/ClemensOSS/OpenTVViewer/tree/v0.5.3),
the Trixie and Sid packages are built from the same public release tag.

[Contributions](#get-involved) are welcome, whether you write code by hand or use AI.

<a id="install-on-debian"></a>

## Install on Debian or Ubuntu

Choose **one** suite on amd64. Keep `suite=trixie` for Debian 13 (stable)
or set `suite=sid` for Debian unstable. Trixie is the primary target.
Sid builds are tested separately and may lag during Debian transitions.
On Ubuntu 26.04 LTS, the setup selects the experimental `resolute` suite
automatically. Check the [archive](https://clemensoss.github.io/apt/) for the
first published build. Existing Trixie installations need no changes.

The source file includes its signing key. The `sha256sum` line checks the
download against the expected checksum. If it differs, the commands stop
before installing the file. Verify the key fingerprint independently.

The [APT preference](https://clemensoss.github.io/apt/clemensoss.pref) below
gives ClemensOSS **priority 200**, below the distribution’s usual **500**. When both
archives offer a package, APT normally prefers the distribution. If the repository
is already installed, start at the `printf` line and run `sudo apt update`.
See [Debian’s pinning rules](https://manpages.debian.org/trixie/apt/apt_preferences.5.en.html)
for custom priorities and target releases.

```sh
(
  set -e
  sudo apt update
  sudo apt install ca-certificates curl
  work=$(mktemp -d)
  cd "$work"
  # Set suite=sid for Debian unstable.
  suite=trixie
  . /etc/os-release
  if [ "$ID" = ubuntu ]; then
    suite=$VERSION_CODENAME
    if [ "$suite" != resolute ]; then
      echo "Only Ubuntu 26.04 LTS is supported."
      exit 1
    fi
  fi
  case "$suite" in
    trixie) file=clemensoss.sources
            checksum=997730d72223e823389e9322ef133eefd9433a7c0a5edc5b10ff033264cc8654 ;;
    sid)    file=clemensoss-sid.sources
            checksum=3ada532e3403da5abab06c8208563b79c6820553cbb7092acbbf8eae1e395325 ;;
    resolute) file=clemensoss-resolute.sources
              checksum=59d8b994ac291b90d24429cc906e419e7ce852ffadd64f4779e9c97a04ab2f73 ;;
    *) exit 1 ;;
  esac
  curl -fsSLO "https://clemensoss.github.io/apt/$file"
  echo "$checksum  $file" | sha256sum -c -
  sudo install -m 0644 "$file" /etc/apt/sources.list.d/clemensoss.sources
  printf '%s\n' 'Package: *' 'Pin: release o=ClemensOSS' 'Pin-Priority: 200' | sudo tee /etc/apt/preferences.d/clemensoss.pref >/dev/null
  sudo apt update
  apt-cache policy opentvviewer
  sudo apt install opentvviewer
)
```

Launch **OpenTVViewer** from the applications menu or run `opentv-viewer`.
The same package includes `opentv-inspector`. Updates arrive through the
normal `sudo apt update` and `sudo apt upgrade` commands.

<details>
<summary>Check the signing key, download source or remove the package</summary>

The [ClemensOSS archive key](https://clemensoss.github.io/apt/clemensoss.asc)
has primary fingerprint `0348 DCD5 13A8 EB1A 0682 94A6 0D93 7BE8 B333 1CFD`.
To inspect it with GnuPG and download the corresponding source, run

```sh
curl -fsSL https://clemensoss.github.io/apt/clemensoss.asc | gpg --show-keys --fingerprint
apt-cache policy opentvviewer
apt source opentvviewer
```

To remove OpenTVViewer, run `sudo apt remove opentvviewer`. Only remove the
shared repository if you no longer want updates for **any** ClemensOSS package.

```sh
sudo rm /etc/apt/sources.list.d/clemensoss.sources /etc/apt/preferences.d/clemensoss.pref
sudo apt update
```

</details>

## Start watching

| What you have | Where to start |
| --- | --- |
| A recording or video file | Drop it onto the viewer or press **Ctrl+O**. |
| An Enigma2 receiver or M3U/M3U8 playlist | Open **File → Channel Search → Network Streams** and import your channels. |
| A satellite tuner | Configure the tuner, cable and satellites in **Settings**. Open **File → Channel Search** and scan a satellite or a single transponder. |

Move the pointer to the right edge to open the channel list. Pin it to keep
it visible, or pick a channel and move back over the picture.

- **Pause live TV** with **Space**. Drag the seek bar to replay a moment, or save part of the buffer after it happened.
- **Record** with **R**. Choose MPEG-TS or Matroska in **Settings → Recording**.
- **Watch a second channel** with **Ctrl+N**. Two windows can share one tuner when both channels use the same transponder.
- **Switch languages or subtitles** in **Playback**. Press **V** for interactive teletext.

### GPU video decoding

Both GStreamer and FFmpeg can use your GPU to decode video. In **Settings → Playback**,
set **Video decoding** to **Automatic (hardware preferred)**. Leave **Hardware decoder**
on **Automatic (prefer rendering GPU)** or pick a specific device. Click **Apply**
to restart playback with the new settings.

**Press Q while watching** to open playback diagnostics. Check **Hardware decode**
and **Device/API** to see whether the current stream uses your GPU. **Rendering**
shows how the picture reaches the screen. A GPU can draw the picture even when
the CPU decodes the video.

If the selected GPU can’t decode a stream, playback falls back to software.
To troubleshoot stuttering or picture problems, try **Software only** and
compare the same channel. See [playback backends](docs/playback-backends.md)
for details on VA-API, NVDEC and interlaced video.

## Organise your channels

Star channels in **File → Channel Editor** to give them number keys.
Use **File → Bouquet Editor** to group channels by topic, language or household
member. A bouquet is an ordered list. A channel can belong to several lists
and keeps its favourite number in each one.

![Bouquet Editor with sample news channels from two satellites and a network receiver](docs/screenshots/bouquets.png)

Drag a row by its handle and hold it near the top or bottom to scroll.
Choose **Icon** to give the list a symbol, short label or image. **Apply**
saves your changes and **Restore** returns to the last saved lists.

**Seeing a name twice?** Regional broadcasts can share a name, and a receiver
may offer the same service as your tuner. Check the source and service ID
in **Add Channels** to choose which one to keep in your bouquet.

## Build from source

Use CMake 3.24 or newer and a C++20 compiler. The [Debian package manifest](debian/control)
lists build and runtime dependencies. Ubuntu 26.04 LTS (amd64) has an
[experimental package build and Docker instructions](docs/debian-releases.md#ubuntu-2604-lts).
Ubuntu 24.04 LTS ships older versions of Qt and libplacebo than this build requires.

On Debian 13, install the dependencies from the
repository root. These commands also prepare the system for an AppImage build.

```sh
sudo apt update
sudo apt build-dep .
sudo apt install build-essential qt6-wayland gstreamer1.0-tools \
  gstreamer1.0-libav gstreamer1.0-plugins-bad gstreamer1.0-qt6 gstreamer1.0-alsa \
  qml6-module-qtqml qml6-module-qtqml-models qml6-module-qtqml-workerscript \
  qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-dialogs \
  qml6-module-qtquick-layouts qml6-module-qtquick-templates qml6-module-qtquick-window
```

For a regular desktop build, run

```sh
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/opentv-viewer
```

The included **OpenTV Inspector** shows live services, streams and packet
statistics. Run `./build/opentv-inspector` for the desktop app or inspect a
transport stream from the terminal.

```sh
./build/opentv-inspector --cli --list-adapters
./build/opentv-inspector --cli --file recording.ts
```

## Build an AppImage

I publish .deb packages for Debian and Ubuntu. You’re welcome to build and share your own
AppImage under the [redistribution terms](#redistribution).

The [AppImage script](packaging/appimage/build-appimage.sh) bundles the
viewer, inspector, Qt plugins and GStreamer components into a portable
Linux application. Launching the AppImage opens the viewer.

Install the [Debian dependencies above](#build-from-source) first. On Debian 13
**amd64**, run these commands from the repository root. If you already built
the Release binaries, you can rerun just the packaging command.

```sh
sudo apt install binutils ca-certificates curl file qt6-declarative-dev-tools qt6-xdgdesktopportal-platformtheme
cmake -S . -B build/appimage -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/appimage --parallel
bash packaging/appimage/build-appimage.sh build/appimage "$(mktemp -d)"
```

If `linuxdeploy` is missing, the script [downloads pinned tools](packaging/appimage/fetch-tools.sh)
from GitHub, verifies their SHA-256 checksums and reuses them in
`build/appimage/tools/`. This includes the Qt plugin, AppImage output plugin
and runtime. No system-wide installation is needed. If you supply your own
`linuxdeploy` on `PATH`, install both plugins alongside it.

Run `./OpenTVViewer-x86_64.AppImage` from the current directory to start the viewer.
The AppImage uses the desktop portal for file and folder selection when available.
Qt provides a built-in picker on systems without a portal.

## Redistribution

You’re welcome to copy, modify and redistribute OpenTVViewer under the
[GNU GPL v3 or later](LICENSE).

I’m responsible for the .deb packages I publish. They contain mainly
OpenTVViewer code and assets. The viewer and inspector use shared libraries
installed separately by APT. The viewer also compiles in code from libplacebo
headers, which the package includes with their [licence and attribution](THIRD_PARTY_NOTICES.md#libplacebo).

You’re responsible for what you redistribute, including any libraries or
plugins you bundle. See the [distributor checklist](THIRD_PARTY_NOTICES.md#distributor-checklist)
for notice and source code requirements.

## Possible future features

- Windows support
- Scheduled recordings from the programme guide, possibly waking the computer from sleep
- Cable TV reception with DVB-C tuners
- A searchable TV guide and XMLTV import

None of these features is promised. What gets built depends on demand,
the maintainer’s available time and community contributions. The
[roadmap](ROADMAP.md) has more ideas.

## Get involved

I focus on **Debian stable** and also build for Sid and Ubuntu 26.04 LTS.
Packages for other distributions are welcome, either as contributions to
this repository or in a separate project. If you maintain a package elsewhere,
please open an issue with a link so others can find it.

[Open a GitHub issue](https://github.com/ClemensOSS/OpenTVViewer/issues/new)
to report a bug, request a feature or discuss a change you’d like to make.
For bugs, include your Linux distribution, OpenTVViewer version, playback
backend and steps to reproduce the problem.

We welcome [pull requests](https://github.com/ClemensOSS/OpenTVViewer/pulls)
written by hand, with AI assistance or entirely with AI. Link the related
issue when there is one and describe how you tested the change.

## Further reading

- [User manual](docs/index.html) (open the local HTML file in a browser)
- [Technical reference](docs/reference.md) · [FFmpeg and GStreamer](docs/playback-backends.md)
- [Logs and troubleshooting](docs/reference.md#logging) · [Channel files and Enigma2 compatibility](docs/reference.md#data-and-compatibility)
- [Debian and Ubuntu releases](docs/debian-releases.md) · [Packaging](docs/reference.md#packaging)
- [GPL-3.0-or-later](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)

Read the notices in **Help → About OpenTVViewer → Licences and third-party
notices** or choose **Licences** in the Inspector toolbar. Both applications
include the texts offline. In the AppImage, **Open documentation folder**
also gives access to the individual package copyright records.
