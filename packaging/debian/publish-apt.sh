#!/usr/bin/env bash
set -euo pipefail

artifacts=$(realpath "${1:?Pass the tested release directory}")
version=${GITHUB_REF_NAME:?}
[[ "$version" =~ ^v[0-9]+([.][0-9]+)+$ ]] || exit 1
version=${version#v}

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
stagePackage()
{
	local directory=$1 pool=$2 packageVersion=$3 file
	local files=("opentvviewer_${packageVersion}_amd64.deb" "opentvviewer_$packageVersion.dsc" "opentvviewer_$packageVersion.tar.xz")
	(cd "$directory" && sha256sum "${files[@]}") | cmp - "$directory/SHA256SUMS"
	test "$(dpkg-deb -f "$directory/${files[0]}" Version)" = "$packageVersion"
	mkdir -p "$pool"
	for file in "${files[@]}"
	do
		if [[ -e "$pool/$file" ]]
		then
			cmp "$directory/$file" "$pool/$file"
		else
			cp "$directory/$file" "$pool/"
		fi
	done
	git add -- "$pool"
}

stagePackage "$artifacts/opentvviewer-trixie-amd64" pool/main/o/opentvviewer "$version"
for suite in sid resolute
do
	directory="$artifacts/opentvviewer-$suite-amd64"
	if [[ -d "$directory" ]]
	then
		stagePackage "$directory" "pool/$suite/main/o/opentvviewer" "$version+${suite}1"
	else
		echo "::warning::No tested $suite build. Skipping that suite."
	fi
done
if ! git diff --cached --quiet
then
	git -c user.name=ClemensOSS -c user.email=opentvviewer@protonmail.com commit \
		-m "Publish OpenTVViewer $version for amd64"
	git push origin HEAD:main
fi
