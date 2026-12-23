#!/bin/sh
set -eu

viewer=$1
profile=$(mktemp -d)
trap 'rm -rf "$profile"' EXIT
export XDG_CONFIG_HOME="$profile/config" XDG_DATA_HOME="$profile/data"
export XDG_RUNTIME_DIR="$profile" XDG_STATE_HOME="$profile/state" XDG_CACHE_HOME="$profile/cache"
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software

if ! gst-inspect-1.0 qml6glsink >/dev/null 2>&1
then
	echo "Skipping viewer startup test without GStreamer's Qt 6 sink"
	exit 77
fi

# No satellite routes are configured in this profile, so no tuner is used.
mkdir -p "$XDG_DATA_HOME/OpenTVViewer"
cat > "$XDG_DATA_HOME/OpenTVViewer/lamedb" <<'DB'
eDVB services /4/
transponders
00c00000:0001:0001
	s 11494000:22000000:0:3:192:2:0:1:2:3:2
/
end
services
0001:00c00000:0001:0001:1:0:0
First
p:Test
0002:00c00000:0001:0001:1:0:0
Second
p:Test
end
Have a lot of bugs!
DB

first=12582912:1:1:1
second=12582912:1:1:2
session="$XDG_CONFIG_HOME/OpenTVViewer/channel-session.ini"

checkRememberedChannel()
{
	OPENTV_AUTOMATION="$1" "$viewer"
	if ! grep -Fxq "lastChannelIdentity=$2" "$session"
	then
		echo "Expected $2 after $1"
		cat "$session"
		exit 1
	fi
}

openBoth="channel:$first;window;channel:$second"
checkRememberedChannel "$openBoth;close;close" "$first"
# Quit directly after closing the first window. The surviving window has
# to be remembered even when it never receives its own close event.
checkRememberedChannel "$openBoth;target:0;channel:$second;channel:$first;close;quit" "$second"
