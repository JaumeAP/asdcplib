# asdcplib

## Prebuilt library

- The library is built once, from tag `rel_2_13_3` (commit `e30fdfc`), and published as the GitHub release `rel_2_13_3` of `JaumeAP/asdcplib`.
- Archive: `asdcplib-2.13.3-macos-arm64.tar.gz`, checksum in `asdcplib-2.13.3-macos-arm64.tar.gz.sha256`.
- Install: `tar -xzf asdcplib-2.13.3-macos-arm64.tar.gz -C /usr/local`, then check with `shasum -a 256 -c asdcplib-2.13.3-macos-arm64.tar.gz.sha256`.
- Other repositories use this installed build. They do not recompile asdcplib. Headers are in `/usr/local/include`, libraries in `/usr/local/lib`, tools in `/usr/local/bin`.
- Do not rebuild or re-release the library from another repository. A new library version is a new tag and a new release.
