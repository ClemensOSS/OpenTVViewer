#!/usr/bin/env bash
set -euo pipefail

tag=${1:?Pass a version tag}
[[ $tag =~ ^v[0-9]+[.][0-9]+[.][0-9]+$ ]]
version=${tag#v}
previous=$(dpkg-parsechangelog -S Version)
grep -Fxq "project(OpenTVViewer VERSION $previous LANGUAGES C CXX)" CMakeLists.txt
if [[ $version == "$previous" ]]
then
	exit 0
fi
dpkg --compare-versions "$version" gt "$previous"

sed -i "s/^project(OpenTVViewer VERSION [0-9.]* /project(OpenTVViewer VERSION $version /" CMakeLists.txt
{
	echo "opentvviewer ($version) trixie; urgency=medium"
	echo
	echo "  * Release OpenTVViewer $version from upstream tag $tag."
	echo
	echo " -- $(dpkg-parsechangelog -S Maintainer)  ${2:?Pass the commit date}"
	echo
	cat debian/changelog
} > debian/changelog.new
mv debian/changelog.new debian/changelog
