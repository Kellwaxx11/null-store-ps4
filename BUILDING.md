# Building NULL_store 1.2.0

The release consists of one PS4 package, `NULL_store-PS4-1.2.0.pkg`. It includes the store and the full download engine for the optional BG worker. Users install the worker from **Downloads → L3**.

## Requirements

- Use an [OpenOrbis PS4 toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) recent enough to declare the internal system modules (`ORBIS_SYSMODULE_INTERNAL_PAD`). The v0.5.2 installer is too old. Set `OO_PS4_TOOLCHAIN` to its folder, or pass it to `make`.
- Put LLVM's `clang`, `clang++` and `ld.lld` on `PATH`, or set `LLVM=<folder>`. macOS defaults to Homebrew LLVM/LLD.
- GNU Make, Python 3.8 or newer, a POSIX shell and tar with xz support. Pillow is only needed by `make icons`.
- On Windows, install Git for Windows. The Makefile runs its recipes with Git's `sh`, so `make` works from PowerShell, cmd or Git Bash.

```
make eboot OO_PS4_TOOLCHAIN=D:/path/to/OpenOrbis-PS4-Toolchain
```

`make eboot` builds and fake-signs the store executable. Run `make validate` for the store package and its validation checks. The build uses the assets below and the copy of LibOrbisPkg supplied with the toolchain.

## Source layout

| Folder | Contents |
| --- | --- |
| `src/app` | Application loop, catalogue refresh worker |
| `src/ui` | Store state (`StoreState`), screens (`StoreView`), shared widgets and controller keys (`Widgets`), official icons and source covers (`CoverCache`), backgrounds (`GameArt`), colours and layout metrics (`Theme.h`) |
| `src/graphics` | Batched 2D renderer, glyph atlas, images, the OpenGL ES backend |
| `src/platform/ps4` | Piglet (EGL) context, DualShock 4 |
| `src/platform/host` | Software render backend for the PC preview |
| `src/input`, `src/core` | Controller actions and key-repeat, geometry, log |
| `src/*.cpp`, `src/*.h`, `src/torrent/*.c` | Catalogue sources, downloads, installer, background service, and the torrent engine (one module per file) |
| `third_party` | Piglet shader binaries (SDL2 PS4 port, zlib licence), stb, libwebp's decoder, BearSSL (MIT) and the `net` transport (OpenOrbis patterns) used by the PlayStation Store DNS bypass |

The store draws with Piglet, the console's OpenGL ES 2.0 implementation (`libScePigletv2VSH`). Retail firmware has no shader compiler, so the renderer links the precompiled shader pair in `third_party/piglet_shaders`. Everything on screen is a textured quad with premultiplied alpha, collected per frame and drawn with one call per texture run.

## Trailer decoder

The first store build downloads the pinned FFmpeg source archive and verifies its SHA-256. To build offline, set `NULLSTORE_FFMPEG_ARCHIVE` to a local copy of [ffmpeg-8.1.3.tar.xz](https://ffmpeg.org/releases/ffmpeg-8.1.3.tar.xz). The build uses Clang and the LLVM archiver, ranlib and nm to produce the MP4, H.264 and AAC libraries in `build/trailer-decoder`. Install NASM for x86 SIMD acceleration in the PS4 player. The build checks PATH or `NULLSTORE_NASM` for the assembler. If you add it to an existing build, remove `build/trailer-decoder/ready` to rebuild the decoder. The worker and host UI preview build independently.

Run `sh tests/test_trailer_decoder.sh` with the FFmpeg CLI, its development libraries, libwebp and pkg-config installed to check playback, cancellation, silent video and invalid files on the host.

## PC preview

`make preview` builds `build/preview-tool` with the host compiler and writes one PNG per screen to `build/preview/`. It runs the same `StoreView` layout code through a software backend, so layout work can be checked without a console. Cover art is shown when `assets/covers/` or `build/preview-data/covers/` contain `<id>.jpg` files. On Windows it uses the Microsoft toolchain behind `clang++` and the small POSIX shims in `tools/win_compat`.

Test on a PS4 before releasing to check the Piglet renderer.

## Assets and package build

The repository includes the catalogue snapshot and thumbnail pack for the three built-in sources. To override or add a thumbnail, put a JPEG named after the numeric listing ID in `assets/covers/` and run `make assets/covers.pack`.

The Makefile copies `libc.prx` and `libSceFios2.prx` from the toolchain's `samples/piglet/sce_module` directory. Use the default `engine` mode for the release.

Run `python3 tools/package.py version` to read the release version from `VERSION`. For 1.2.0, the store's PS4 metadata uses `01.02`. The settings footer and release filename retain all three version numbers.

| Command | Result |
| --- | --- |
| `make` | Builds the store PKG with the BG worker embedded. |
| `make validate` | Validates the store PKG, extracts the bundled worker and checks the executable, mode and build ID. Look for `Embedded engine worker verified` before distributing the store. |
| `make test-package` | Copies the store build to `build/NULL_store-test.pkg` and runs package validation. Use the release name `NULL_store-PS4-1.2.0.pkg` for distribution. |
| `make worker-package` | Builds the worker separately for development. |
| `make service-package` | Builds the optional setup app for testing. It embeds the same worker as the store. |

### Optional process lifetime test

`make WORKER_PROBE=1 validate` substitutes a diagnostic probe for the download engine under the same worker title ID. The probe leaves the queue alone and writes its process ID and sequence number to `/data/null-store/worker-probe.heartbeat` at roughly two-second intervals for four minutes. Close NULL_store and leave the PS4 on the home screen during that window. Check for the same process ID and a higher sequence number.

Run `make validate` again to restore the full engine. Use the [PS4 transfer checks](TESTING.md#check-background-transfer-progress) to verify actual downloads. The full engine can write heartbeats at irregular intervals.

Text assets are verified by hash and read by the console as they are, so `.gitattributes` keeps every text file LF on all platforms.

## GitHub Actions

`.github/workflows/build.yml` builds on every push, every pull request and on demand through **Actions → Build → Run workflow**. It installs LLVM on Ubuntu, downloads the OpenOrbis toolchain release named in `OPENORBIS_VERSION` (v0.5.4) and runs `make test-package validate`. The `NULL_store-PS4` artifact contains the versioned store package and its SHA-256 checksum. Check the release name against `VERSION`. A second job runs the host checks.


## Toolbox / distrobox (CI environment)

`make box-setup` creates an Ubuntu 24.04 container with the same packages and OpenOrbis release as the GitHub Actions runner (toolchain in `.toolchain/`). It uses toolbox, or distrobox when toolbox is absent (`make BOX=distrobox box-setup`), and keeps the tool's default container name.

| Target | Does |
| --- | --- |
| `make box-setup` | Create the container, install LLVM, nasm, Python, fetch the toolchain |
| `make box-shell` | Open a shell in it |
| `make box-test` | The CI host tests |
| `make box-validate` | Inspect the built package (`make validate`) |
| `make box-package` | The CI package build; writes `dist/NULL_store-PS4-<version>.pkg` and `SHA256SUMS.txt` |

`make box-package DEV=1` (or `make DEV=1 …`) builds a dev version, `1.2.0-dev.<UTC time>+<branch>.<hash>[.dirty]`: the `VERSION` version with a dev suffix, `.dirty` when tracked files have uncommitted changes. The same string names the package and appears in the store; the PARAM.SFO version stays `NN.NN`.

`make deliver TARGET_HOST=192.168.1.106` builds with `box-package` and uploads `dist/NULL_store-PS4-<version>.pkg` to the console over FTP (FTP payload running, `curl` on the host). Override `TARGET_IP` (default `TARGET_HOST`), `TARGET_PORT` (default 2121) and `TARGET_DIR` (default `/data/pkg`) as needed; it fails early if no target is set.

PkgTool needs OpenSSL 1.1, so `tools/ci/pkgtool.sh` runs it in an Ubuntu 20.04 container through the host's podman (`PKGTOOL_ENGINE`).

## Host checks

`make test-network` covers the PS4 socket adapter, including the BG worker case where `fcntl` returns `EACCES`. It checks native nonblocking mode, fallbacks and failure diagnostics for DNS and HTTPS. Live TorBox transfers still require a console test.

`make test` runs the host suite on macOS or Linux using the OpenOrbis headers (`tests/tests.mk`). It needs POSIX and is unavailable with the Microsoft toolchain. The suite covers worker launch handling with simulated PS4 replies, queue handoff, transfers after the client exits and resuming after worker restart. Use a PS4 to verify the console's process lifecycle.

The certificate bundle, SDK notices and installer provenance retain their respective notices under `assets/`.
