#!/usr/bin/env bash
set -euo pipefail

artifacts=$(realpath "${1:?Pass the directory of release assets}")
temporaryDirectory=$(mktemp -d)
trap 'rm -rf "$temporaryDirectory"' EXIT
export GNUPGHOME="$temporaryDirectory/gnupg"
mkdir -m 700 "$GNUPGHOME"
gpg --batch --pinentry-mode loopback --passphrase '' --quick-generate-key \
	'OpenTVViewer disposable test key' ed25519 sign 1d
fingerprint=$(gpg --batch --with-colons --list-keys | awk -F: '$1 == "fpr" {print $10}')
bash packaging/debian/prepare-apt.sh "$artifacts" "$temporaryDirectory/site" "$fingerprint"

# Use only the temporary repository and its embedded key. Leave system APT state alone.
cd "$temporaryDirectory"
mkdir -p lists/partial cache/archives/partial
sed "s|^URIs: .*|URIs: file:$PWD/site/|" site/clemensoss.sources > test.sources
touch status
options=(
	-o "Dir::State::status=$PWD/status"
	-o "Dir::Etc::sourcelist=$PWD/test.sources"
	-o Dir::Etc::sourceparts=-
	-o "Dir::State::lists=$PWD/lists"
	-o "Dir::Cache=$PWD/cache"
	-o Acquire::Languages=none
	-o APT::Update::Error-Mode=any
)
apt-get "${options[@]}" update
apt-cache "${options[@]}" policy opentvviewer | grep -F "${DEBIAN_SUITE:-trixie}/main"
apt-get "${options[@]}" download opentvviewer
apt-get "${options[@]}" source --download-only opentvviewer
sha256sum --check "$artifacts/SHA256SUMS"
