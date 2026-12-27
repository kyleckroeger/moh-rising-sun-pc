# Medal of Honor: Rising Sun PC Port

An unofficial native Windows port of *Medal of Honor: Rising Sun* (GameCube, 2003). The game's own code, from its
decompilation, is compiled for 64-bit Windows and drawn through [Aurora](https://github.com/encounter/aurora): no
emulator. **No game data is included**: it plays your own copy, from disc images.

- Any resolution, widescreen with more of the world in view, anti-aliasing, and as many frames a second as your display
  shows, moving smoothly between the game's own 30 updates a second.
- Keyboard and mouse throughout: every key rebindable, menus that take the mouse, key names in the hints.
- Settings in the game (F1), Modern or Classic at the first start, cheats and a level select.

What it needs, how to start it, the keys and where its files are: [PLAYING.txt](pc/release/PLAYING.txt).

The campaign plays from the first level to the last, over both discs. The multiplayer maps can be played alone, against
the game's own bots; split screen and online play are not done.

## Building

On WSL, with CMake, Ninja and Python 3, and [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) in
`build/tools/llvm-mingw` (or named by `LLVM_MINGW`):

    git submodule update --init
    cmake -S . -B build/windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/windows-x64.cmake
    ninja -C build/windows -j4

The game is then in `build/windows/moh-rising-sun`, and `python3 tools/package.py` makes the zips.

- [docs/PORTING.md](docs/PORTING.md): how the port works, and where to edit the game's source.
- [docs/TESTING.md](docs/TESTING.md): the tests and checks, and which to run when.
- [docs/SETTINGS.md](docs/SETTINGS.md): every setting and its values in `settings.ini`.
- [RELEASE_CHECKLIST.md](RELEASE_CHECKLIST.md): making a release.

## Legal

The port's own code is under the [MIT License](LICENSE); the software it's built with is in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). This is a fan project, not affiliated with or endorsed by Electronic
Arts or Nintendo. *Medal of Honor* is a trademark of Electronic Arts.
