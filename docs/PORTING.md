# Porting the game's source

How game code from the decompilation is changed to run on 64-bit Windows. The method is moh-frontline-pc's.

## Where to edit

`extern/decomp` is never edited here. `python3 tools/game_src.py prepare` copies its game code to `build/gen/game`
(`long` becomes `int`, `operator new` and `delete` take `size_t`, GameCube size checks are switched off) and applies
`pc/patches`. Edit `build/gen/game`, then `python3 tools/game_src.py save src/FOLDER/FILE.cpp` writes the patch.
`python3 tools/compile_check.py --only src/FOLDER/` checks a folder; files that passed are skipped until something
they include changes. `tools/error_summary.py` groups errors by cause.

Keep patches small, and mark each change `// PC: why`. The game's behaviour stays the GameCube's.

## Pointers and integers

Never silence a truncating cast. Decide what the 32 bits are:

| The integer or field is | Use |
|---|---|
| Scratch arithmetic on an address (alignment, distances) | `GameAddr` (pointer-sized) |
| A field or slot whose size doesn't matter, in memory only | widen it to `GameAddr` or to a real pointer |
| A pointer in a loaded file or fixed 32-bit record, always into game memory | `GAME_PTR32(T)`, `GAME_ADDR32(p)`, `GAME_FROM_ADDR32(T, a)`; `pc::BEPtr32<T>` if the word is big-endian |
| A 32-bit slot that may hold an int, a pointer into game memory or a pointer to anything else (globals, functions) | `pc::ScriptPtr<T>`, `pc::scriptSlot(p)`, `pc::scriptPointer<T>(slot)` |
| Hashing or ordering by address | `pc::stableAddr32(p)` |

Game memory is one block; a 32-bit address is the distance from its start (`pc/sdk/include/pc/game_types.h`).
Sizes and offsets written as numbers (`malloc(0x1f20)`, `(char *)this + 0x10d8`, `memset(this, 0, 84)`) are GameCube
layouts: replace them with `sizeof`, members and `offsetof`.

## Byte order

The GameCube is big-endian, Windows little-endian.

- **EAGL objects** (models in `.cpt` and mesh files, animation banks) are ELF files with little-endian headers, symbols
  and relocations, which the original swaps on load. On PC those swaps are left out. Every relocated word is a
  little-endian 32-bit address: declare it `pc::ScriptPtr<T>`. The loader fills it with `pc::scriptSlot`, as a target may
  be a render method or matrix in the program. Everything reached from a `Model` (its record, groups, variables and
  their data, primitives and parameters) is made host-ordered once, before constructors run (`ModelsToHost` in
  `src/eagl/model.cpp`), except vertex arrays and display lists: use plain types. The other objects' words (`BBOX`,
  `Bone`, `Skeleton`, animation banks) stay big-endian: `pc::BE<T>`.
- **Everything else on the disc** is big-endian unless shown otherwise: `pc::BE<T>` in structs that mirror a file,
  `pc::readBE<T>(p)` for loose reads.
- **Bit-fields** start at the high bit on the GameCube and at the low bit here. Where the same word is also read whole or
  tested with masks, reverse the fields' order (`SMPSetup` in `include/game/GameSettings.h`: Team Deathmatch played as
  free-for-all).
- A struct may hold these types only if it really mirrors file bytes. If the same type is also built in memory, that
  still works: the types convert on access. If you can't tell whether a struct is file data, leave it and note it.

## Arguments and callbacks

- The GameCube passes floats in registers of their own, so a caller and a function could disagree about where a float
  stands among the arguments. `tools/proto_check.py` compares every call and declaration with the definition (20 seconds);
  run it after changing a declaration.
- `printf` and its like take `pc::BE<T>`, `pc::ScriptPtr` and the other port types as raw bytes, without converting them:
  cast to the value's type, `(int)record->index`. `tools/vararg_check.py` finds the ones that don't (20 seconds).
- A file read may already have finished when the code that asked for it registers its callback, which then runs at once.
  Set everything the callback uses first (`iFILE_addbigreadcallback` in `src/ea/filesys.cpp`).
- `THREAD_yieldticks` waits at least half a millisecond: the game's loops ask for as little as one tick.

## Two discs

- `SwapDiscs` calls `pcChangeDisc` (`pc/main/disc.cpp`), which opens the other image: `--disc2`, `MOH_RISING_SUN_DISC2`, or a
  file beside disc 1 with "Disc 2" in its name, or the one picked before. Without one the player can pick it; if not, the
  game goes to its main menu.
- A level's end restarts the program, which always opens disc 1 first and changes again if the next level needs it.

- The old process keeps its window and last picture over the new one's until that shows its picture, about a second
  (`handOver` in `restart.cpp`).
- `disc_check.cpp` finds disc 1 (the command line, `settings.ini`'s `disc`, or a file dialog) and checks its game files'
  hash once per image. `--verify-disc` checks it now.

## No two-player campaign

The original has three programs on each disc. `STUBRDVD.ELF` starts `MOH3RDC.ELF` for missions 0 and 5, the co-op
campaign, and `MOH3RDVD.ELF` for the campaign and multiplayer. The decompilation, and so the port, is of the second. That
one has the co-op menus but not co-op play: it creates one player where the level code then sets up two cameras
(`Gameloop_LoadLevel_Fixup_Phase07`), and the scripts' co-op built-ins do nothing. A co-op level therefore crashes as it
loads. For that reason `PackageHandlerMain` turns off the first menu's "Two Player Campaign", and
`ShellManager::RenderString` draws it gray.

## Start-up and the C++ library

- The program's `main` starts Aurora and the SDK and opens the disc, then reads the original's data tables from the disc's
  program (`pc::loadOriginalData`), runs the game's static constructors in the original's order
  (`pc::runGameConstructors`) and calls the game's `main`. So a constructor may use the SDK, the heap and the disc.
- `tools/game_object.py` compiles each game file and moves its constructors, `.data` and `.bss` to sections of the
  port's own.
- The game's C++ library templates are in a namespace of their own (`pc/game_libcxx`), and its `operator new` and
  `delete` have names of their own (`pc/game_prelude.h`): memory from the game's heap must never reach the program's.
  Taking `operator delete`'s address loses the name, so use a lambda; the build refuses the other form.

## The rest

- Containers are the host library's (`_STL` is `std`); don't rely on their node layout or on sizes of 12 bytes.
- GX register and pipe writes (`0xCC008000`, `GXWGFifo`) go through `pcWGPipe`. The compiler ignores
  `__attribute__((address(...)))`, so such a variable compiles and does nothing: search for it.
- Inline assembly and paired singles become C++ that computes the same values, in the same order.
- Where Aurora's or `pc/sdk`'s headers lack an SDK function, declare it once in a `pc/sdk` header, not in a patch.
- `va_list` tricks of the old compiler (`__va_list_tag`) become `<stdarg.h>`.
- A position matrix can be `GX_IDENTITY`; `pcGXSetCurrentMtx` keeps `GX_PNMTX9` for it, so don't load that one.

## Keyboard and mouse

From the Frontline port (bc840d8), with this game's action numbers: its play actions are Frontline's less one.

- `pc/main/bindings.cpp` maps keys and mouse buttons to the input manager's actions, not to controller buttons, so the
  controller layout chosen in the game's options doesn't change them. The player's keys are in `bindings.ini`.
- `CInputManager::Update` adds them to the first controller's actions (`PCAddKeyboard` in `input.cpp`), with the same
  dead zone, response and press edge. Which set applies (menu, play or pause) follows from whether the player updated
  since the last input update. The menus' backdrop is a level with a player in it, so the menus are told apart by
  `g_GameFlow.levelIsShell`.
- The mouse (`pc/main/mouse.cpp`) is added to the view's yaw and pitch in `AttemptUpdateFacing`, and to a mounted
  gun's in `BeginUpdate`. `mouse_sensitivity`, `aim_sensitivity`, `scope_sensitivity` and `invert_mouse` in
  `settings.ini` set it.
- The number keys pick a kind of weapon (1 rifle or submachine gun, 2 pistol, 3 sniper rifle, shotgun or bazooka,
  4 grenades). They send the script's own switch event, and `BIFunc_PlayerSwitchWeapons` asks `PCTakeSwitchTarget`
  which weapon to go to, so the animations and the script's rules stay the game's.
- `--press` also takes `key=NAME`, `mousex=N` and `mousey=N`: scripted runs ignore the real keyboard and mouse.

## Controllers

From the Frontline port too (1.1.0). In the menus, and in play with the Original layout or a GameCube controller, the game
reads the pad through Aurora's `PADRead`. In the Modern layout its buttons are more inputs of `bindings.cpp`, its left stick
the analog keys, and its right stick turns the view as the mouse does, by time and not by update (`pad_play.cpp`,
`mouse.cpp`); `pcFilterPads` (`pc/pad.h`, called in `ipad.cpp`) then hides the pad from the game, and for a moment after, so
that no press counts twice.

- `pad_devices.cpp` finds the controllers, notes which device was used last, and gives port 1 to the controller in use: this
  game has one player. `pad_glyphs.cpp` draws the Xbox, PlayStation and Nintendo buttons.
- The pages the port adds to the menus ("PC Settings", an open list of values) take the pad through the bindings
  (`padMenuThroughKeys`), as the game doesn't know of them.
- `--press` takes `pad=attach:xbox` (`ps4`, `ps5`, `switch`, `gamecube`), `pad=detach`, buttons by place (`pad=south`) and
  sticks (`pad=leftx+`): a virtual controller, whose events come from SDL as a real one's do. `tools/pad_check.py` plays each
  kind and reads `--player-log`.

## Widescreen

`aspect = fill` (the default; `--aspect`, `settings.ini`) gives the picture the window's shape. Aurora widens every
projection on its way to the GPU, so 3D shows more to the sides and 2D keeps its shape in the middle. The game isn't
told, and its culling must stay its own: in Frontline, widening it changed what soldiers saw.

- This game draws its 2D at once, not through a render list, so `pcWideAnchor` around a draw places it: fades, screen
  clears, motion blur, letterbox and message bars stretch, the compass and ammunition go to the edges
  (`hud = center` in `settings.ini` keeps them in), and the scope's and binoculars' masks get black beside them.
- The menus are drawn by `ShellManager::RenderImage`, not `CFengInterface`'s copy. In a level, a see-through picture
  over the whole screen is a shade and stretches. Packed colours are in the GameCube's byte order: opacity is `& 0xff`.
- The game culls for its own 4:3 view, so things would be missing at the sides. `Gameloop_Draw` therefore draws the
  scene twice (`wide_pass.cpp`): first culled for the whole screen, which is the picture shown, after which game memory,
  the globals and GX are put back; then as on the GameCube, unseen. It costs about 3 ms a frame.
- The first draw (`pcWideSceneDraw == 1`) takes everything within the far plane, whichever way it lies (`pcWideAllRound`, in
  each visibility test): frames between updates show it turned by up to two updates of the mouse, and a flick of 1000
  degrees a second went past a margin of 33 degrees, with up to a third of the picture missing. Lights, shadows and
  projectors go into lists of 20 without bounds checks, so they are still tested against the sides, four times as wide as
  the screen (`pcWideTestSides`), and the first draw stops at the lists' end (`pcWideGuard`).
- A match is drawn by another branch of `Gameloop_Draw`, which has the two draws too.
- To check it: `--wide-stats FILE` writes a checksum of game memory for every frame, which must be the same with
  `--wide-pass on` and `off`; `--dump-memory N` writes frame N's memory, to find what differs.
- Headless runs keep the original shape unless given `--aspect fill`; `--size WxH` sets the picture's size.

## Frames between updates

The game updates and draws 30 times a second. Between two of its frames the last one is drawn again, as often as the
display (or `fps`) asks, with the camera and what moves placed in between (`--smooth-motion`, `smooth_motion`).

- **The camera** (`smooth_view.cpp`, `pc/view.h`): `UpdateCameras` runs before the scene's update, so on foot a frame's
  camera is an update behind the player and the next one's is already known. Redraws glide from one to the other. The
  mouse is added at once, inside the game's own limits; stick turns, recoil, a vehicle's roll and scripts are spread over the
  update, and so is the zoom (`pcReportZoom`).
- **Shots** go along the camera of their update, which lacks the mouse's motion since the update before, though redraws
  have shown it: turning at 60 degrees a second they went 2 degrees beside the crosshair. `PCTurnToShownAim`
  (`player.cpp`) adds that motion to the shot's direction. Without redraws, or with a controller, it adds nothing.
  The redraws also show everything an update late, so a shot leaves from the eye as last shown (`pcShownAim`) and is tested
  against soldiers where they were shown (`animated_volume.cpp`). The game's own positions don't change.
- **What the player holds** is drawn locked to the view. The game stretches its view in depth, so its matrices aren't
  rotations until that is taken off; then each is blended along the arc it swings (`Swing`), however quick. A mounted
  gun (`pcHeldGun`) is a child of its vehicle, so its draws are marked (`PC_DRAW_HELD`) to be locked too; blended in
  the world it shook against the gliding camera.
- **Objects** (`object_blend.cpp`): all scene draws go through `CDrawContext`'s queue. `AddCommand` tags each with its
  scene node (`pc/draw_tag.h`), and matrices with the same tag in two frames are blended. A draw in bin 9 must say what
  kind it is. A part that is new (a muzzle flash) is carried along with its object.
- **Soldiers** (`skin_pose.cpp`): half of a soldier's matrices are sums of several bones, and none has its joint as its
  origin, so blended one by one his parts came apart between updates. His skeleton is blended instead, each bone about its
  own joint, and the sums are made again. `CAnimObject::DrawMesh` hands over the bones (`pcSkinBones`), the SDK's
  `skin.cpp` the weights (`pcSkinHook`). His weapon hangs on the bone it follows.
- **Particles** (`vertex_blend.cpp`): the draw also works out each corner's place an update ago. A tracer
  hands over where its corners were itself (`projectilebullet.cpp`). Each mesh particle is tagged as an object of its own.
- **Motion blur** (`rendercontext.cpp`) blends in the picture kept from the frame before, so two pictures take turns: a
  redraw must never read what the frame itself copied from the screen.
- A jump of the camera that isn't motion must call `pcReportViewCut`, as respawning and mounted guns do.
- To check it: `--view-log` (`off_place`, `off_turn` and `off_mouse` should be 0 on foot), `--blend-log` (what was left
  still, and why) and `--blend-test 0,0.5,1` (at 0 the picture is nearly the frame before's, at 1 exactly its
  own), which also works `--headless`.
  The tags lie in the draw queue in game memory, so `--wide-stats` checksums differ with smoothing on; nothing else may.

## Settings

F1 opens the settings over the game (`settings_overlay.cpp`, Dear ImGui); `user_settings.cpp` is the list, each written
to `settings.ini` at once and applied by `applySetting` in `main.cpp`. At the first start `first_start.cpp` asks for
Modern or Classic, which set several.

- The game's own options (volumes, sound format, subtitles) are read and changed in the player's profile, as
  its Options screens do (`pc/game_options.h`), so both agree. `settings.ini` keeps the last choice too, as making or
  loading a profile would undo it (`pcRestoreGameOptions`).
- Three settings change how the player moves, only in `player.cpp` and `HeadsUpDisplay.cpp` and only when on
  (`pc/input.h`): hold to crouch, walking while aiming, and the crosshair.
- The pages and their order are the Frontline port's; the colours (`overlay_theme.hpp`) are this game's typewriter's.
- Opening the settings or switching away owes the game a pause (`focus_pause.cpp`): the pause key is pressed for the
  player while he is in play, so the game's own pause screen opens.
- To check it without a window: `--ui-dump DIR` with `--press FRAME:ui=ACTION`. `--window-test N` tries full screen.

## Movies

The discs' movies are 320x224 or 320x144. The game draws them pixel by pixel, which shows as squares on a large screen;
`movie_picture.cpp` scales each frame up smoothly instead (`pc/movie.h`, called by `GCHW_VD::iDraw`).

## The mouse in the menus

The menus are FEng packages (`FEngine.cpp`), whose buttons and current button the engine knows; the port only adds
where they are (`pc/menu_mouse.h`, `menu_mouse.cpp`). `ShellManager` and `CFengInterface` report each picture and text
they draw, with its group, and a button's place is the box round what it drew. The pointer coming onto a button calls the
engine's own `SetCurrentButton`; a click is one of the menus' own presses.

- A button drawn only while it is the current one (the name keyboard's keys, an option's arrows) reports where it would be.
- The mission map's "Proxy Button NN" is numbered by level, its markers by place in the story.
- A click on a pause tab or a slider is one press of left or right that the game carries out at the place pointed at:
  `pcMenuSwitchPage` changes the page a page opens, `pcMenuSliderValue` the slider's new value. Don't repeat presses until
  the target is reached: each page or step between then shows, and is heard.
- A row of many values (the match's map, weapons, time and kills, a character, the sound format, a controller layout and
  each button of a custom one: `kListRows`) opens a list of them at a click; a click on either end of the row still takes one
  step. The port learns the values by pressing right all the way round within one update, unseen and unheard
  (`pcMenuValueStep`), and going to one is as many presses in one update. `PCValueList` in `shellManager.cpp` draws it.
- Nested groups: a button's place is its group's plus the parents', scaled (`PCFindPlace` in `FEngine.cpp`).
- The bots' "Character Select" keeps its own cursor in its handler, which takes "PC Pointer" and "PC Edit" from the port.
- A button the pointer chooses starts its pulse at the bright end (`PCLightNow` in `FEngine.cpp`): the game's starts as the
  other buttons look, and reaches it half a second later.
- On the name and password keyboards the real keyboard types. The memory card's messages have an engine of their own.
- The cursor is hidden while a movie plays or a level loads (`nothingToPointAt` in `mouse.cpp`).
- To check: `PC_MENU_MOUSE_LOG=1` (or `2`) lists buttons and choices. `--press` takes `FRAME:point=X/Y`, and
  `@MENU+N:...` for N frames after a menu appears (the memory card takes real time, so frame numbers drift).
- `FRAME:sweep` (`@MENU+N:sweep`) points at every button of the top menu, near ones first and then far ones, five updates
  each, and prints `ok` or `FAILED` for each: it must become the current one in one step, with at most one sound, and be
  drawn where it was said to be. `tools/checks.py` sweeps every screen there is (`menus_options`
  and those after it); add a new one there.

## Button prompts

While the keyboard and mouse are in use the menus' hints show keys (`pc/prompts.h`, `prompts.cpp`; the art is drawn by
`keycaps.cpp`). A hint is a picture named after another console's button ("X_button" is A): the texture its sprite
loads is replaced as it is drawn. Texts are changed in `CFont::DrawText`: "Press ACTION to..." names the key bound to
it. With a controller in use they show its buttons
instead (`pad_glyphs.cpp`). The screens about the controller keep its buttons. `button_prompts = off` hides the messages
that only name a button (`pcPromptHidden`, asked in `pumhandler.cpp`). `--prompts` forces a kind; `--prompt-texts FILE` prints what a file's lines become.
The keys are the gold ones of the game's name keyboard, cut from the player's disc at start (`game_keys.cpp`); if they
can't be read, the port's own are drawn.
"F1 SETTINGS" ends the line of hints, drawn by the game with their font (`PCSettingsHint` in `shellManager.cpp`); where
BACK is shown too, CONFIRM and BACK move left to make room (`pcMenuHintShift`).

The pause screen's list of the controller's layout shows the player's keys instead (`kRows` in `prompts.cpp`, by the
row's text); the main menu's, with the picture of the controller, stays, as a preset is chosen there. "PC Settings" on the
pause screen's Preferences page is the port's (`pause_settings.cpp`, `PCSettingsItem` in `shellManager.cpp`): the menu
engine doesn't know of it, so the keys and the pointer are handled before they reach the engine.

## Logs and crashes

`logs\moh_rising_sun.log` in the user folder gets everything written to stderr (`log_file.cpp`); the four runs before are
kept beside it. A crash adds a backtrace and `crash-DATE-TIME.dmp`, and in a player's run a message (`crash.cpp`;
`--crash-test N` tries it). The .exe is a Windows program: `console.cpp` finds the terminal or pipe it was started from.
Debug info is in `moh_rising_sun.debug`; `pc/main/version.h` has the version.

## Cheats and the level select

The settings' Cheats page (`cheats.cpp`, `pc/cheats.h`) only records what was picked. `PCSetCheats` and `PCApplyCheats` in
`Moh3.cpp` act on it between updates and before a level loads; the switches stay on through a restart. The level select leaves the level as the pause screen does and starts the next as the mission map does.

## Starting the game again

At a level's end the original loads its program from the disc over itself, keeping one block of memory. Here the program
starts again in the same process (`inplace_restart.cpp`, as in the Frontline port): it runs on a fiber, which is dropped;
game memory and the game's globals are put back from a copy taken before its static constructors ran; the SDK
(`pc/reboot.h`) and Aurora are reset; and `rebootHost` in `main.cpp` resets what the port keeps about the game. **A module
that keeps a pointer into game memory, a GX texture or a count of the game's updates needs a reset there.**

- `--restart-mode process` starts a new process instead, as the port did at first. It is also the fallback.
- To check it: `--restart-every N:LEVEL,...` changes level over and over. After a restart `--wide-stats` must give the
  same checksums as with `--restart-mode process`, and the log's `restart in place` lines must show memory staying flat.

## Checking that play hasn't changed

`python3 tools/golden.py check DISC` plays the levels headless with a fixed script (about a minute; disc 2's
too if its image is beside disc 1's: its three, and three multiplayer maps) and compares
hashes of game memory and the game's globals, every 50 frames, with those in `tests/golden`. Run it after any change
that shouldn't change play. After one that should, or that adds a member to a game class or a global to game code, run
`record` and say why in the commit.

- The hashes are the same for every build that plays the same: `fingerprint.cpp` counts a pointer by what it points to,
  and `fixed_stack.cpp` gives the game a stack at a fixed address. What is left is memory the game never clears. Where
  that made runs differ, the port clears it (`pc/clear_string.h`).
- To find what differs, `--dump-state FRAME,PREFIX` writes the state from both builds, as the hashes see it.
- In 1_3 the script is on a ladder and never walks; in the other levels it walks, fires, reloads and is shot at.

## Comparing with the original

`tools/original.py` plays the campaign's levels in Dolphin with the original program, a fixed script and a fixed random seed,
and writes a trace: every few updates the random number's state, the scene's counts and every character's position and
state. The port writes the same trace with `--lockstep --level L --parity FILE`, and `compare` shows where the two
part. It needs the decompilation's folder set up for building, since the probe is built with the game's own compiler.
`--draws` (`--parity-draws` in the port) also prints who takes each random number and every function the scripts call,
which leads straight to the cause of a difference. What this found:

- The original's `bool` is four bytes. Ten script built-ins read their argument as `reinterpret_cast<bool *>(args)[1]`,
  a byte of the wrong word here: showing objects, weapons and props from a script always hid them, so in 1_2 and 1_11
  the aircraft never fired. They read the whole word now.
- The original's compiler fuses some products with sums, and in the files it built with `-ffast-math` moves constants
  about. `tools/game_object.py` compiles the game's source by the same rules, which its first lines give. A last bit
  that differed was enough, in 1_7, to change which floor the player stood on, his step's sound and every random number
  after it.
- Its C library's maths round the last bit differently from Windows'. The game gets Newlib's own (`pc/newlib_math.h`),
  and `tools/original.py maths` made the values the unit test checks them with.
- Its `qsort` leaves equal elements in another order than Windows', which decides which of two equal threats a soldier
  faces. The game gets Newlib's `qsort` and `bsearch` too (`pc_newlib_sort`, `game_prelude.h`).
- `cSoundMan::GetSoundEntries` writes past its list of ten for a sound with ten or more variants, into the list that
  follows on the original's stack. The port keeps that layout, and with it the sound the original plays.

Two things depend on the disc's and the sound's timing, and are held still on both sides during a comparison: talking
soldiers' mouths, and sounds that are missing while another bank loads.

One thing differs on purpose outside a comparison. Most of a level's sounds are in banks that the script swaps along the
way, and the original has room for one: it drops the old bank when it asks for the next, and refuses nearly every sound
until that has loaded. A sound of the old bank that is still due isn't heard. In 1_5 that is the car's crash, if the player
has been to the stairs first, and a line of Tanaka's at the end of the ride; the original loses both as well. The port keeps
the last five banks (`pc/main/old_banks.cpp`) and looks in them, the latest first, for a sound that the original would
refuse. Where the game has a more general sound to fall back on (a gunshot without its echo, say), that still comes
first, as in the original. Everything else, the game's own table of banks included, is as it was. The journal in the log names the sounds
that play this way. In a parity run no bank is kept.

`python3 tools/original.py check DISC` (about a minute, no Dolphin or decompilation needed) plays the nine levels in
the port and compares every random number, count, AI state and health with hashes of the original's (`tests/parity`).
All nine are the same for the whole 1500 updates. Positions and angles aren't in it. They are the same to the bit too in
1_11, 1_2, 1_3, 1_4, 1_8 and 1_9; in 1_1, 1_5 and 1_7 a character's position or the player's speed differs in its last
digits, and it isn't known why.
To see whether a scene far into a level is as the original plays it, `record LEVEL --goto UPDATE:X,Y,Z --length N` puts
the player at places instead of playing the script (go through the doorways' triggers, which load the areas), and the
port does the same with `--parity-goto` and `--parity-length`. The trace then has each soldier's team, health, behaviour,
target and head. In 1_5 it showed these to be the original's own:

- Bromley runs past the five soldiers in the underground base without a shot if the player is close behind him: walking in
  sets off his scripted run to the exit (`M05L_11_BromleyExitsUGBase`). With the player further back he stops and fights.
- At the summit the soldier on the skylight stands in the air from the start of the scene, and Bromley appears in the same
  place and hangs there for 1.5 s before he drops: their gags turn gravity and collision off and the animations do the rest.

To compare a fight, `record LEVEL --bot FILE` (and `--parity-bot FILE` in the port) plays a list of commands, and the
trace has each soldier's health, helmet and animation after every hit, each grenade and bullet in flight, and the rounds
in each weapon. The commands, in `parity_trace.cpp`, fill and choose the weapons, hold a soldier at a distance, aim at a
height, set off blasts and set the difficulty. What these runs showed of the original:

- A hit on an arm or leg does half the weapon's damage, on the head three times. A rifle butt does 50, from behind 100.
- A grenade's 240 updates start at the throw, which comes a fixed time after the press: holding the button throws
  farther, and can't cook it. Within 0.8 of the radius a blast kills any soldier it reaches, whatever his health.
- A recording stays with the port only while nothing depends on loading: jump (`put`) into an area that isn't loaded, or
  die, and the original waits for the disc. Mounted guns exist once the player has entered a trigger of their group.

`keep LEVEL --fight FILE` keeps such a run as `tests/parity/fight-LEVEL`, and `check` plays it too. End the list before
the player dies.

After a change to the script or the trace: `record` all levels, then `keep` (disc 2's in a `--work` folder of their own).

## Shaders, start-up checks and releases

- Aurora compiles a pipeline for each combination of drawing state. The port waits for one that isn't ready rather than
  leave the draw out, and compiles all it knows of at start: the user folder's `pipeline_cache.db`, seeded from
  `pc/aurora/initial_pipeline_cache.db`. The log's last lines count the draws that had to wait.
  The wait is where the draw is encoded, on Aurora's render thread (`get_pipeline`), not where it is recorded: the game
  waits for the recording in places where its sound can't run. For the frames that then queue up it waits with the sound
  running (`aurora_wait_for_next_frame`). After drawing something
  new, `python3 tools/pipeline_seed.py RUNS...` adds the pipelines that test runs' user folders have.
- `vc_runtime.cpp` checks for the Visual C++ runtime before the DLLs that need it load, and offers to install it.
- `tools/soak.py` plays levels and menus at random, headless; `--warp N` moves the player about the level.
- `tools/package.py` makes the release zips from a build of a committed tree.
- Sound goes to WASAPI in shared mode (`wasapi_output.cpp`, as in the Frontline port), with SDL's output as the
  fallback. `--audio-output`, `--audio-buffer` and `--audio-stats` choose and measure it. If neither finds a device, the
  WASAPI thread looks for one twice a second (`--audio-gone A-B` pretends there is none for a while).

Script limits the soak test found: a level's guns and soldiers exist only while their area is loaded, and its pool of
message records (4000) fills when areas pile up. The original then reads and writes address 0, ordinary memory on the
GameCube; the port's lookups return nothing instead. Warping gets there; ordinary play hasn't been seen to.

- Quitting: Escape on the first menu (`Single_Multiplayer_selection`), where the game's own B does nothing, shows the
  settings' quit question alone (`askQuitGame`). On the main menu Escape is the game's: it asks about leaving the profile.
- A disc read that fails stops the game with a message (`discReadFailed` in `main.cpp`).
- `--save-after N` puts the player beside the level's first save point (the use key then saves), or saves anyway where
  the level hasn't loaded that area. A save holds the set of loaded areas, which walking through a level's doorways
  changes and moving the player there doesn't: a game saved so may resume without its scenery.
