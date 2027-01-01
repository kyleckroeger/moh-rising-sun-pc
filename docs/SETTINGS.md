# Settings

F1 opens the settings in any menu or while playing, and SETTINGS in the pause screen does too. They are kept in
`settings.ini` in the user folder (`%APPDATA%\Medal of Honor Rising Sun`, or the folder given with `--user`), one
`key = value` a line. It can be edited while the game isn't running; a value the game doesn't know counts as the one at
first. Command-line options win over the file for that run; `moh_rising_sun.exe --help` lists them.

## Video

| Key | Setting | Values | At first | |
|---|---|---|---|---|
| `pause_on_focus_loss` | Pause when you switch away | `on`, `off` | `on` | On: Alt+Tab or a click on another window pauses the game while you play. |
| `preset` | Preset | `modern`, `gamecube` (not kept in the file) | `modern` | Sets several picture settings at once. Change one of them afterwards and this shows Custom. |
| `resolution` | Resolution | `window`, `original`, `896`, `1344`, `1792`, `720`, `1080`, `1440`, `2160`, or a height from 448 to 4320 | `window` | How sharp the game is drawn. Above your screen's own, edges come out smoother, but it costs more. |
| `fullscreen` | Full screen | `on`, `off` | `on` | On: fills the monitor the window is on, with no border. Alt+Enter switches too. |
| `vsync` | VSync | `on`, `off` | `on` | On: each frame waits for the display, so the picture never tears. |
| `fps` | Frame limit | `display`, `30`, `60`, `120`, `144`, `165`, `240`, `360`, `max`, or a number from 30 to 1000 | `display` | The most frames drawn each second. Above 30, turning with the mouse is smoother too. |
| `smooth_motion` | Smooth motion | `on`, `off` | `on` | On: the view, soldiers and objects move smoothly between the game's 30 updates a second. Takes effect at the next start. |
| `motion_blur` | Motion blur | `off`, `low`, `high` | `off` | Blurs the view as you turn and move, as a film camera would. Your weapon and the HUD stay sharp. |
| `fps_counter` | Show frame rate | `on`, `off` | `on` | On: frames a second, in the top right corner. |
| `msaa` | Anti-aliasing (MSAA) | `1`, `4` | `4` | Smooths jagged edges. Off draws them as the GameCube did. Takes effect at the next start. |
| `aniso` | Anisotropic filtering | `1`, `2`, `4`, `8`, `16` | `16` | Keeps floors, roads and walls sharp where you see them at a slant. Off looks as the GameCube did. Takes effect at the next start. |
| `backend` | Graphics API | `auto`, `d3d12`, `vulkan` | `auto` | How the game talks to your graphics card. Change it only if the game misbehaves on your PC. Takes effect at the next start. |
| `aspect` | Picture shape | `fill`, `original` | `fill` | The shape of the picture. It is never stretched. |
| `deflicker` | Deflicker filter | `on`, `off` | `off` | On: softens the picture slightly, as the GameCube did so that TVs wouldn't flicker. |
| `sharpen` | Sharpening | 0 to 1 | `0` | Brings out detail in soft textures, without haloes round edges. 0 is off. |
| `brightness` | Brightness | 0.5 to 2 | `1` | Lifts or deepens the dark and middle tones; black and white stay as they are. 1 is the game's own. |
| `look` | Look | `off`, `newsreel`, `sepia`, `warfilm`, `vivid`, `tv` | `off` | A style laid over the whole picture, menus and HUD too. |
| `look_strength` | Look strength | 0 to 100 | `100` | How strongly the look shows. |
| `hud` | HUD placement | `edges`, `center` | `edges` | Where the compass and the ammo sit when the picture is wider than 4:3. |

## Sound

| Key | Setting | Values | At first | |
|---|---|---|---|---|
| `master_volume` | Master volume | 0 to 100 | `25` | The volume of all the sound, on top of the game's own effects and music volumes. |
| `effects_volume`, `music_volume` | Sound effects volume, Music volume | 0 to 100 | | The game's own, last chosen here or in its Audio screen. |
| `sound_mode` | Sound format | `mono`, `stereo`, `surround` | | The same. |
| `subtitles` | Subtitles | `on`, `off` | | The same. |
| `subtitle_language` | Subtitle language | `english`, `french`, `spanish`, `italian`, `german`, `dutch`, `swedish`, `danish` | `english` | The language of the subtitles, from the next level or movie. Voices and menus stay English. |

`effects_volume`, `music_volume`, `sound_mode` and `subtitles` aren't there until you change one. The game
keeps these in its profile; the file's win when a profile is made or loaded.

## Controls

| Key | Setting | Values | At first | |
|---|---|---|---|---|
| `mouse_sensitivity` | Mouse sensitivity | 0.1 to 20 | `1.5` | How far the mouse turns the view. The same number turns as far as in Quake and Source games. |
| `aim_sensitivity` | Aim sensitivity | 0.05 to 2 | `0.75` | How far the mouse turns while you aim. 1x turns as far as when you don't. |
| `scope_sensitivity` | Scope sensitivity | 0.05 to 2 | `0.75` | How far the mouse turns through a sniper scope, at any zoom. 1x turns as far as when you don't aim. |
| `invert_mouse` | Invert mouse | `on`, `off` | `off` | On: pushing the mouse forward looks down. The game's own look option does this too, so with both on they cancel out. |
| `button_prompts` | Button prompts | `auto`, `keyboard`, `gamecube` | `auto` | Which buttons the menus and hints show. |

## Modern or Classic

| Key | Setting | Values | At first | |
|---|---|---|---|---|
| `keyboard_layout` | Lean | `classic`, `nolean` | `classic` | What moving while you aim does. |
| `crouch_mode` | Crouch | `toggle`, `hold` | `toggle` | How the crouch key works. |
| `crosshair` | Crosshair | `original`, `always`, `aiming` | `original` | When the crosshair is on screen. `original` follows the game's own Crosshairs option. |
| `allies_stay` | Allies stay to fight | `on`, `off` | `off` | On: in Singapore's underground base Bromley fights beside you until the room is clear, or you go on, and then leaves. Off: he runs out as you walk in, as on the GameCube. |

The first start asks for Modern or Classic, which sets the four above, the HUD's placement and the picture (`preset`).
One of them that isn't in the file counts as that choice has it.
Difficulty and the like are the game's options, kept in its profile on the memory card.

## What is original and what is modern

| | As on the GameCube | Modern |
|---|---|---|
| `resolution` | `original` (640x448) | `window` |
| `aspect` | `original` (4:3) | `fill`: more to see at the sides |
| `hud` | `center` | `edges` |
| `msaa`, `aniso` | `1` | `4`, `16` |
| `deflicker` | `on` | `off` |
| `smooth_motion` | `off`: the game's 30 frames a second | `on`: frames in between, for the view, the zoom, soldiers, weapons and particles |
| `crouch_mode` | `toggle` | `hold` |
| `keyboard_layout` | `classic` | `nolean` |
| `crosshair` | `original` | `always` |
| `allies_stay` | `off` | `on` |

Otherwise the game's own rules, speed, damage and enemies are the original's either way. Some things have no switch, because they
only mend the picture or the PC version needs them: the movies are smoothed as they are enlarged (the disc's are 320
pixels wide), scenery is made ready further to the sides so that none is missing as you turn, the prompts can show keys,
and the volumes, the sound format and the subtitles keep what you chose.

## Keys

`bindings.ini`, beside `settings.ini`, holds the keys; the settings' Controls page changes them. The file lists every
action, and its comments name the keys. The defaults are in [PLAYING.txt](../pc/release/PLAYING.txt).

How these are built is in [PORTING.md](PORTING.md#settings).
