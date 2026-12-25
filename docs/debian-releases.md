# Debian and Ubuntu releases

The [Debian and Ubuntu workflow](https://github.com/ClemensOSS/OpenTVViewer/actions/workflows/debian.yml)
runs for pull requests, pushes to `main`, version tags starting with `v` and
manual runs. It builds separate amd64 packages in Debian 13 (Trixie),
Debian unstable (Sid) and Ubuntu 26.04 LTS (Resolute) containers from the
same commit. The package build runs CTest, including the offscreen viewer test.
Tests that require a graphics device or an interactive display can skip.

Each successful build produces an `opentvviewer-<suite>-amd64` artifact for 14 days.
It contains the binary package, corresponding Debian source package
(`.dsc` and `.tar.xz`) and `SHA256SUMS`. To download the latest successful build
of a particular commit, choose its run in Actions or use its run ID.

```sh
gh run download RUN_ID -n opentvviewer-trixie-amd64 -D out/release
(cd out/release && sha256sum --check SHA256SUMS)
```

## Ubuntu 26.04 LTS

The experimental `opentvviewer-resolute-amd64` artifact uses the version suffix
`+resolute1` and the Ubuntu libplacebo copyright record. CI installs the
package with APT and checks a signed test repository. On a release tag, the
publisher adds successful Ubuntu builds to the separate `resolute` suite of
the ClemensOSS archive. The GitHub draft still contains Trixie packages.
A failed Ubuntu build leaves the other suites available for publication.

Ubuntu 24.04 LTS (Noble) ships libplacebo 6.338.2 and Qt 6.4.2.
The package requires libplacebo 7.349 or newer. Lowering that check alone
still leaves Qt changes in QML module imports, audio, logging and EPG time
handling. Keep the Resolute package on Ubuntu 26.04.

To build and test the committed HEAD on an amd64 Docker host, run the following
from the repository root in a regular Git clone. Only the output directory
needs write access. Adjust `BUILD_JOBS` to fit available memory.

```sh
output="$PWD/out/ci/ubuntu-$(git rev-parse --short HEAD)"
mkdir -p "$output"
docker run --rm -v "$PWD:/src:ro" -v "$output:/output" \
  -w /src -e DEBIAN_FRONTEND=noninteractive -e DEBIAN_SUITE=resolute \
  -e OUTPUT_DIRECTORY=/output -e BUILD_JOBS=4 ubuntu:26.04 bash -ec '
    apt-get update
    apt-get install -y --no-install-recommends build-essential git
    apt-get build-dep -y --no-install-recommends .
    apt-get install -y --no-install-recommends gstreamer1.0-tools gstreamer1.0-qt6
    bash packaging/debian/build.sh
    cd /output
    sha256sum --check SHA256SUMS
    apt-get install -y --no-install-recommends ./opentvviewer_*_amd64.deb
  '
```

The resulting packages and checksums are in `$output`. Use an Ubuntu
desktop with the target GPU and tuner to check live playback, hardware
decoding and DVB reception.

## Create a release

1. Set the same new version in `CMakeLists.txt` and `debian/changelog`. Use a
   new version for each changed package, since APT compares version numbers.
2. Check the Debian and Ubuntu builds of `main` and review the exact files to publish.
3. Tag the tested commit from an up-to-date checkout of `main`.

```sh
version=$(dpkg-parsechangelog -S Version)
git tag -a "v$version" -m "OpenTVViewer $version"
git push origin "refs/tags/v$version"
```

The version tag must match the changelog. A successful tag build creates a
**draft** GitHub release. The tag also publishes the tested binary and its
matching source to the public [ClemensOSS APT archive](https://github.com/ClemensOSS/apt).
**Pushing a version tag makes that source snapshot public even while the
GitHub release is a draft.** Review the source archive before tagging.
A push to main or a manual build only produces a temporary test artifact.

## Publishing to Trixie, Sid and Resolute

Trixie is the required build and supplies the draft release assets.
The Sid build appends `+sid1` to the Debian version and includes the Sid
libplacebo copyright record. If Sid fails during an unstable transition,
the workflow can still publish Trixie. Check the Sid job separately.
For a local Sid build, run `DEBIAN_SUITE=sid bash packaging/debian/build.sh`
inside a Sid environment. Use the same variable for the local APT test.

The publication job checks that the tag is on the history of `main` and
the build matches its checksums. Only tags matching `v*` can access the
`apt-release` environment. Its write-enabled SSH deploy key targets the
archive repository. Treat it as a credential with access to the whole
archive. The OpenPGP signing key stays out of the application workflow.

[The publisher](../packaging/debian/publish-apt.sh) adds files under
`pool/main/o/opentvviewer/` for Trixie, `pool/sid/main/o/opentvviewer/` for Sid
and `pool/resolute/main/o/opentvviewer/` for Ubuntu 26.04 LTS.
It refuses to replace existing files with
different contents. If another package lands first and the push fails,
rerun only the failed publication job with the same build artifact.
The archive workflow indexes and signs all packages and deploys GitHub
Pages. Check both workflows and confirm the candidate with
`apt-cache policy opentvviewer`. To correct a bad release, ship a higher
version and retain the earlier files for clients with cached metadata.

The [local APT test](../tests/DebianRepositoryTests.sh) uses a disposable
key and isolated APT state to exercise the single-package build before
publication. Run it with `bash tests/DebianRepositoryTests.sh out/ci/debian`.
