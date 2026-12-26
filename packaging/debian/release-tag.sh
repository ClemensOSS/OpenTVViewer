#!/usr/bin/env bash
set -euo pipefail

latest=$(git tag --sort=-version:refname | awk '/^v[0-9]+[.][0-9]+[.][0-9]+$/ && !found { print; found=1 }')
if [[ ${1:-} == --verify ]]
then
	git merge-base --is-ancestor HEAD origin/main
	test "${GITHUB_REF_NAME:?}" = "$latest"
	exit
fi

if [[ $(git rev-parse HEAD) != "$(git rev-parse origin/main)" ]]
then
	echo "main has advanced. Start a new release from main." >&2
	exit 1
fi

version=$(dpkg-parsechangelog -S Version)
[[ $version =~ ^[0-9]+[.][0-9]+[.][0-9]+$ ]]
grep -Fxq "project(OpenTVViewer VERSION $version LANGUAGES C CXX)" CMakeLists.txt

if [[ -n $latest ]]
then
	if [[ $(git rev-parse "$latest^{commit}") == "$(git rev-parse HEAD)" ]]
	then
		# Allow retrying a dispatch that failed after the push.
		echo "$latest"
		exit 0
	fi
	if dpkg --compare-versions "$version" le "${latest#v}"
	then
		latest=${latest#v}
		version="${latest%.*}.$((10#${latest##*.} + 1))"
	fi
fi
echo "v$version"
