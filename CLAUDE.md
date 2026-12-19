# asdcplib

Fork `JaumeAP/asdcplib` of `cinecert/asdcplib`. This repository builds and publishes one prebuilt asdcplib for macOS arm64; every other repository uses that build.

## Other repositories: use the installed library, never rebuild it

- A repository that needs asdcplib links the installed release. It does not build asdcplib: no submodule, no vendored copy, no `add_subdirectory`, no `ExternalProject`/`FetchContent`, no Homebrew or other package of asdcplib, no build step that runs asdcplib's `configure`, `make` or CMake.
- Headers are in `/usr/local/include`, libraries in `/usr/local/lib`, tools (`asdcp-*`, `as-02-*`, ...) in `/usr/local/bin`. Link the dylibs: `-I/usr/local/include -L/usr/local/lib -las02 -lasdcp -lkumu` (only the libraries the code uses: `libkumu` alone, `libasdcp` with `libkumu`, `libas02` with both). Their install names are absolute (`/usr/local/lib/libasdcp-2.13.5.dylib`), so no rpath is needed. OpenSSL and Xerces-C are linked into them: the other repository needs neither.
- `libkumu` exports the symbols of the OpenSSL linked into it. A repository that also links its own OpenSSL must put its `libcrypto` before `-lkumu`/`-lasdcp` on the link line, or its OpenSSL calls bind to asdcplib's copy.
- A missing feature or a bug in asdcplib is fixed here, in a new release, never patched or rebuilt in the other repository.

## Prebuilt library

- Current release: tag `rel_2_13_5` on `main`, GitHub release `rel_2_13_5` of `JaumeAP/asdcplib`.
- `rel_2_13_5` is a fork build: upstream `cinecert:master` plus the changes listed under "Fork changes". An upstream 2.13.5 would be a different library. Built with OpenSSL 4.1.1 (`rel_2_13_4`: 3.6.5) and Xerces-C 3.3.0, both linked statically; the only external dependencies are libSystem, libc++ and the CoreFoundation and CoreServices frameworks.
- Archive: `asdcplib-2.13.5-macos-arm64.tar.gz`, checksum in `asdcplib-2.13.5-macos-arm64.tar.gz.sha256`. It holds `bin/`, `include/` (development headers included) and `lib/` (static `.a`, dylib and `.la`), to be extracted into `/usr/local`.
- Install: first `shasum -a 256 -c asdcplib-2.13.5-macos-arm64.tar.gz.sha256`; only if it passes, `tar -xzf asdcplib-2.13.5-macos-arm64.tar.gz -C /usr/local`. The dylib file and install names carry the version (`libasdcp-2.13.5.dylib`): after installing a new version, remove the previous `lib{kumu,asdcp,as02}-<old version>.dylib` from `/usr/local/lib` and relink the repositories that use them, or they keep loading the old one.

## Releasing a new version

Only from this repository. A new library version is a new tag and a new release; a published tag is never moved and a release is never rebuilt.

1. Update the dependencies in `~/.local` to their latest releases (check the download's checksum, scan it with cc-audit, log it in SETUP-LOG).
1. Bump `AC_INIT` in `configure.ac` and the release lines of this file.
1. Clean build with the options under "Build rules", `make check`, then `make install DESTDIR=<stage>`.
1. `tar -czf asdcplib-<version>-macos-arm64.tar.gz -C <stage>/usr/local bin include lib`, then its `.sha256` with `shasum -a 256`.
1. Check the staged build: `asdcp-info -V` prints the version, `otool -L` on the dylibs shows no OpenSSL or Xerces-C.
1. CI green on the branch, merge into `main`, tag `rel_<major>_<minor>_<patch>` on that commit, publish the GitHub release with both files, download the asset and check it with `shasum -a 256 -c`.

## Build rules (follow upstream)

- CMake (alternative, `README.cmake`): on macOS with the dependencies in `~/.local`, `cmake -DCMAKE_PREFIX_PATH=$HOME/.local -S . -B <build>`, then `cmake --build <build>` and `ctest`. Verified: default, `WITHOUT_SSL=ON` and `WITHOUT_XML=ON`. `src/CMakeLists.txt` adds `-framework CoreFoundation -framework CoreServices` to `libkumu` on Apple because static Xerces-C needs them. No `-D` flag for the library paths is needed.

- Upstream builds with autotools; CMake is the alternative (`README.md`, `README.cmake`). Its CI (`.gitlab-ci.yml`) runs `autoreconf -if`, then `./configure --enable-as-02 --enable-dev-headers --with-xerces`, then `make`, with the system compiler, on Ubuntu runners that already have OpenSSL and Xerces-C installed; it also passes `--prefix=/opt/cinecert CPPFLAGS=-I/opt/cinecert/include LDFLAGS=-L/opt/cinecert/lib`.

- This fork uses the same options. On macOS there is no system OpenSSL or Xerces-C, so both are linked statically, so the library works without them on the target machine. Xerces-C comes from `~/.local`; OpenSSL comes from the shared prefix `/Users/Claude/osx-environment/arm64/11.0` (OpenSSL 3.2.0, `libcrypto.a` and `libssl.a`, `minos 11.0`, the version DCP-O-Matic links):
  `autoreconf -if`, then `./configure --enable-as-02 --enable-dev-headers --with-xerces=$HOME/.local --with-openssl=/Users/Claude/osx-environment/arm64/11.0 CPPFLAGS=-I/Users/Claude/osx-environment/arm64/11.0/include LIBS="-framework CoreServices"`, then `make`, all with `MACOSX_DEPLOYMENT_TARGET` exported and set to the `minos` of the dependencies (`otool -l /Users/Claude/osx-environment/arm64/11.0/lib/libcrypto.a | grep minos`). The `CPPFLAGS` gives Boost headers (`boost/random.hpp`, used by `KM_prng.cpp`), which the prefix has and OpenSSL 3.3.2 does not. Without the deployment target libtool assumes macOS 10.0 and links with the deprecated `-bind_at_load`.

- Dependencies in `~/.local`, at their latest release when a version is built (the versions each release links are on its line above): Xerces-C (`libxerces-c.a`, built with `--disable-shared --enable-static --disable-network`, macOS Unicode transcoder). Xerces-C needs `-framework CoreServices`. Autotools (autoconf, automake, libtool) are also the latest, in `~/.local`. OpenSSL is not in `~/.local` for this fork: it comes from the shared prefix (see "This fork uses the same options").

- Dependency versions: nothing pins a version. `AX_LIB_OPENSSL([0.9.7])` is a minimum, `AX_LIB_XERCES` checks none, `src/KM_xml.cpp` still has `XERCES_VERSION_MAJOR < 3` branches, and the build uses whatever is in the given prefix. Verified on macOS arm64 (committed tree, autotools options above, `make check` passing every test (13 at the time), with the other dependency at the `~/.local` version): OpenSSL 1.0.2u, 1.1.1w and 3.0.22, and Xerces-C 3.1.4 and 3.2.5, all static. Also verified with `make check` passing 18 of 18 (committed `HEAD`, options above, Xerces-C from `~/.local`): OpenSSL 3.2.0 (the shared prefix, the one used by this fork's build) and OpenSSL 3.3.2 (built with `Configure darwin64-arm64-cc -mmacosx-version-min=11.0`, the version named in DCP-O-Matic's `batch1.sh`, which was never run, so no DCP-O-Matic prefix holds it). OpenSSL 1.0.2 is not used by DCP-O-Matic. 1.0.2u needs its `Configure` target patched from `-arch x86_64` to `-arch arm64` (it has no arm64 target); 0.9.7 was not built (no arm64 or modern-clang support). The tool minimums (autoconf 2.59, automake 1.9, CMake 3.5) were not run: only the `~/.local` autotools and the installed CMake were used.

- Compiler: Apple clang from Xcode (the `g++` driver), default flags (`-g -O2`), no extra standard or warning flags. Target: macOS arm64.

- Warnings: the build has none of its own. Two remain from GNU libtool itself (`ltmain.sh`), not from asdcplib: the `-single_module` probe during configure and `-dylib_file` when linking against a library of the build tree; `make install DESTDIR=...` also prints libtool's relinking notes. A new warning is fixed, not ignored.

- `make check` runs every test. `tt-xform`, whose `tt-xform.cpp` is not in the repository, is built only when that file exists (`HAVE_TT_XFORM` in `configure.ac`).

- Media test fixtures: CineCert's `DCPd1-M1` material is not distributed, so `tests/` holds small generated equivalents with the same names; `tests/make-fixtures.py` describes and regenerates them (Python and ffmpeg with libopenjpeg). The scripts compare the extracted files byte for byte with them; `fixture-mxf-test` wraps the WAV and MPEG-2 fixtures and checks the element keys, lengths and values against ST 379-1, ST 381-1 and ST 382.

- Version: `AC_INIT` in `configure.ac`; CMake reads it from there.

## Fork changes (not in upstream)

- AS_02 IAB `ReadFrame`: growing the frame buffer keeps the bytes already read; preamble or frame lengths that would wrap the `ui32_t` frame size return `RESULT_FORMAT`. Test: `as-02-iab-readframe-test`.
- Reader bounds: length fields read from a file stay inside the bytes read, and readers return an error instead of reading or writing out of bounds. Covered: encrypted essence, ACES headers and channel lists, WAV, RF64 and AIFF chunks, `ByteString::Append` and AS-02 index tables past 4 GB, the integrity pack, and JPEG 2000 sub-descriptor fields (`MD_to_JP2K_PDesc` rejects over-long `Ccap`, `J2KProfile`, `J2KCorrespondingProfile` and `QuantizationDefault`; `CodingStyleDefault` is cut to its first 42 bytes, so a legal 43-byte value loses its last byte; `QuantizationDefault` is limited to `MaxDefaults` bytes). Decrypting without the HMAC test does not need the integrity pack, as upstream. Written files are unchanged. Byte counts and cases: header of `reader-bounds-test`.
- AES through EVP and SHA-1 (HMAC, FIPS 186-2 generator) through Kumu's `KM_sha1.cpp`, instead of the OpenSSL APIs deprecated in 3.0. Same ciphertext and HMAC values as before; test: `aes-hmac-test` (NIST SP 800-38A vectors, MIC keys and HMACs computed outside asdcplib).
- Every `switch` on an enum has a `default`: an unknown WAV split type (`WavFileWriter.h`) or `kmfilegen` mode returns `RESULT_PARAM`; the JPEG XS marker and `KM_xml` switches ignore other values. The ACES parsers reset `m_PDesc` by value-initialization instead of `memset`, which overwrote its vectors.
- `asdcp-info -c` on PCM no longer passes a null `FILE*` to `fprintf`.
- Check programs that call Kumu are linked against `libkumu` (GNU ld needs it), and `tt-xform` is built only when its source exists; `make check` builds again.
- Essence parsers: the MPEG-2 parser initialises its frame counter and end-of-file flag and resets at the end of `OpenRead` (`ReadFrame` straight after `OpenRead` read them uninitialised), and its `Reset` drops the bytes read ahead; the WAV parser's `Reset` clears the end-of-file flag, so a second pass works. Test: `fixture-mxf-test`.
- `wav-tst.sh` and `wav-crypt-tst.sh` extract to `extract.wav`, `plaintext.wav` and `plaintext_2398.wav`: `asdcp-test -x` without a split writes one file with exactly the name given (`WavFileWriter.h`), not the `_1.wav` the scripts expected. The stereo JPEG 2000 scripts compare the left and right files they extract (they compared the mono test's leftovers), and their logs depend on the mono ones in `src/Makefile.am`, because both write the same output files: `make -j check` is safe. The crypto scripts now fail when the extraction with the wrong key (`CRYPT_KEY_B`) succeeds; before, its result was never checked.
- WAV reader: the `data` length is the chunk size field (it added the pad byte of an odd size), and a pad byte after an odd chunk is skipped. `CalcSampleSize` rounds the bits up to whole bytes (20-bit audio is 3 bytes). The `DCAudioChannel_Rtrs` entry in `MDD.cpp` carries its own name instead of `Ltrs`. Test: `wav-header-test`. Written files are unchanged: wrapping the fixtures with untouched upstream (`678127d`) and with this fork differs only in the version string (`2.13.3` to `2.13.5`) outside the random UUIDs, dates and IVs.
- BER lengths stay as in CineCert's `asdcplib`: `read_BER` and the essence element reader reject short-form lengths and BER below 4 bytes for essence (ST 382, 381-1 and 422 require 4-byte long form for essence; the DCI Compliance Test Plan uses `asdcp-test` and `klvwalk` as reference tools), so this fork does not validate more leniently than CineCert. The MCA string parser rejects a soundfield label as the last channel of a group and a group that is not closed. AIFF input is byte-swapped to little-endian and gets BlockAlign = channels x whole bytes. `MaxGOP` and `BPictureCount` of the MPEG-2 descriptor are Uint16 (this changes the layout of `MPEG2VideoDescriptor` in the public headers). MPEG-2 index offsets are left as CineCert writes them: clipping them with flag bit 3 would make CineCert's `FrameType()` and index dump, which test `Flags & 0x0f`, report P and B frames as I. Tests: `mca-config-test`, `aiff-parser-test`, `mpeg2-descriptor-test`. The fixture wrap output still differs from upstream only in the version string.
- Unaligned reads: integers read from byte buffers go through `Kumu::cp2i` / `Kumu::i2p` (memcpy) instead of `*(ui32_t*)p` casts (ACES, JPEG 2000 and JPEG XS markers, WAV, PRNG counter, SHA-1 block, UTF-16 strings). `make check` passes clean under ASan and UBSan (`-fsanitize=address,undefined`). `aes-hmac-test` also checks the FIPS 197 Appendix B block. Written files are unchanged (same byte comparison as above).
- Autotools: `LT_INIT`, vendored `m4/ax_pthread.m4` (autoconf-archive), `m4/ax_lib_openssl.m4` reads the OpenSSL 3+ version correctly and adds `lib64` only when it exists.

## CI

- `.github/workflows/ci.yml`, on Ubuntu only, with the system OpenSSL and Xerces-C, not with the macOS options above. It runs on pushes and pull requests to `main` and by hand (`gh workflow run ci.yml --ref <branch>`). Its `make check` step runs every test, the media tests included. The `.gitlab-ci.yml` runners are CineCert's and never run here.
