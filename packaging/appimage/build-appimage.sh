#!/usr/bin/env bash
set -euo pipefail

buildDirectory=${1:-build-appimage}
appDirectory=${2:-AppDir}
scriptDirectory=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
sourceDirectory=$(cd -- "$scriptDirectory/../.." && pwd)
appRun="$scriptDirectory/AppRun"

if ! command -v linuxdeploy >/dev/null
then
	toolDirectory=$(realpath -m "$buildDirectory/tools")
	"$scriptDirectory/fetch-tools.sh" "$toolDirectory"
	export PATH="$toolDirectory:$PATH"
	export APPIMAGE_EXTRACT_AND_RUN=1
	export LDAI_RUNTIME_FILE="$toolDirectory/runtime-x86_64"
	mkdir -p "$appDirectory/usr/share/doc/opentvviewer"
	cp -R "$scriptDirectory/runtime-notices" "$appDirectory/usr/share/doc/opentvviewer/"
fi

qmakeCommand=${QMAKE:-}
if [[ -z "$qmakeCommand" ]]
then
	for candidate in qmake6 qmake
	do
		if command -v "$candidate" >/dev/null 2>&1
		then
			qmakeCommand=$candidate
			break
		fi
	done
fi
if [[ -z "$qmakeCommand" ]] || ! command -v "$qmakeCommand" >/dev/null 2>&1
then
	echo "Unable to locate qmake; set QMAKE to the Qt 6 qmake executable" >&2
	exit 1
fi

export QMAKE=$(command -v "$qmakeCommand")
qtPluginDirectory=$("$qmakeCommand" -query QT_INSTALL_PLUGINS)
if [[ -z "$qtPluginDirectory" || ! -d "$qtPluginDirectory" ]]
then
	echo "Unable to locate the Qt plugin directory" >&2
	exit 1
fi

portalPlugin="$qtPluginDirectory/platformthemes/libqxdgdesktopportal.so"
if [[ ! -f "$portalPlugin" ]]
then
	echo "Install qt6-xdgdesktopportal-platformtheme to bundle desktop file pickers" >&2
	exit 1
fi

waylandPlatformPluginNames=()
for pluginName in libqwayland.so libqwayland-egl.so libqwayland-generic.so
do
	if [[ -f "$qtPluginDirectory/platforms/$pluginName" ]]
	then
		waylandPlatformPluginNames+=("$pluginName")
	fi
done
if [[ ${#waylandPlatformPluginNames[@]} -eq 0 ]]
then
	echo "Unable to locate Qt's Wayland platform plugin" >&2
	exit 1
fi

waylandPluginDirectories=(
	wayland-decoration-client
	wayland-graphics-integration-client
	wayland-shell-integration
)
for pluginDirectoryName in "${waylandPluginDirectories[@]}"
do
	if [[ ! -d "$qtPluginDirectory/$pluginDirectoryName" ]]
	then
		echo "Unable to locate Qt's $pluginDirectoryName plugins" >&2
		exit 1
	fi
done

bundledSourceManifest=$(mktemp)
trap 'rm -f -- "$bundledSourceManifest"' EXIT

install -Dm755 "$portalPlugin" "$appDirectory/usr/plugins/platformthemes/libqxdgdesktopportal.so"
printf '%s\n' "$portalPlugin" >> "$bundledSourceManifest"

gstreamerElements=(
	appsrc
	tsdemux
	queue
	decodebin
	videoconvert
	deinterlace
	glupload
	qml6glsink
	audioconvert
	audioresample
	volume
	autoaudiosink
	h264parse
	aacparse
	avdec_h264
	avdec_aac
	pulsesink
)

gstreamerPluginDirectory="$appDirectory/usr/lib/gstreamer-1.0"
mkdir -p "$gstreamerPluginDirectory"

declare -A bundledGstreamerPlugins
for element in "${gstreamerElements[@]}"
do
	pluginPath=$(LC_ALL=C gst-inspect-1.0 "$element" \
		| sed -n 's/^  Filename[[:space:]]*//p' \
		| head -n 1)
	if [[ -z "$pluginPath" || ! -f "$pluginPath" ]]
	then
		echo "Unable to locate the GStreamer plugin providing $element" >&2
		exit 1
	fi

	if [[ -n "${bundledGstreamerPlugins[$pluginPath]:-}" ]]
	then
		continue
	fi

	install -m 755 "$pluginPath" "$gstreamerPluginDirectory/"
	printf '%s\n' "$pluginPath" >> "$bundledSourceManifest"
	bundledGstreamerPlugins[$pluginPath]=1
done

gstreamerScannerDirectory=$(pkg-config --variable=pluginscannerdir gstreamer-1.0)
gstreamerScanner="$gstreamerScannerDirectory/gst-plugin-scanner"
if [[ ! -x "$gstreamerScanner" ]]
then
	echo "Unable to locate the GStreamer plugin scanner" >&2
	exit 1
fi

install -D -m 755 \
	"$gstreamerScanner" \
	"$appDirectory/usr/libexec/gstreamer-1.0/gst-plugin-scanner"
printf '%s\n' "$gstreamerScanner" >> "$bundledSourceManifest"

for pluginDirectoryName in "${waylandPluginDirectories[@]}"
do
	sourcePluginDirectory="$qtPluginDirectory/$pluginDirectoryName"
	destinationPluginDirectory="$appDirectory/usr/plugins/$pluginDirectoryName"
	mkdir -p "$destinationPluginDirectory"
	cp -a -- "$sourcePluginDirectory/." "$destinationPluginDirectory/"
	find "$sourcePluginDirectory" -type f -print >> "$bundledSourceManifest"
done

extraPlatformPlugins="${EXTRA_PLATFORM_PLUGINS:+$EXTRA_PLATFORM_PLUGINS;}libqoffscreen.so"
for pluginName in "${waylandPlatformPluginNames[@]}"
do
	extraPlatformPlugins="${extraPlatformPlugins:+$extraPlatformPlugins;}$pluginName"
	printf '%s\n' \
		"$qtPluginDirectory/platforms/$pluginName" \
		>> "$bundledSourceManifest"
done

DESTDIR="$appDirectory" cmake --install "$buildDirectory" --prefix /usr --strip
EXTRA_PLATFORM_PLUGINS="$extraPlatformPlugins" \
QML_SOURCES_PATHS="$sourceDirectory/src" \
linuxdeploy \
	--appdir "$appDirectory" \
	--custom-apprun "$appRun" \
	--plugin qt

for pluginName in "${waylandPlatformPluginNames[@]}"
do
	if [[ ! -f "$appDirectory/usr/plugins/platforms/$pluginName" ]]
	then
		echo "linuxdeploy did not bundle the Qt platform plugin $pluginName" >&2
		exit 1
	fi
done

"$scriptDirectory/collect-third-party-notices.sh" \
	"$appDirectory" \
	"$bundledSourceManifest"
# The package records are complete. The output pass only sees relocated paths.
DISABLE_COPYRIGHT_FILES_DEPLOYMENT=1 linuxdeploy \
	--appdir "$appDirectory" \
	--custom-apprun "$appRun" \
	--output appimage
