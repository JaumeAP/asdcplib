# asdcplib

Fork `JaumeAP/asdcplib` of `cinecert/asdcplib`. This repository builds and publishes one prebuilt asdcplib for macOS arm64; every other repository uses that build.

## Other repositories: use the installed library, never rebuild it

- A repository that needs asdcplib links the installed release. It does not build asdcplib: no submodule, no vendored copy, no `add_subdirectory`, no `ExternalProject`/`FetchContent`, no Homebrew or other package of asdcplib, no build step that runs asdcplib's `configure`, `make` or CMake.
- Headers are in `/usr/local/include`, libraries in `/usr/local/lib`, tools (`asdcp-*`, `as-02-*`, ...) in `/usr/local/bin`. Link the dylibs: `-I/usr/local/include -L/usr/local/lib -las02 -lasdcp -lkumu` (only the libraries the code uses: `libkumu` alone, `libasdcp` with `libkumu`, `libas02` with both). Their install names are absolute (`/usr/local/lib/libasdcp-2.13.5.dylib`), so no rpath is needed. OpenSSL and Xerces-C are linked into them: the other repository needs neither.
- `libkumu` exports the symbols of the OpenSSL linked into it. A repository that also links its own OpenSSL must put its `libcrypto` before `-lkumu`/`-lasdcp` on the link line, or its OpenSSL calls bind to asdcplib's copy.
- What does not follow this today: the superbuilds of Cinema-MXF, cinema-link and DTS build this repository's CMake at a pinned commit, on Linux too, where there is no release.
- A missing feature or a bug in asdcplib is fixed here, in a new release, never patched or rebuilt in the other repository.

## Prebuilt library

- Current release: tag `rel_2_13_5` on `main`, GitHub release `rel_2_13_5` of `JaumeAP/asdcplib`. The next release is built against OpenSSL 3.5.10 (a supported LTS line; 3.2.0 is end of life) instead of 4.1.1, and against Xerces-C 3.3.0 rebuilt for macOS 11.0 (see "This fork uses the same options"). Both change the dependencies of the published library: state it in the release notes.
- `rel_2_13_5` is a fork build: upstream `cinecert:master` plus the changes listed under "Fork changes". An upstream 2.13.5 would be a different library. Built with OpenSSL 4.1.1 and Xerces-C 3.3.0 (`rel_2_13_4`: OpenSSL 3.6.5), both linked statically; the only external dependencies are libSystem, libc++ and the CoreFoundation and CoreServices frameworks.
- Archive: `asdcplib-2.13.5-macos-arm64.tar.gz`, checksum in `asdcplib-2.13.5-macos-arm64.tar.gz.sha256`. It holds `bin/`, `include/` (development headers included) and `lib/` (static `.a`, dylib and `.la`), to be extracted into `/usr/local`.
- Install: first `shasum -a 256 -c asdcplib-2.13.5-macos-arm64.tar.gz.sha256`; only if it passes, `tar -xzf asdcplib-2.13.5-macos-arm64.tar.gz -C /usr/local`. The dylib file and install names carry the version (`libasdcp-2.13.5.dylib`): after installing a new version, remove the previous `lib{kumu,asdcp,as02}-<old version>.dylib` from `/usr/local/lib` and relink the repositories that use them, or they keep loading the old one.

## Releasing a new version

Only from this repository. A new library version is a new tag and a new release; a published tag is never moved and a release is never rebuilt.

1. Update the dependencies to their latest releases: OpenSSL (`/Users/Claude/trabajos/openssl-<version>/install`, built outside the repo with `MACOSX_DEPLOYMENT_TARGET=11.0`) and Xerces-C (`/Users/Claude/trabajos/xerces-<version>-11.0`), and autotools in `~/.local`. Check each download's checksum, scan it with cc-audit, and log it in that folder's SETUP-LOG.md.
1. Bump `AC_INIT` in `configure.ac` and the release lines of this file.
1. Clean build with the options under "Build rules", `make check`, then `make install DESTDIR=<stage>`.
1. `tar -czf asdcplib-<version>-macos-arm64.tar.gz -C <stage>/usr/local bin include lib`, then its `.sha256` with `shasum -a 256`.
1. Check the staged build: `asdcp-info -V` prints the version, `otool -L` on the dylibs shows no OpenSSL or Xerces-C.
1. CI green on the branch, merge into `main`, tag `rel_<major>_<minor>_<patch>` on that commit, publish the GitHub release with both files, download the asset and check it with `shasum -a 256 -c`.

## Build rules (follow upstream)

- CMake (alternative, `README.cmake`): on macOS with the dependencies in `~/.local`, `cmake -DCMAKE_PREFIX_PATH=$HOME/.local -S . -B <build>`, then `cmake --build <build>` and `ctest`. Verified: default, `WITHOUT_SSL=ON` and `WITHOUT_XML=ON`. `src/CMakeLists.txt` adds `-framework CoreFoundation -framework CoreServices` to `libkumu` on Apple because static Xerces-C needs them. No `-D` flag for the library paths is needed.

- Upstream builds with autotools; CMake is the alternative (`README.md`, `README.cmake`). Its CI (`.gitlab-ci.yml`) runs `autoreconf -if`, then `./configure --enable-as-02 --enable-dev-headers --with-xerces`, then `make`, with the system compiler, on Ubuntu runners that already have OpenSSL and Xerces-C installed; it also passes `--prefix=/opt/cinecert CPPFLAGS=-I/opt/cinecert/include LDFLAGS=-L/opt/cinecert/lib`.

- This fork uses the same options. On macOS there is no system OpenSSL or Xerces-C, so both are linked statically, so the library works without them on the target machine. OpenSSL 3.5.10 comes from `/Users/Claude/trabajos/openssl-3.5.10/install` and Xerces-C 3.3.0 from `/Users/Claude/trabajos/xerces-3.3.0-11.0/install`, both built with `MACOSX_DEPLOYMENT_TARGET=11.0` (`minos 11.0`, checked with `otool -l <lib>.a | grep minos`):
  `autoreconf -if`, then `./configure --enable-as-02 --enable-dev-headers --with-xerces=/Users/Claude/trabajos/xerces-3.3.0-11.0/install --with-openssl=/Users/Claude/trabajos/openssl-3.5.10/install CPPFLAGS=-I/Users/Claude/osx-environment/arm64/11.0/include LIBS="-framework CoreServices"`, then `make`, all with `MACOSX_DEPLOYMENT_TARGET=11.0` exported. Before `make`, delete `libcrypto.dylib`, `libcrypto.3.dylib`, `libssl.dylib` and `libssl.3.dylib` from the OpenSSL install's `lib/` (keep the `.a` files; this affects every consumer of that prefix, so build from a copy if others link it dynamically): with the dylibs present, libtool links them and the library loads that OpenSSL at run time. After `make`, `otool -L` on `src/.libs/libkumu-*.dylib` and `libasdcp-*.dylib` must show no OpenSSL or Xerces-C; this was checked for OpenSSL 3.5.10 (`make check` 18 of 18 after the deletion). The `~/.local/lib/libxerces-c.a` is `minos 27.2` and is not used by this fork. The `CPPFLAGS` gives the Boost headers (`boost/random.hpp`, used by `KM_prng.cpp`), which are in `/Users/Claude/osx-environment/arm64/11.0/include` and not in the OpenSSL install. Without the deployment target libtool assumes macOS 10.0 and links with the deprecated `-bind_at_load`. The build log must show no "built for newer 'macOS' version" warning.

- Dependencies, at their latest release when a version is built (the versions each release links are on its line above): OpenSSL (static `libcrypto.a`, `libssl.a`) and Xerces-C (`libxerces-c.a`, built with `MACOSX_DEPLOYMENT_TARGET=11.0`, `--disable-shared --enable-static --disable-network --enable-transcoder-macosunicodeconverter LDFLAGS="-framework CoreServices"`) live in `/Users/Claude/trabajos/` (see "This fork uses the same options"). Autotools (autoconf, automake, libtool) are the latest, in `~/.local`.

- Dependency versions: nothing pins a version. `docs/dependency-versions.md` has the ones that were verified.

- Compiler: Apple clang from Xcode (the `g++` driver), default flags (`-g -O2`), no extra standard or warning flags. Target: macOS arm64.

- Warnings: the build has none of its own. Two remain from GNU libtool itself (`ltmain.sh`), not from asdcplib: the `-single_module` probe during configure and `-dylib_file` when linking against a library of the build tree; `make install DESTDIR=...` also prints libtool's relinking notes. A new warning is fixed, not ignored.

- `make check` runs every test. `tt-xform`, whose `tt-xform.cpp` is not in the repository, is built only when that file exists (`HAVE_TT_XFORM` in `configure.ac`).

- Media test fixtures: CineCert's `DCPd1-M1` material is not distributed, so `tests/` holds small generated equivalents with the same names; `tests/make-fixtures.py` describes and regenerates them (Python and ffmpeg with libopenjpeg). The scripts compare the extracted files byte for byte with them; `fixture-mxf-test` wraps the WAV and MPEG-2 fixtures and checks the element keys, lengths and values against ST 379-1, ST 381-1 and ST 382.

- Version: `AC_INIT` in `configure.ac`; CMake reads it from there.

## Fork changes

`docs/fork-changes.md` lists every change over upstream with its test: read it before changing a reader or a parser, and add the new change there. Two things to keep in mind:

- So far the files written from valid input are those of upstream byte for byte, except the version string and the random UUIDs, dates and IVs. Wrap the `tests/` fixtures before and after a change and compare.
- `read_BER` and the essence element reader reject short-form BER lengths, and essence BER below 4 bytes, on purpose: CineCert's tools are the reference, and this fork does not validate more leniently than they do.

## CI

- `.github/workflows/ci.yml`, on Ubuntu only, with the system OpenSSL and Xerces-C, not with the macOS options above. It runs on pushes and pull requests to `main` and by hand (`gh workflow run ci.yml --ref <branch>`). Its `make check` step runs every test, the media tests included. The `.gitlab-ci.yml` runners are CineCert's and never run here.
