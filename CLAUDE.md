# asdcplib

## Prebuilt library

- The library is built once, from tag `rel_2_13_4` on `main`, and published as the GitHub release `rel_2_13_4` of `JaumeAP/asdcplib`.
- `rel_2_13_4` is a fork build: upstream `cinecert:master` plus the AS_02 IAB ReadFrame fixes (buffer growth keeps the bytes read; out-of-range lengths return RESULT_FORMAT). An upstream 2.13.4 would be a different library.
- Archive: `asdcplib-2.13.4-macos-arm64.tar.gz`, checksum in `asdcplib-2.13.4-macos-arm64.tar.gz.sha256`.
- Install: first `shasum -a 256 -c asdcplib-2.13.4-macos-arm64.tar.gz.sha256`; only if it passes, `tar -xzf asdcplib-2.13.4-macos-arm64.tar.gz -C /usr/local`.
- Other repositories use this installed build. They do not recompile asdcplib. Headers are in `/usr/local/include`, libraries in `/usr/local/lib`, tools in `/usr/local/bin`.
- Do not rebuild or re-release the library from another repository. A new library version is a new tag and a new release.

## Build rules (follow upstream)

- Upstream builds with autotools; CMake is the alternative (`README.md`, `README.cmake`). Its CI (`.gitlab-ci.yml`) runs `autoreconf -if`, then `./configure --enable-as-02 --enable-dev-headers --with-xerces`, then `make`, with the system compiler, on Ubuntu runners that already have OpenSSL and Xerces-C installed; it also passes `--prefix=/opt/cinecert CPPFLAGS=-I/opt/cinecert/include LDFLAGS=-L/opt/cinecert/lib`.
- This fork uses the same options. On macOS there is no system OpenSSL or Xerces-C, so both come from `~/.local` and are linked statically, so the library works without them on the target machine:
  `autoreconf -if`, then `./configure --enable-as-02 --enable-dev-headers --with-xerces=$HOME/.local --with-openssl=$HOME/.local LIBS="-framework CoreServices"`, then `make`.
- Dependencies in `~/.local`: OpenSSL 3.6.5 (`libcrypto.a`, `libssl.a`) and Xerces-C 3.3.0 (`libxerces-c.a`, built with `--disable-shared --enable-static --disable-network`, macOS Unicode transcoder). Xerces-C needs `-framework CoreServices`.
- Compiler: Apple clang from Xcode (the `g++` driver), default flags (`-g -O2`), no extra standard or warning flags. Target: macOS arm64.
- `make check`: with `--enable-dev-headers` it also wants `tt-xform`, whose `tt-xform.cpp` is not in the repository (upstream does not run `make check` in CI). Run the tests with `make -C src check check_PROGRAMS="asdcp-mem-test path-test asdcp-version fips-186-rng-test as-02-iab-readframe-test"`: the `check_PROGRAMS` of `src/Makefile.am` without `tt-xform`, so keep the two in step. The eight media tests fail until the `DCPd1-M1` files exist in `tests/`.
- CI on the fork: `.github/workflows/ci.yml`, on Ubuntu only, with the system OpenSSL and Xerces-C, not with the macOS options above. Its `make check` step repeats the `check_PROGRAMS` override above and also overrides `TEST_SHELL_FILES_BASE` and `TEST_SHELL_FILES_OPENSSL`, so it runs only the tests that need no media. The `.gitlab-ci.yml` runners are CineCert's and never run here.
- Version: `AC_INIT` in `configure.ac`; CMake reads it from there.
