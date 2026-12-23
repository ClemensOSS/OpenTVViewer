#!/usr/bin/env bash
set -euo pipefail

appDirectory=$(mktemp -d)
trap 'rm -rf "$appDirectory"' EXIT
collector=packaging/appimage/collect-third-party-notices.sh
docs="$appDirectory/usr/share/doc/opentvviewer"
library=libglib-2.0.so.0
original="/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)/$library"
mkdir -p "$appDirectory/usr/lib"
cp -L "$original" "$appDirectory/usr/lib/$library"
# linuxdeploy dereferences Debian's libgomp1 -> gcc-*-base doc symlink.
# Ownership must come from the ELF file, not the copied copyright path.
gompLibrary="/usr/lib/$(dpkg-architecture -qDEB_HOST_MULTIARCH)/libgomp.so.1"
cp -L "$gompLibrary" "$appDirectory/usr/lib/"
install -D /usr/share/doc/libgomp1/copyright "$appDirectory/usr/share/doc/libgomp1/copyright"
bash "$collector" "$appDirectory"
cmp /usr/share/doc/libgomp1/copyright "$docs/third-party-packages/libgomp1/copyright"
owner=$(dpkg-query -S "$original")
owner=${owner%%: *}
grep -Fq "$(dpkg-query -W -f='${Version}\t${source:Package}\t${source:Version}' "$owner")" "$docs/ThirdPartyPackages.txt"
cmp "/usr/share/doc/${owner%%:*}/copyright" "$docs/third-party-packages/${owner%%:*}/copyright"
cmp /usr/share/common-licenses/LGPL-2.1 "$docs/third-party-packages/common-licenses/LGPL-2.1"

cp -L "$original" "$appDirectory/usr/lib/libunknown.so"
if bash "$collector" "$appDirectory" 2>"$appDirectory/error"
then
	echo "An unidentified shared library was accepted" >&2
	exit 1
fi
grep -q libunknown.so "$appDirectory/error"
