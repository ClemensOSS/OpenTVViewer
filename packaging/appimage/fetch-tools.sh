#!/usr/bin/env bash
set -euo pipefail

toolDirectory=${1:?Usage: fetch-tools.sh DIRECTORY}
if [[ $(uname -m) != x86_64 ]]
then
	echo "Automatic AppImage tool setup supports x86_64. Install linuxdeploy and its Qt and AppImage plugins on PATH." >&2
	exit 1
fi

mkdir -p "$toolDirectory"
cd "$toolDirectory"
temporary=$(mktemp .download.XXXXXXXX)
trap 'rm -f -- "$temporary"' EXIT

fetchTool()
{
	local name=$1 url=$2 checksum=$3
	if ! echo "$checksum  $name" | sha256sum --status -c - 2>/dev/null
	then
		curl --fail --location --show-error --retry 3 "$url" -o "$temporary"
		echo "$checksum  $temporary" | sha256sum -c -
		mv -f -- "$temporary" "$name"
	fi
	chmod u+x "$name"
}

fetchTool linuxdeploy \
	https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
	c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
fetchTool linuxdeploy-plugin-qt \
	https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage \
	15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
fetchTool runtime-x86_64 \
	https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
	2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
