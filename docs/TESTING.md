# Testing

`DISC` below is your image of disc 1, as Windows names it (`C:\...\disc 1.iso`). Every script's `--help` says more.
With disc 2's image beside it, its levels are tested too. Everything runs headless; nothing here opens a window or makes a sound. Don't rebuild while one runs.

| Check | What it covers | Time | Needs |
|---|---|---|---|
| `ctest --test-dir build/windows` (from Windows, or WSL with Windows programs allowed) | The SDK the game calls: files, sound, memory cards, timing, drawing, maths. Run it alone: some tests time themselves against the clock. | 20 s | a build |
| `python3 -m unittest discover -s tests` | The Python tools, the documents' links, the release folder | 5 s | nothing; more with a build |
| `python3 tools/golden.py check DISC` | Play is unchanged: hashes of game memory in each level | 1 min | the disc |
| `python3 tools/original.py check DISC` | Play is as the original program's, from traces kept in `tests/parity`; fights too | 1 min | the disc |
| `python3 tools/checks.py DISC` | The campaign won from end to end over both discs, the nine multiplayer maps, memory over many level changes, every menu by mouse, shots against the crosshair, bad discs and files | 4 min | the disc |
| `python3 tools/pad_check.py DISC` | Controllers: a virtual one of each kind plays a level, each stick and button checked; unplugging; the same menus as with the game's own pad | 2 min | the disc |
| `python3 tools/soak.py --disc DISC` | Random play, for crashes | as asked | the disc |
| `python3 tools/weapon_sweep.py DISC` | Every weapon of every level, fired, reloaded, aimed and swung: whether it moves between updates | 5 min, or name levels | the disc |
| `python3 tools/vararg_check.py`, `python3 tools/proto_check.py` | Calls that pass a wrong type, which 64-bit Windows wouldn't forgive | 1 min | the game source |

## Which to run

- A change to the SDK (`pc/sdk`): `ctest`, `golden.py`.
- A change to the game's source (`pc/patches`) or the compiler's flags: `golden.py`, `original.py`, `vararg_check.py`,
  `proto_check.py`, then `soak.py` with a few seeds.
- Menus, settings, discs, restarts: `checks.py`.
- Input, or the prompts: `pad_check.py`, and `checks.py` with `aim` and `pause`.
- Before a release: all of them; see [RELEASE_CHECKLIST.md](../RELEASE_CHECKLIST.md).

A change that is meant to alter play needs `golden.py record`, with the reason in the commit. `original.py check` should
still pass.

Recording from the original again needs Dolphin and the decomp's own tools:
[PORTING.md](PORTING.md#comparing-with-the-original).

## Animation in fights

`tools/original.py record L --fight --length 9000 --every 4` and the port's `--parity FILE --parity-fight --lockstep --level L
--parity-length 9000 --parity-every 4` play the same fights: the player stands before each enemy for 90 updates, then shoots
at its chest, legs or head, throws a grenade or strikes, and watches it fall. Every 4 updates there is a line for each
animated object within 15 m: animation, place, pose, face and hits taken. The two stay the same to a few millimetres for
900 to 4000 updates; then rounding parts them, or the areas' loading, which takes no time in lockstep. After that compare
numbers, not lines.

## Hit boxes

With `--rays` after `record L` (the port: `--parity-rays`), the player visits every trigger and enemy, and at each stop a
grid of 192 rays goes through each soldier near him, the scenery and the objects. A line has the sum of the hits'
distances and a letter for each ray: the part of the body, the surface or the object hit. Up to where the two runs part,
every letter must be the same.

`--shots` (`--parity-shots`) fires bullets of every weapon over the view as well and records every bullet, the enemies' too:
who fired it, from where and which way, what it hit, where, the health left and the random generator after. Each stop also has
the player's own volume and, for a soldier stood around him, whom a blow would reach. `--crouch` and `--lean` (`--parity-crouch`,
`--parity-lean`) do a tour in that stance. Past 60 m the original may still be loading an area in the first second after a stop,
and a bullet flies on there.

## What no script covers

How it sounds, how it feels with a mouse, full screen on a real display, a level played to its real end.
