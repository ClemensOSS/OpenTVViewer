#!/usr/bin/env bash
set -euo pipefail

workDirectory=$(mktemp -d)
trap 'rm -rf "$workDirectory"' EXIT
sourceDirectory="$workDirectory/opentvviewer"
mkdir "$sourceDirectory"
git -c safe.directory="$PWD" archive HEAD | tar -x -C "$sourceDirectory"

if [[ ${GITHUB_REF_TYPE:-} == tag ]]
then
	commitDate=$(git -c safe.directory="$PWD" log -1 --format=%cD)
	(cd "$sourceDirectory" && bash packaging/debian/set-release-version.sh "$GITHUB_REF_NAME" "$commitDate")
fi
version=$(dpkg-parsechangelog -l"$sourceDirectory/debian/changelog" -S Version)
grep -Fxq "project(OpenTVViewer VERSION $version LANGUAGES C CXX)" "$sourceDirectory/CMakeLists.txt"

suite=${DEBIAN_SUITE:-trixie}
case "$suite" in
	trixie) ;;
	sid)
		version="${version}+sid1"
		distribution=unstable
		target="Debian Sid"
		noticeOrigin=Debian
		;;
	resolute)
		version="${version}+resolute1"
		distribution=resolute
		target="Ubuntu 26.04"
		noticeOrigin=Ubuntu
		sed -i "s/2017-2024 libplacebo project/2017-2026 libplacebo project/" "$sourceDirectory/THIRD_PARTY_NOTICES.md"
		;;
	*) echo "Unsupported suite: $DEBIAN_SUITE" >&2; exit 1 ;;
esac

if [[ $suite != trixie ]]
then
	(
		cd "$sourceDirectory"
		cp /usr/share/doc/libplacebo-dev/copyright licenses/libplacebo/copyright
		placeboVersion=$(dpkg-query -W -f='${Version}' libplacebo-dev)
		sed -i "s/from Debian libplacebo-dev 7[.]349[.]0-3/from $noticeOrigin libplacebo-dev $placeboVersion/" THIRD_PARTY_NOTICES.md
		{
			echo "opentvviewer ($version) $distribution; urgency=medium"
			echo
			echo "  * Build for $target with the matching libplacebo copyright record."
			echo
			echo " -- $(dpkg-parsechangelog -S Maintainer)  $(dpkg-parsechangelog -S Date)"
			echo
			cat debian/changelog
		} > debian/changelog.new
		mv debian/changelog.new debian/changelog
	)
fi

(
	cd "$sourceDirectory"
	dpkg-buildpackage -us -uc -j"${BUILD_JOBS:-$(nproc)}"
)

outputDirectory="${OUTPUT_DIRECTORY:-$PWD/out/ci/debian}"
outputDirectory=$(realpath -m "$outputDirectory")
mkdir -p "$outputDirectory"
cd "$workDirectory"
package="opentvviewer_${version}_amd64.deb"
files=("$package" "opentvviewer_$version.dsc" "opentvviewer_$version.tar.xz")
test "$(dpkg-deb -f "$package" Version)" = "$version"
dpkg-deb -x "$package" extracted
docs=extracted/usr/share/doc/opentvviewer
for notice in copyright LICENSE THIRD_PARTY_NOTICES.md licenses/libplacebo/{copyright,LGPL-2.1.txt,libav.h,libav_internal.h}
do
	test -s "$docs/$notice" || test -s "$docs/$notice.gz"
done
cmp "$sourceDirectory/licenses/libplacebo/copyright" /usr/share/doc/libplacebo-dev/copyright
tar -tf "opentvviewer_$version.tar.xz" > source-files
if grep -Fq '/docs/screenshots/viewer.png' source-files
then
	echo "Broadcast screenshot found in Debian source archive" >&2
	exit 1
fi
for app in opentv-viewer opentv-inspector
do
	"extracted/usr/bin/$app" --log-categories >/dev/null
done
sha256sum "${files[@]}" > SHA256SUMS
cp "${files[@]}" SHA256SUMS "$outputDirectory/"
