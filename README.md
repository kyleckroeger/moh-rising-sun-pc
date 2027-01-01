# Medal of Honor: Rising Sun PC Port

An unofficial native Windows port of *Medal of Honor: Rising Sun* (GameCube, 2003). The game's own code, from the
[moh-rising-sun-decomp](https://github.com/kyleckroeger/moh-rising-sun-decomp) decompilation, is compiled for 64-bit
Windows and drawn through [Aurora](https://github.com/encounter/aurora): no emulator. The sister project of the
[Frontline port](https://github.com/kyleckroeger/moh-frontline-pc).

## Features

- **High frame rates.** As many frames as your display shows (120, 144, 165, 240 Hz and beyond), or uncapped, with the
  view, soldiers, weapons and vehicles moving smoothly between the game's own 30 updates a second.
- **Native widescreen.** Fills 16:9, 16:10 and ultrawide screens with more of the world in view, never stretched, with
  the HUD at the screen's edges. The original 4:3 is one setting away.
- **Any resolution.** Your screen's own, up to 4K and supersampled beyond it, or the GameCube's 640x448, with
  anti-aliasing and up to 16x anisotropic filtering.
- **Keyboard and mouse.** Precise mouse aim with separate aim and scope sensitivity, every key rebindable, hold or
  toggle crouch, the original lean or none, and point-and-click menus.
- **Controllers.** Xbox, PlayStation, Nintendo and others, with a modern layout you can change or the game's own, and
  their own buttons on screen. Use them and the keyboard and mouse interchangeably.
- **Modern or Classic.** Choose at the first start: a modern PC shooter's feel, or the game as it played on the GameCube.
- **Settings in the game (F1)** for video, sound, controls and cheats, with a level select.
- **The whole campaign**, over both discs, and the nine multiplayer maps alone against the game's own bots.
- **Picture extras.** Optional film looks, motion blur, sharpening and brightness; subtitles in eight languages.
- **Your saves work with Dolphin's.**

**No game data is included.** The port reads everything from disc images of your own copy of the game.

Not in this version: the two-player campaign, split screen and online play.

## What you need

- Windows 10 or 11, 64-bit, with a processor with FMA3 (Intel Haswell, AMD Piledriver or later) and a graphics card
  with Direct3D 12 or Vulkan.
- The Microsoft Visual C++ Redistributable (x64), 14.51 or later. Many PCs have it; if yours doesn't, the game offers
  to install it from Microsoft.
- Disc images of your own, legally obtained *Medal of Honor: Rising Sun* GameCube discs: the **USA** release (`GR8E69`,
  revision 0). Other regions and revisions aren't supported. Formats: `.iso`, `.gcm`, `.rvz`, `.wia`, `.gcz` or `.ciso`,
  as Dolphin or a disc dumper writes them.

Disc 1 has the menus and the campaign up to *Singapore Sling*; disc 2 has the rest of the campaign and the multiplayer
maps. Good 1:1 dumps are 1,459,978,240 bytes each, with these SHA-1 hashes:

| Disc | SHA-1 |
|---|---|
| 1 | `5a14fe7fbb7d7da17c0fe8c6cc0f803779a33c21` |
| 2 | `cf590999919364772ccea35ddd47bfa81a34f74a` |

The game checks the game's files on the image, so a compressed or scrubbed image of a good dump passes too.

## Install and play

1. Download `moh-rising-sun-VERSION-COMMIT-windows-x64.zip` from the
   [Releases](https://github.com/kyleckroeger/moh-rising-sun-pc/releases) page and unzip it into a folder of its own.
2. Run `moh_rising_sun.exe`. It isn't signed, so Windows SmartScreen may warn about it (More info, Run anyway).
3. The first time, choose your disc 1 image. The game checks it once (a few seconds) and remembers it. Keep the disc 2
   image in the same folder, named the same but with "Disc 2" for "Disc 1", and it is found by itself; otherwise the game
   asks for it when it needs it.
4. The first start asks how to play: **Modern** (widescreen, hold to crouch, no lean, the crosshair always shown) or
   **Classic** (as on the GameCube: 4:3, toggle crouch, lean, the crosshair as the game shows it). Every part of it can be
   changed later.

**F1** opens the settings in any menu or while playing; the menus and the pause screen say so at the bottom, and a click
there works too. **Alt+Enter** switches between a window and full screen. To quit, press Esc on the main menu, or choose
Quit game in the settings.

## Controls

| Action | Keyboard and mouse | Xbox controller |
|---|---|---|
| Move | W A S D | Left stick |
| Look | Mouse | Right stick |
| Fire / aim or scope | Left / right mouse button | RT / LT |
| Use (open, pick up) | E | Y |
| Reload | R | X |
| Crouch | Ctrl or C | B |
| Jump | Space | A |
| Melee | Q | Right stick pressed |
| Throw a grenade | F | LB |
| Next / previous weapon | Mouse wheel | RB / control pad left |
| Main weapon, pistol, special weapon | 1, 2, 3 (4: grenades) | Control pad up, down, right |
| Zoom a sniper scope | Mouse wheel, while looking through it | Control pad up, down |
| Level the view | V | Left stick pressed |
| Hint from HQ | Tab | View |
| Pause | Esc | Menu |
| Settings | F1 | View, in the menus or while paused |

In the menus: the arrow keys or W A S D move, Enter or Space accepts, Esc or Backspace goes back; or point and click with
the mouse (right-click goes back). Every key and button can be changed in the settings (F1, Controls). PlayStation and
Nintendo controllers use the buttons in the same places; the game's own layouts, and what to do if a controller isn't
recognised, are under [Controllers](docs/SETTINGS.md#controllers). Every setting is in
[docs/SETTINGS.md](docs/SETTINGS.md).

## Your files

Settings, keys, saves and logs are in `%APPDATA%\Medal of Honor Rising Sun` (paste it into Explorer's address bar):

- `settings.ini` and `bindings.ini`: the settings, and the keys and buttons.
- `USA\Card A`: your profiles and saved games, as Dolphin's GCI files.
- `logs\moh_rising_sun.log`: the log of the last run, and `logs\crash-DATE-TIME.dmp` if the game crashed.

## Reporting a problem

[Open an issue](https://github.com/kyleckroeger/moh-rising-sun-pc/issues/new/choose), say what you were doing, and
attach `logs\moh_rising_sun.log`. If the game crashed, attach the crash dump its message names too, zipped.

## Building from source

See [docs/BUILDING.md](docs/BUILDING.md). [docs/PORTING.md](docs/PORTING.md) is how the port works, and
[docs/TESTING.md](docs/TESTING.md) its tests and checks.

## Credits and legal

- The game's code comes from the [moh-rising-sun-decomp](https://github.com/kyleckroeger/moh-rising-sun-decomp)
  decompilation project.
- Graphics run through [Aurora](https://github.com/encounter/aurora), which implements the GameCube's GX API on modern
  graphics APIs. The other software the port is built with is listed in
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- The port's own code is under the MIT License ([LICENSE](LICENSE)). That covers only the port's code, not the game, whose
  data comes from your own discs.

This is an unofficial fan project, not affiliated with or endorsed by Electronic Arts or Nintendo. *Medal of Honor* is a
trademark of Electronic Arts; GameCube is a trademark of Nintendo. All other trademarks belong to their owners.
