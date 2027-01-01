# Testing

`DISC` below is your image of disc 1, as Windows names it (`C:\...\disc 1.iso`). Every script's `--help` says more.
With disc 2's image beside it, its levels are tested too. Everything runs headless; nothing here opens a window or makes a sound. Don't rebuild while one runs.

| Check | What it covers | Time | Needs |
|---|---|---|---|
| `ctest --test-dir build/windows` (from Windows, or WSL with Windows programs allowed) | The SDK the game calls: files, sound, memory cards, timing, drawing, maths. Run it alone: some tests time themselves against the clock. | 20 s | a build |
| `python3 -m unittest discover -s tests` | The Python tools, the documents' links, the release folder | 5 s | nothing; more with a build |
| `python3 tools/golden.py check DISC` | Play is unchanged: hashes of game memory in each level | 1 min | the disc |
| `python3 tools/original.py check DISC` | Play is as the original program's, from traces kept in `tests/parity` | 30 s | the disc |
| `python3 tools/checks.py DISC` | The campaign won from end to end over both discs, the nine multiplayer maps, memory over many level changes, every menu by mouse, `allies_stay`, bad discs and files | 4 min | the disc |
| `python3 tools/soak.py --disc DISC` | Random play, for crashes | as asked | the disc |
| `python3 tools/weapon_sweep.py DISC` | Every weapon of every level, fired, reloaded, aimed and swung: whether it moves between updates | 5 min, or name levels | the disc |
| `python3 tools/vararg_check.py`, `python3 tools/proto_check.py` | Calls that pass a wrong type, which 64-bit Windows wouldn't forgive | 1 min | the game source |

## Which to run

- A change to the SDK (`pc/sdk`): `ctest`, `golden.py`.
- A change to the game's source (`pc/patches`) or the compiler's flags: `golden.py`, `original.py`, `vararg_check.py`,
  `proto_check.py`, then `soak.py` with a few seeds.
- Menus, settings, discs, restarts: `checks.py`.
- Before a release: all of them; see [RELEASE_CHECKLIST.md](../RELEASE_CHECKLIST.md).

A change that is meant to alter play needs `golden.py record`, with the reason in the commit. `original.py check` should
still pass.

Recording from the original again needs Dolphin and the decomp's own tools:
[PORTING.md](PORTING.md#comparing-with-the-original).

## What no script covers

How it sounds, how it feels with a mouse, full screen on a real display, a level played to its real end.
