# Building NULL_store

The application, optional service, torrent engine, installer adapter and host tests are in this repository. The package targets build the store, download worker and optional setup app.

## Requirements

- The [OpenOrbis PS4 toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain), recent enough to declare the internal system modules (`ORBIS_SYSMODULE_INTERNAL_PAD`); the v0.5.2 installer is too old. Set `OO_PS4_TOOLCHAIN` to its folder, or pass it to `make`.
- LLVM: `clang`, `clang++` and `ld.lld` on `PATH`, or `LLVM=<folder>`. macOS defaults to Homebrew LLVM/LLD.
- GNU Make, Python 3.8 or newer, a POSIX shell and tar with xz support. Pillow is only needed by `make icons`.
- Windows: Git for Windows. The Makefile runs its recipes with Git's `sh`, so `make` works from PowerShell, cmd or Git Bash.

```
make eboot OO_PS4_TOOLCHAIN=D:/path/to/OpenOrbis-PS4-Toolchain
```

`make eboot` builds and fake-signs the store executable. `make` builds the store package and `make service-package` the setup app; both need the assets below. LibOrbisPkg comes with the toolchain.

## Source layout

| Folder | Contents |
| --- | --- |
| `src/app` | Application loop, catalogue refresh worker |
| `src/ui` | Store state (`StoreState`), screens (`StoreView`), shared widgets and controller keys (`Widgets`), game tiles (`CoverCache`: official icon, or the source's cover) and backgrounds (`GameArt`), colours and layout metrics (`Theme.h`) |
| `src/graphics` | Batched 2D renderer, glyph atlas, images, the OpenGL ES backend |
| `src/platform/ps4` | Piglet (EGL) context, DualShock 4 |
| `src/platform/host` | Software render backend for the PC preview |
| `src/input`, `src/core` | Controller actions and key-repeat, geometry, log |
| `src/*.cpp`, `src/*.h`, `src/torrent/*.c` | Catalogue sources, downloads, installer, background service, and the torrent engine (one module per file) |
| `third_party` | Piglet shader binaries (SDL2 PS4 port, zlib licence), stb, libwebp's decoder, BearSSL (MIT), and the `net` transport used by the PlayStation Store DNS bypass. Archive extraction vendors libarchive 3.8.1 (BSD 2-Clause), zlib 1.3.1 (zlib licence), and liblzma 5.6.4 (0BSD); their license texts are beside the sources. |

Archive extraction is built from the vendored sources with the normal PS4 build; it does not require installing another library or build tool.

The store draws with Piglet, the console's OpenGL ES 2.0 implementation (`libScePigletv2VSH`). Retail firmware has no shader compiler, so the renderer links the precompiled shader pair in `third_party/piglet_shaders`. Everything on screen is a textured quad with premultiplied alpha, collected per frame and drawn with one call per texture run.

## Trailer decoder

The first store build downloads the pinned FFmpeg source archive and verifies its SHA-256. To build offline, set `NULLSTORE_FFMPEG_ARCHIVE` to a local copy of [ffmpeg-8.1.3.tar.xz](https://ffmpeg.org/releases/ffmpeg-8.1.3.tar.xz). The build uses Clang and the LLVM archiver, ranlib and nm to produce the MP4, H.264 and AAC libraries in `build/trailer-decoder`. Install NASM for x86 SIMD acceleration in the PS4 player. The build checks PATH or `NULLSTORE_NASM` for the assembler. If you add it to an existing build, remove `build/trailer-decoder/ready` to rebuild the decoder. The worker and host UI preview build independently.

Run `sh tests/test_trailer_decoder.sh` with the FFmpeg CLI, its development libraries, libwebp and pkg-config installed to check playback, cancellation, silent video and invalid files on the host.

## PC preview

`make preview` builds `build/preview-tool` with the host compiler and writes one PNG per screen to `build/preview/`. It runs the same `StoreView` layout code through a software backend, so layout work can be checked without a console. Cover art is shown when `assets/covers/` or `build/preview-data/covers/` contain `<id>.jpg` files. On Windows it uses the Microsoft toolchain behind `clang++` and the small POSIX shims in `tools/win_compat`.

The preview does not exercise Piglet itself: test on a PS4 before releasing.

## Assets and package build

The repository includes the catalogue snapshot, but no cover thumbnails. When online, the app fetches each game's cover and official icon and caches them on the device. To pack a thumbnail into the package, put a JPEG named after the numeric listing ID in `assets/covers/` and run `make assets/covers.pack`. To restore the bundled cover pack from history (70 MB), run `tools/restore_covers.sh`, then `make assets/covers.pack`.

The Makefile copies `libc.prx` and `libSceFios2.prx` from the toolchain's `samples/piglet/sce_module` directory. Run `make` for the store or `make service-package` for the optional setup app.

`make worker-package` builds the standalone worker. Both the store and the optional setup app embed that package. `make test-package` also copies the store build to `build/NULL_store-test.pkg`.

Text assets are verified by hash and read by the console as they are, so `.gitattributes` keeps every text file LF on all platforms.

## GitHub Actions

`.github/workflows/build.yml` builds on every push (any branch), every pull request and on demand (Actions > Build > Run workflow). It installs LLVM on Ubuntu, downloads the OpenOrbis toolchain release named in `OPENORBIS_VERSION` (v0.5.4), runs `make test-package` and uploads `NULL_store-PS4-<version>.pkg` with its SHA-256 as the `NULL_store-PS4` artifact. The version comes from the `VERSION` file (`NN.NN`, the console's PARAM.SFO format), which sets the package, the file name and the version shown in the store. The store artifact includes the download worker. A second job runs the host checks.

## Toolbox / distrobox (CI environment)

`make box-setup` creates an Ubuntu 24.04 container with the same packages and OpenOrbis release as the GitHub Actions runner (toolchain in `.toolchain/`). It uses toolbox, or distrobox when toolbox is absent (`make BOX=distrobox box-setup`), and keeps the tool's default container name.

| Target | Does |
| --- | --- |
| `make box-setup` | Create the container, install LLVM, nasm, Python, fetch the toolchain |
| `make box-shell` | Open a shell in it |
| `make box-test` | The CI host tests |
| `make box-validate` | Inspect the built package (`make validate`) |
| `make box-package` | The CI package build; writes `dist/NULL_store-PS4-<version>.pkg` and `SHA256SUMS.txt` |

`make box-package DEV=1` (or `make DEV=1 …`) builds a dev version, `01.01-dev.<UTC time>+<branch>.<hash>[.dirty]`: the `NN.NN` version with a dev suffix, `.dirty` when tracked files have uncommitted changes. The same string names the package and appears in the store; the PARAM.SFO version stays `NN.NN`.

`make deliver TARGET_HOST=192.168.1.106` builds with `box-package` and uploads `dist/NULL_store-PS4-<version>.pkg` to the console over FTP (FTP payload running, `curl` on the host). Override `TARGET_IP` (default `TARGET_HOST`), `TARGET_PORT` (default 2121) and `TARGET_DIR` (default `/data/pkg`) as needed; it fails early if no target is set.

PkgTool needs OpenSSL 1.1, so `tools/ci/pkgtool.sh` runs it in an Ubuntu 20.04 container through the host's podman (`PKGTOOL_ENGINE`).

## Host checks

`make test` runs the host suite on macOS or Linux using the OpenOrbis headers (`tests/tests.mk`); it needs POSIX and is not available with the Microsoft toolchain. These checks and the preview do not replace testing on a PS4.

The certificate bundle, SDK notices and installer provenance retain their respective notices under `assets/`.
