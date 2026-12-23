#!/usr/bin/env bash
set -euo pipefail

artifacts=$(realpath "${1:?Pass the tested release directory}")
version=$(dpkg-deb -f "$artifacts"/opentvviewer_*_amd64.deb Version)
test "${GITHUB_REF_NAME:?}" = "v$version"
files=("opentvviewer_${version}_amd64.deb" "opentvviewer_$version.dsc" "opentvviewer_$version.tar.xz")
(cd "$artifacts" && sha256sum "${files[@]}") | cmp - "$artifacts/SHA256SUMS"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
umask 077
printf '%s\n' "${APT_DEPLOY_KEY:?}" > "$work/deploy"
unset APT_DEPLOY_KEY
# Pin GitHub's Ed25519 host key. The archive signs the index separately.
echo 'github.com ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl' > "$work/hosts"
export GIT_SSH_COMMAND="ssh -o BatchMode=yes -o IdentitiesOnly=yes -o StrictHostKeyChecking=yes -o UserKnownHostsFile=$work/hosts -i $work/deploy"
git clone --depth 1 --branch main git@github.com:ClemensOSS/apt.git "$work/pages"
cd "$work/pages"
pool=pool/main/o/opentvviewer
mkdir -p "$pool"
for file in "${files[@]}"
do
	if [[ -e "$pool/$file" ]]
	then
		cmp "$artifacts/$file" "$pool/$file"
	else
		cp "$artifacts/$file" "$pool/"
	fi
done
git add -- "$pool"
if ! git diff --cached --quiet
then
	git -c user.name=ClemensOSS -c user.email=opentvviewer@protonmail.com commit \
		-m "Publish OpenTVViewer $version for Debian 13 amd64"
	git push origin HEAD:main
fi
