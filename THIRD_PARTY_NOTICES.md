# Third-party notices

OpenTVViewer is distributed under GPL-3.0-or-later. The complete licence for
OpenTVViewer itself is in `LICENSE`. Both applications embed these notices,
the GPL and the libplacebo copyright and LGPL texts. Installed copies are
in `share/doc/opentvviewer/` under the installation prefix.

The source tree does not contain copies of the libraries listed below. They are
linked dynamically or loaded as system plug-ins. A distribution package must
ship the licence and copyright records for the exact library builds it conveys.
In particular, optional features and build configuration can change the
effective FFmpeg and GStreamer licence.

Debian packages depend on separately installed system packages; their complete
copyright records are available below `/usr/share/doc/<package>/copyright`.
The AppImage build generates `ThirdPartyPackages.txt`, copies each bundled
package's copyright record, and includes the system common-licence texts below
`usr/share/doc/opentvviewer/third-party-packages/` in the AppImage.

## Release snapshots

The public development history starts on 23 December 2026. The separate
`v0.5.2` tag preserves the original release files. When rebuilding or
redistributing a release, check the notices in that revision and the exact
dependencies you include. Versions and licence terms can change.

## AppImage runtime and launcher

The AppImage bundles the Qt 6 XDG Desktop Portal platform theme from
Debian's `qt6-xdgdesktopportal-platformtheme` package (qt6-base).
Its file picker implementation is copyright 2017–2018 Red Hat, Inc.
The generated package notices include its copyright record and the LGPL v3 text.

The automatic amd64 build uses [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy/releases/tag/1-alpha-20251107-1)
and its [Qt plugin](https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/tag/1-alpha-20250213-1)
to generate the launcher. It embeds the [AppImage type 2 runtime](https://github.com/AppImage/type2-runtime/tree/20251108)
with musl, libfuse, squashfuse, zstd, zlib and mimalloc. Their notices are in
[packaging/appimage/runtime-notices](packaging/appimage/runtime-notices)
and under `usr/share/doc/opentvviewer/runtime-notices/` in the image.
The [tool download script](packaging/appimage/fetch-tools.sh) records the exact
inputs and checksums. Custom packaging tools may use different runtimes.

Before distributing the image, provide the corresponding sources and
relinking materials for the statically linked LGPL library, including the
[libfuse patch and build scripts](https://github.com/AppImage/type2-runtime/tree/20251108/scripts).
Keep these materials with the release.

## Documentation images

The README screenshot `docs/screenshots/viewer.png` shows BBC One London
HD broadcasting *The Repair Shop at Christmas*. The programme footage and
BBC branding belong to their respective rights holders. The project GPL
grant does not cover them. No permission for public redistribution is
documented. Exclude the image from release archives. See the
[BBC terms, section 8](https://downloads.bbc.co.uk/usingthebbc/bbc_terms_of_use.pdf#page=11).

The Bouquet Editor screenshot uses fictional sample data.

## Direct dependencies

### Qt 6

- Components: Qt Core, Concurrent, GUI, Multimedia, Network, OpenGL, QML, Quick and SQL, including their
  runtime QML and platform plug-ins
- Upstream: https://www.qt.io/
- Licence used by OpenTVViewer: LGPL-3.0-only, dynamically linked
- Principal copyright: Copyright (C) The Qt Company Ltd. and other Qt
  contributors. Qt Multimedia also contains work copyright Research In Motion,
  Jolla Ltd., and other contributors.
- Qt contains third-party components under additional compatible licences. A
  binary distributor must retain the complete copyright record supplied with
  the exact Qt packages it bundles.

### FFmpeg

- Components: libavcodec, libavfilter, libavformat, libavutil, libswresample,
  and libswscale
- Upstream: https://ffmpeg.org/
- Licence: predominantly LGPL-2.1-or-later; enabling GPL components changes the
  resulting libraries to GPL-2.0-or-later, and some configurations can impose
  other terms. OpenTVViewer is GPL-3.0-or-later and can be distributed with
  compatible GPL builds.
- Copyright: Copyright (C) the FFmpeg developers and contributors, including
  Fabrice Bellard, Michael Niedermayer, and the many contributors identified in
  the copyright record shipped by the selected FFmpeg distribution.

### libplacebo

- Component: GPU video rendering, colour conversion, and FFmpeg frame import
- Upstream: https://code.videolan.org/videolan/libplacebo
- Licence: LGPL-2.1-or-later, dynamically linked; compatible with this
  application's GPL-3.0-or-later distribution.
- Copyright: 2017-2024 libplacebo project, 2017-2018 the mpv developers,
  and contributors identified in the selected package's copyright record.
- The FFmpeg integration header is compiled into the viewer. Its LGPL terms
  and attribution remain applicable; the complete selected package copyright
  record and licence text are included under `licenses/libplacebo/`.
  The reference record is from Debian libplacebo-dev 7.349.0-3. Installations
  include the build's `libav.h` and `libav_internal.h` there as well. Check the
  record against the development package when changing the build environment.
- Debian resolves the shared-library runtime dependency automatically.
  AppImage dependency collection must retain libplacebo and the copyright
  records for its bundled dependencies, as for the other linked libraries.

### EGL / OpenGL

- Components: the system graphics interface and Qt OpenGL integration
- EGL/OpenGL specification upstream: https://www.khronos.org/
- Implementations are supplied by the system graphics stack. Binary bundles
  must include the notices for the particular implementations they redistribute.

### GLib and GObject

- Components include libglib-2.0 and libgobject-2.0, used by the GStreamer backend.
- Upstream [GNOME GLib](https://gitlab.gnome.org/GNOME/glib)
- The core libraries use LGPL-2.1-or-later. Additional terms apply to
  individual files and Unicode data.
- Copyright belongs to the GLib authors and contributors listed in the
  installed package record (`libglib2.0-0t64` on Debian 13).

### GStreamer

- Components: GStreamer core, App, Video and OpenGL libraries, plus runtime playback plug-ins
- Upstream: https://gstreamer.freedesktop.org/
- Licence for core and base libraries: LGPL-2.1-or-later
- Copyright: Copyright (C) contributors to the GStreamer project, including
  Erik Walthinsen and other contributors identified in the package copyright
  records.
- Individual runtime plug-ins can have different licences. Distributors must
  include the records for every plug-in actually bundled.

### ZVBI

- Component: libzvbi, used to decode and render teletext
- Upstream: https://github.com/zapping-vbi/zvbi
- Library sources include LGPL-2.0-or-later and LGPL-2.1-or-later files. Other parts of the
  upstream project are GPL-2.0-or-later.
- Copyright: Copyright (C) 1999-2013 Michael H. Schimek and other contributors
  identified in the ZVBI copyright record.

### libdvbcsa

- Component: libdvbcsa, used for DVB Common Scrambling Algorithm processing
- Upstream: https://www.videolan.org/developers/libdvbcsa.html
- Licence: GPL-2.0-or-later
- Copyright: Copyright (C) 2006-2011 Alexandre Becoulet, 2011 Erik Tews, and
  other contributors identified in the libdvbcsa copyright record.

### iconv

- Component: the platform iconv implementation, used for DVB text conversion
- GNU libiconv upstream: https://www.gnu.org/software/libiconv/
- GNU C Library upstream: https://www.gnu.org/software/libc/
- Licence for the library implementation: LGPL-2.1-or-later. On GNU/Linux this
  functionality is normally supplied by the GNU C Library as a system library;
  other platforms can use GNU libiconv or their native implementation.
- Copyright for the GNU implementations: Copyright (C) Free Software
  Foundation, Inc. and contributors.

## Platform and runtime components

OpenTVViewer also uses the C/C++ runtime, the operating-system dynamic loader,
Linux DVB userspace interfaces on Linux, graphics and audio platform plug-ins,
and media codecs selected at runtime. These are not included in the source tree.
When a binary format bundles any of them, its generated bundle manifest and the
corresponding upstream copyright records are authoritative.

OSCam is an optional, separately installed external application. OpenTVViewer
does not distribute OSCam; OSCam's own distribution terms apply independently.

## Distributor checklist

For every release format, review the final artifact and its matching source.
The AppImage manifest alone cannot establish redistribution permission. Check
the AppImage runtime, generated launch scripts, relocated plugins, QML modules,
codecs, patched binaries and non-Debian files separately. Record patches and
build flags. Reject nonredistributable builds, including FFmpeg built with
`--enable-nonfree`. See [FFmpeg licensing](https://ffmpeg.org/legal.html)
and [Qt distribution obligations](https://www.qt.io/development/open-source-lgpl-obligations).


1. Record the exact name and version of each conveyed third-party package.
2. Include its complete copyright notice and licence text.
3. Record its upstream source location and any local modifications.
4. Preserve relinking and corresponding-source rights required by LGPL/GPL
   dependencies. Provide matching sources, build instructions and patches for
   bundled components where required. Keep source access available to everyone
   receiving binaries, including users who download older releases.
5. Recheck optional codecs and plug-ins instead of assuming the licence of a
   previous build.
