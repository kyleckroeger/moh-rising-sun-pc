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
| `smooth_motion` | Smooth motion | `on`, `off` | `on` | On: the view, soldiers and objects move smoothly between the game's 30 updates a second, and your shots hit what you see. Takes effect at the next start. |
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

### Controller

| Key | Setting | Values | At first | |
|---|---|---|---|---|
| `pad_layout` | Layout | `modern`, `original` | `modern` | What the controller's buttons do: see [Controllers](#controllers). |
| `pad_sensitivity` | Look sensitivity | 0.25 to 4 | `1.5` | How fast the stick turns the view. 1x is the GameCube's top speed. |
| `pad_aim_sensitivity` | Aim sensitivity | 0.1 to 2 | `0.75` | The same while you aim, on top of the game's own slowing. |
| `pad_scope_sensitivity` | Scope sensitivity | 0.1 to 4 | `1` | The same through a sniper scope. The game slows it further as you zoom in. |
| `pad_deadzone` | Stick dead zone | 0 to 40 | `12` | How far a stick moves before it counts, in percent. Raise it if the view drifts by itself. |
| `pad_invert` | Invert look | `on`, `off` | `off` | On: pushing the stick up looks down. The game's own look option does this too, so with both on they cancel out. |
| `pad_sticks` | Sticks | `default`, `southpaw` | `default` | Left moves and right looks, or the other way round. |
| `pad_vibration` | Vibration | 0 to 100 | `50` | How hard it shakes, with the game's own Rumble Feature on. |
| `controller_buttons` | Button pictures | `auto`, `xbox`, `playstation`, `nintendo`, `gamecube` | `auto` | The buttons the screens show while you use a controller. `auto` follows the controller. |

## Modern or Classic

| Key | Setting | Values | At first | |
|---|---|---|---|---|
| `keyboard_layout` | Lean | `classic`, `nolean` | `classic` | What moving while you aim does. |
| `crouch_mode` | Crouch | `toggle`, `hold` | `toggle` | How the crouch key or button works. |
| `crosshair` | Crosshair | `original`, `always`, `aiming` | `original` | When the crosshair is on screen. `original` follows the game's own Crosshairs option. |
| `button_prompts` | Button prompts | `on`, `off` | `on` | Hints such as "Press E to Use Machine Gun" while you play. Off hides them; objectives, and a hint you call HQ for, still show. |

The first start asks for Modern or Classic, which sets the first three above, the controller's layout, the HUD's placement and the picture (`preset`).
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
| `pad_layout` | `original` | `modern` |

The game's own rules, speed, damage and enemies are the original's either way. Some things have no switch, because they
only mend the picture or the PC version needs them: the movies are smoothed as they are enlarged (the disc's are 320
pixels wide), scenery is made ready further to the sides so that none is missing as you turn, the prompts can show keys,
and the volumes, the sound format and the subtitles keep what you chose.

## Controllers

Plug a controller in, or pair it with Windows, at any time. Xbox, PlayStation and Nintendo controllers work, and several
hundred others that SDL knows. The keyboard, the mouse and the controller all work all the time, together too: what you
used last only decides whether the menus and hints show keys or the controller's buttons. If the controller in use is
unplugged or its battery runs out while you play, the game pauses.

In the menus, on the pause screen and in the movies the game reads the controller itself, as the GameCube's: control pad
or left stick to move, the bottom button accepts and the right one goes back, whatever they are called. View (Create,
Share, -) opens the settings there, where the control pad moves, LB and RB change the page and B closes. B on the first menu
asks about quitting.

While you play, `pad_layout` has two:

- `modern`, whose buttons can all be changed (F1, Controls, Controller), two for each action:

  | Action | Xbox | PlayStation |
  |---|---|---|
  | Move, look | Left stick, right stick | the same |
  | Fire, aim | RT, LT | R2, L2 |
  | Jump, crouch | A, B | Cross, Circle |
  | Reload, use | X, Y | Square, Triangle |
  | Throw a grenade, next weapon | LB, RB | L1, R1 |
  | Melee, level the view | Right stick pressed, left stick pressed | R3, L3 |
  | Main weapon, pistol, special weapon | Control pad up, down, right | the same |
  | Previous weapon | Control pad left | the same |
  | Zoom a sniper scope | Control pad up, down | the same |
  | Hint from HQ, pause | View, Menu | Create, Options |

  The sticks have a round dead zone and are fine near the middle, and the view turns evenly at any frame rate. There is no
  aim assist: the original has none.
- `original`: the game's own layouts and turning, picked in its Options, Controller Options. Picking a layout there with a
  controller sets this. A GameCube controller always plays this way.

If a controller isn't recognised, the settings' Controller page names it, and the log gives its GUID. Put a
`gamecontrollerdb.txt` with a line for it in the user folder: the community's
[SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) has many. It is read when the game starts.

These are checked with virtual controllers (`tools/pad_check.py`), which shows that sticks, buttons, pictures and menus are
right, not how a real one's vibration or sticks feel.

## Keys

`bindings.ini`, beside `settings.ini`, holds the keys, and the controller's buttons under `[pad_play]`; the settings'
Controls page changes them. The file lists every action, and its comments name the keys and buttons. The defaults are in [PLAYING.txt](../pc/release/PLAYING.txt).

How these are built is in [PORTING.md](PORTING.md#settings).
