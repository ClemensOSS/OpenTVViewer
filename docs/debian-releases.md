# Debian releases

The [Debian workflow](https://github.com/ClemensOSS/OpenTVViewer/actions/workflows/debian.yml)
runs for pull requests, pushes to `main`, version tags starting with `v` and
manual runs. It builds separate amd64 packages in Debian 13 (Trixie) and
Debian unstable (Sid) containers from the same commit. The package build
runs CTest, including the offscreen viewer test.
Tests that require a graphics device or an interactive display can skip.

Each successful build produces an `opentvviewer-trixie-amd64` or
`opentvviewer-sid-amd64` artifact for 14 days. It contains the binary package,
corresponding Debian source package
(`.dsc` and `.tar.xz`) and `SHA256SUMS`. To download the latest successful build
of a particular commit, choose its run in Actions or use its run ID.

```sh
gh run download RUN_ID -n opentvviewer-trixie-amd64 -D out/release
(cd out/release && sha256sum --check SHA256SUMS)
```

## Create a release

1. Set the same new version in `CMakeLists.txt` and `debian/changelog`. Use a
   new version for each changed package, since APT compares version numbers.
2. Check the Debian build of `main` and review the exact files to publish.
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

## Publishing to Trixie and Sid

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
`pool/main/o/opentvviewer/` for Trixie and `pool/sid/main/o/opentvviewer/` for Sid.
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
