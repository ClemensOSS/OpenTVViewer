# Debian and Ubuntu releases

The [Debian and Ubuntu workflow](https://github.com/ClemensOSS/OpenTVViewer/actions/workflows/debian.yml)
runs for pull requests, pushes to `main`, manual builds and releases. It builds separate amd64 packages in Debian 13 (Trixie),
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
the ClemensOSS archive. The GitHub release contains the Trixie packages.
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

In **Actions → [Release](https://github.com/ClemensOSS/OpenTVViewer/actions/workflows/release.yml) → Run workflow**,
leave `main` selected and click **Run workflow**. The CLI equivalent is
`gh workflow run release.yml --ref main`.

The workflow tags the selected tip of `main` and starts **Debian and Ubuntu**
on that tag. Follow this second run for build and publication status.
Once Trixie passes, GitHub publishes the release with generated notes and
marks it Latest. The APT job then publishes to the
[ClemensOSS archive](https://github.com/ClemensOSS/apt). Review the changes
before starting Release. There is no draft review step.

The default version is the next patch after the highest `vX.Y.Z` tag.
For a larger jump, merge a higher matching version in `CMakeLists.txt` and
`debian/changelog` first. Automatic bumps update those files in the exported
package source only. The tag points directly to the original commit, so
GitHub's automatic source archives retain the committed version. Use the
attached Debian source for the versioned build.

If dispatch fails after tagging, running Release again on the same commit
reuses the tag. For failures in **Debian and Ubuntu**, rerun failed jobs
there. A tag push alone does not start publication.

## Publishing to Trixie, Sid and Resolute

Trixie is the required build and supplies the GitHub release assets.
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
