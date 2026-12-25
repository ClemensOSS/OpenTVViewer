#!/usr/bin/env bash
set -euo pipefail

# Isolated single-package rehearsal only. ClemensOSS/apt indexes the full public pool.

artifacts=$(realpath "${1:?Pass the directory of release assets}")
destination=${2:?Pass a new directory for the Pages site}
fingerprint=${3:?Pass the full fingerprint of the archive signing key}
if [[ ! $fingerprint =~ ^[[:xdigit:]]{40}$ ]]
then
	echo "Expected the full OpenPGP fingerprint" >&2
	exit 1
fi

shopt -s nullglob
packages=("$artifacts"/opentvviewer_*_amd64.deb)
if (( ${#packages[@]} != 1 ))
then
	echo "Expected one OpenTVViewer amd64 package" >&2
	exit 1
fi
package=${packages[0]}
version=$(dpkg-deb -f "$package" Version)
test "$(dpkg-deb -f "$package" Package)" = opentvviewer
test "$(dpkg-deb -f "$package" Architecture)" = amd64

mkdir "$destination"
cd "$destination"
touch .nojekyll
name=${DEBIAN_SUITE:-trixie}
case "$name" in
	trixie) pool=pool/main/o/opentvviewer ;;
	sid|resolute) pool="pool/$name/main/o/opentvviewer" ;;
	*) exit 1 ;;
esac
suite=dists/$name
binary="$suite/main/binary-amd64"
source="$suite/main/source"
mkdir -p "$pool" "$binary" "$source"
files=("opentvviewer_${version}_amd64.deb" "opentvviewer_$version.dsc" "opentvviewer_$version.tar.xz")
for file in "${files[@]}"
do
	cp "$artifacts/$file" "$pool/"
done
(cd "$pool" && sha256sum "${files[@]}") | cmp - "$artifacts/SHA256SUMS"

apt-ftparchive packages pool > "$binary/Packages"
apt-ftparchive sources pool > "$source/Sources"
gzip -n -9 -c "$binary/Packages" > "$binary/Packages.gz"
gzip -n -9 -c "$source/Sources" > "$source/Sources.gz"
apt-ftparchive \
	-o APT::FTPArchive::Release::Origin=ClemensOSS \
	-o APT::FTPArchive::Release::Label=ClemensOSS \
	-o APT::FTPArchive::Release::Suite="$name" \
	-o APT::FTPArchive::Release::Codename="$name" \
	-o APT::FTPArchive::Release::Architectures=amd64 \
	-o APT::FTPArchive::Release::Components=main \
	release "$suite" > Release
mv Release "$suite/"
gpg --local-user "$fingerprint" --clearsign --output "$suite/InRelease" "$suite/Release"
gpg --local-user "$fingerprint" --armor --detach-sign --output "$suite/Release.gpg" "$suite/Release"
gpg --export-options export-minimal --armor --export "$fingerprint" > clemensoss.asc
test -s clemensoss.asc

cat > clemensoss.sources <<SOURCES
Types: deb deb-src
URIs: https://clemensoss.github.io/apt/
Suites: $name
Components: main
Architectures: amd64
Signed-By:
SOURCES
sed -e 's/^$/./' -e 's/^/  /' clemensoss.asc >> clemensoss.sources
