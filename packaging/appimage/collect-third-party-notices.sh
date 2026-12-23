#!/usr/bin/env bash
set -euo pipefail

appDirectory=${1:?Usage: collect-third-party-notices.sh APPDIR [SOURCE-MANIFEST]}
appDirectory=$(realpath -e "$appDirectory")
sourceManifest=${2:-}
noticeDirectory="$appDirectory/usr/share/doc/opentvviewer"
packageNoticeDirectory="$noticeDirectory/third-party-packages"
manifest="$noticeDirectory/ThirdPartyPackages.txt"

if ! command -v dpkg-query >/dev/null 2>&1
then
	printf '%s\n' \
		"Cannot generate complete third-party notices: dpkg-query is unavailable." \
		>&2
	exit 1
fi

mkdir -p "$packageNoticeDirectory"

declare -A packageOwners=()
if [[ -n "$sourceManifest" && ! -r "$sourceManifest" ]]
then
	echo "Cannot read source manifest: $sourceManifest" >&2
	exit 1
fi

# linuxdeploy flattens multiarch library paths and can patch RPATHs.
# Match the original ELF build ID instead of guessing from the filename.
buildId()
{
	LC_ALL=C readelf -n "$1" 2>/dev/null | awk '/Build ID:/ {print $3; exit}'
}

# Index installed paths once. Repeating dpkg-query -S for every Qt file
# would scan the entire package database hundreds of times.
declare -A sourceOwners=() candidates=()
while IFS=$'\t' read -r owner path
do
	sourceOwners["$path"]=$owner
	name=${path##*/}
	candidates["$name"]+="$path"$'\n'
done < <(
	dpkg-query -W -f='${binary:Package}\n${db-fsys:Files}\n' |
		awk 'NR == FNR {wanted[$0]=1; next}
			/^[^ ]/ {owner=$0}
			/^ \// {
				name=$0
				sub(/^.*\//, "", name)
				if (name in wanted) print owner "\t" substr($0, 2)
			}' <(find "$appDirectory" -type f -printf '%f\n') -
)

qmlDirectory=$("${QMAKE:-qmake6}" -query QT_INSTALL_QML)
translationDirectory=$("${QMAKE:-qmake6}" -query QT_INSTALL_TRANSLATIONS)
while IFS= read -r bundledFile
do
	[[ -n "$bundledFile" ]] || continue
	sourcePath=${bundledFile#"$appDirectory"}
	if [[ "$bundledFile" == "$appDirectory"/* ]]
	then
		case "$sourcePath" in
			/usr/bin/opentv-viewer|/usr/bin/opentv-inspector|/usr/share/doc/opentvviewer/*|/usr/share/doc/*/copyright) continue ;;
		esac
		id=$(buildId "$bundledFile" || true)
		if [[ -n "$id" ]]
		then
			sourcePath=""
			while IFS= read -r candidate
			do
				if [[ -f "$candidate" && "$(buildId "$candidate" || true)" == "$id" ]]
				then
					sourcePath=$candidate
					break
				fi
			done <<< "${candidates[${bundledFile##*/}]:-}"
		elif [[ "$bundledFile" == *.so || "$bundledFile" == *.so.* ]] ||
			LC_ALL=C readelf -h "$bundledFile" >/dev/null 2>&1
		then
			echo "Missing build ID for bundled ELF file: $bundledFile" >&2
			exit 1
		else
			case "$sourcePath" in
				/usr/qml/*) sourcePath="$qmlDirectory/${sourcePath#/usr/qml/}" ;;
				/usr/translations/*) sourcePath="$translationDirectory/${sourcePath#/usr/translations/}" ;;
				*) [[ -f "$sourcePath" ]] || continue ;;
			esac
		fi
	fi

	if [[ -z "$sourcePath" || -z "${sourceOwners[$sourcePath]:-}" ]]
	then
		echo "Cannot identify Debian package for $bundledFile" >&2
		exit 1
	fi
	packageOwner=${sourceOwners[$sourcePath]}
	[[ ${packageOwner%%:*} == opentvviewer ]] || packageOwners["$packageOwner"]=1
done < <(
	find "$appDirectory" -type f -print
	if [[ -n "$sourceManifest" ]]
	then
		cat -- "$sourceManifest"
	fi
)

if (( ${#packageOwners[@]} == 0 ))
then
	echo "No bundled Debian packages identified" >&2
	exit 1
fi

{
	printf '%s\n' "Third-party packages bundled in this AppImage"
	printf '%s\n' "Generated from the build system's package database."
	printf '%s\n\n' "Binary package, version, source package, source version, copyright record"
	for packageOwner in $(printf '%s\n' "${!packageOwners[@]}" | LC_ALL=C sort)
	do
		packageName=${packageOwner%%:*}
		packageVersion=$(dpkg-query -W -f='${Version}\t${source:Package}\t${source:Version}' "$packageOwner")
		copyrightFile="/usr/share/doc/$packageName/copyright"
		if [[ ! -f "$copyrightFile" ]]
		then
			echo "Missing copyright record for $packageOwner" >&2
			exit 1
		fi
		packageDirectory="$packageNoticeDirectory/$packageName"
		mkdir -p "$packageDirectory"
		cp -- "$copyrightFile" "$packageDirectory/copyright"
		printf '%s\t%s\t%s\n' \
			"$packageOwner" \
			"$packageVersion" \
			"third-party-packages/$packageName/copyright"
	done
} > "$manifest"

cp -a -- /usr/share/common-licenses "$packageNoticeDirectory/"
