# Building from source

The port is a 64-bit Windows program, cross-compiled from WSL (or Linux) with
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw). You need CMake 3.25 or later, Ninja, Python 3, and llvm-mingw
unpacked as `build/tools/llvm-mingw` (or named by `LLVM_MINGW`): release
[20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215),
`llvm-mingw-20261215-ucrt-ubuntu-22.04-x86_64.tar.xz`.

```sh
git clone https://github.com/kyleckroeger/moh-rising-sun-pc.git
cd moh-rising-sun-pc
git submodule update --init
cmake -S . -B build/windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/windows-x64.cmake
ninja -C build/windows -j4
```

The game is then in `build/windows/moh-rising-sun`, with its DLLs and licenses. Copy that folder to a Windows drive and run
`moh_rising_sun.exe`, with the path to your disc 1 image or without one to choose it; `--help` lists the options. Debug
info, for crash backtraces, is in `moh_rising_sun.debug` beside it; the game runs without it.

The tests and checks are in [TESTING.md](TESTING.md). No game data is needed to build.

## Changing the game's source

`extern/decomp` is never edited here: edit `build/gen/game`, then save the change as a patch.
[PORTING.md](PORTING.md#where-to-edit) says how, and what to watch for. Aurora's changes are `pc/aurora/aurora.patch`, which
CMake applies to `extern/aurora`; after editing there, save it with `git -C extern/aurora diff > pc/aurora/aurora.patch`.

## Release package

`python3 tools/package.py` makes the zips a release ships, in `build/package`:

- `moh-rising-sun-VERSION-COMMIT-windows-x64.zip`, for players.
- `moh-rising-sun-VERSION-COMMIT-windows-x64-debug.zip`, the debug info for reading a player's crash dump.

It refuses an `.exe` built from another commit than the one checked out. To cut a release, follow
[RELEASE_CHECKLIST.md](../RELEASE_CHECKLIST.md).

## Automatic builds

GitHub Actions (`.github/workflows/build.yml`) builds every push and pull request the same way and runs the tests. A
version tag `v*` also makes a draft release with the zips, to check and publish by hand. No game data is involved.

## Repository layout

| Path | Contents |
|---|---|
| `extern/decomp` | The decompilation, a submodule |
| `extern/aurora` | Aurora, a submodule |
| `pc/main` | The executable: window, discs, sound output, input, settings, prompts, smooth motion, logs and crash reports, and options for tests |
| `pc/sdk` | The GameCube SDK code Aurora doesn't provide: threads, timing, disc reads, the audio mixer, the C library's maths |
| `pc/patches` | The port's changes to the game's source, a patch a file |
| `pc/aurora` | The port's changes to Aurora, and the pipeline cache the game ships with |
| `pc/parity` | Comparing play with the original program's |
| `pc/release` | `PLAYING.txt`, the text in the release zip |
| `cmake` | The Windows toolchain |
| `tools` | Generating the source, tests and checks, packaging; each script's `--help` or first lines say what it does |
| `tests` | Tests of the tools and documents, and the recorded fingerprints and traces (no game data) |
| `docs` | These documents |
