#!/usr/bin/env bash
set -euo pipefail

scripts="$PWD/packaging/debian"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/debian"
cp debian/changelog "$work/debian/"
cp CMakeLists.txt "$work/"
cd "$work"
git init -q -b main
git config user.name Tester
git config user.email test@example.org
git add .
git commit -qm initial
git tag v0.0.1
git commit -q --allow-empty -m changes
git update-ref refs/remotes/origin/main HEAD
version=$(dpkg-parsechangelog -S Version)
test "$(bash "$scripts/release-tag.sh")" = "v$version"
git tag "v$version" HEAD^
git tag v99.0.0-rc1
next="${version%.*}.$((${version##*.} + 1))"
test "$(bash "$scripts/release-tag.sh")" = "v$next"
git tag "v$next"
test "$(bash "$scripts/release-tag.sh")" = "v$next"
GITHUB_REF_NAME="v$next" bash "$scripts/release-tag.sh" --verify
if GITHUB_REF_NAME="v$version" bash "$scripts/release-tag.sh" --verify
then
	exit 1
fi

commitDate=$(git log -1 --format=%cD)
bash "$scripts/set-release-version.sh" "v$next" "$commitDate"
test "$(dpkg-parsechangelog -S Version)" = "$next"
test "$(dpkg-parsechangelog -S Timestamp)" = "$(git log -1 --format=%ct)"
grep -Fxq "project(OpenTVViewer VERSION $next LANGUAGES C CXX)" CMakeLists.txt
bash "$scripts/set-release-version.sh" "v$next" "$commitDate"
if bash "$scripts/set-release-version.sh" "v$version" "$commitDate"
then
	exit 1
fi

git update-ref refs/remotes/origin/main HEAD^
if bash "$scripts/release-tag.sh" 2>/dev/null
then
	exit 1
fi
