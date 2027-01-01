#!/usr/bin/env python3
"""Controllers, checked in the game: plays a level with a virtual controller of each kind, headless, and checks from
--player-log that each stick and button did its job; then the menus, where the same presses by the game's own GameCube
pad and by another controller must show the same screens.

    python3 tools/pad_check.py DISC [RUN ...] [--exe EXE] [--out DIR]

DISC is disc 1's image as Windows names it. The controllers are SDL's virtual ones (--press's pad= items): SDL takes them
for the real thing by their USB ids, and their events go the way a real one's do. What this can't show is a real one's
driver, vibration or feel. Four games at a time, about two minutes. Exit code 0 if all pass; each run's output, log and
pictures stay in its folder in DIR (by default in Windows' temporary folder).
"""
import argparse
import concurrent.futures
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

import checks
from checks import Run, winpath

LEVEL = "1_4"  # its rifle can only be reloaded empty, so reloading is tried in 1_3
GAMECUBE_TURN = math.degrees(0.04 * 59.94)  # the C stick all the way, degrees a second (player.cpp)
SECONDS = 1 / 29.97
WAY_IN = [f"{f}:a" for f in range(30, 440, 40)]  # past the messages before the level, by the script's own pad

# The runs see only their virtual controllers: with a real one plugged in, the first push goes to changing between them.
NO_REAL = ["SDL_JOYSTICK_HIDAPI", "SDL_XINPUT_ENABLED", "SDL_JOYSTICK_RAWINPUT", "SDL_DIRECTINPUT_ENABLED",
           "SDL_JOYSTICK_GAMEINPUT", "SDL_JOYSTICK_WGI"]
os.environ.update({name: "0" for name in NO_REAL})
os.environ["WSLENV"] = ":".join(filter(None, [os.environ.get("WSLENV"), *NO_REAL]))

MODERN = [
    (500, 519, "rightx+"), (540, 549, "righty+"), (560, 569, "righty-"),
    (590, 619, "lefty-"), (640, 659, "drift"),
    (670, 673, "south"), (710, 713, "east"), (750, 753, "east"),
    (790, 810, "rt"),
    (950, 989, "lt"), (965, 979, "rightx+"),
    (1010, 1013, "rb"), (1080, 1083, "left"),
    (1150, 1153, "start"), (1190, 1193, "back"), (1220, 1223, "rb"), (1250, 1253, "east"), (1290, 1293, "start"),
    (1340, 1359, "rightx-"),
]


class Log:
    """--player-log: what the player did, by frame."""

    def __init__(self, path):
        self.rows = {}
        for line in path.read_text().splitlines():
            cells = line.split()
            self.rows[int(cells[0])] = [float(c) for c in cells[1:6]] + [int(c) for c in cells[6:]]
        self.frames = sorted(self.rows)

    def at(self, frame, what):
        rows = [f for f in self.frames if f <= frame]
        return self.rows[rows[-1] if rows else self.frames[0]][what]

    def turned(self, first, last, what=3):
        """Degrees turned from before frame `first` to after `last` (3 yaw, 4 pitch)."""
        rows = [self.rows[f][what] for f in self.frames if first - 3 <= f <= last + 4]
        return math.degrees(sum(math.remainder(b - a, math.tau) for a, b in zip(rows, rows[1:])))

    def moved(self, first, last):
        return math.dist(*([self.at(f, i) for i in (0, 1)] for f in (first - 3, last + 4)))

    def rise(self, first, last):
        z = [self.at(f, 2) for f in range(first, last)]
        return max(z) - z[0]

    def crouched(self, frame):
        return self.at(frame, 5)

    def clip(self, frame):
        return self.at(frame, 6)

    def weapon(self, frame):
        return self.at(frame, 7)


def near(value, want, part=0.06):
    return abs(value - want) < part * abs(want)


def modern(log, text, speed=1.5):
    full = GAMECUBE_TURN * speed * 20 * SECONDS
    yield "the right stick turns right at the set speed", near(-log.turned(500, 519), full), log.turned(500, 519)
    down, up = log.turned(540, 549, 4), log.turned(560, 569, 4)
    yield "and looks down, then as far up", abs(down) > 20 and abs(down + up) < 6, (down, up)
    yield "the left stick moves", log.moved(590, 619) > 1, log.moved(590, 619)
    yield "a stick resting off centre does nothing", log.moved(645, 659) < 0.05 and not log.turned(640, 659), None
    yield "the south button jumps", log.rise(668, 700) > 0.3, log.rise(668, 700)
    yield "the east one crouches", log.crouched(735), None
    yield "and stands again", not log.crouched(780), None
    yield "the right trigger fires", log.clip(815) < log.clip(785), (log.clip(785), log.clip(815))
    aimed = -log.turned(965, 979)
    yield "the left trigger aims: the stick turns slower", 0.02 * full < aimed < 0.68 * full, aimed
    yield "the right shoulder changes the weapon", log.weapon(1075) != log.weapon(1005), None
    yield "and the control pad's left changes it back", log.weapon(1145) == log.weapon(1005), None
    yield "after the pause and the settings the game goes on", near(log.turned(1340, 1359), full), log.turned(1340, 1359)


def original(log, text):
    yield "the C stick turns at the GameCube's speed", near(-log.turned(500, 519), GAMECUBE_TURN * 20 * SECONDS, 0.12), \
        log.turned(500, 519)
    yield "the Control Stick moves", log.moved(590, 619) > 1, log.moved(590, 619)
    yield "a stick resting off centre does nothing", log.moved(645, 659) < 0.05, log.moved(645, 659)
    yield "R fires", log.clip(815) < log.clip(785), (log.clip(785), log.clip(815))


def southpaw(log, text):
    yield "the left stick turns", near(-log.turned(500, 519), 1.5 * GAMECUBE_TURN * 20 * SECONDS), log.turned(500, 519)
    yield "the right stick moves", log.moved(590, 619) > 1, log.moved(590, 619)


def mixed(log, text):
    alone, both = -log.turned(500, 519), -log.turned(540, 559)
    yield "the mouse turns further with the stick held", both > alone + 5, (alone, both)
    yield "a key and the stick move together", log.moved(590, 619) > 1, log.moved(590, 619)
    yield "the mouse's button fires while the stick turns", log.clip(690) < log.clip(645), (log.clip(645), log.clip(690))
    yield "the controller crouches", log.crouched(735), None
    yield "and the mouse moving doesn't stand you up", log.crouched(775), None
    yield "the key does", not log.crouched(830), None


def hold(log, text):
    yield "holding the button crouches", log.crouched(540), None
    yield "letting go stands up", not log.crouched(600), None


def reload(log, text):
    fired, after = log.clip(625), log.clip(800)
    yield "the west button reloads", log.clip(550) > fired < after, (log.clip(550), fired, after)


def unplugged(log, text):
    yield "unplugging in play is seen", "the one in use is gone" in text, None
    yield "and pauses the game: a stick plugged in again does nothing", abs(log.turned(620, 639)) < 1, log.turned(620, 639)


def other_stick(script):
    swap = {"rightx": "leftx", "righty": "lefty", "leftx": "rightx", "lefty": "righty"}
    return [(a, b, swap[w[:-1]] + w[-1] if w[:-1] in swap else w) for a, b, w in script]


MIXED = [(500, 519, "rightx+"), (540, 559, "rightx+"), (590, 619, "leftx+"), (650, 690, "righty+"), (710, 713, "east")]
MIXED_KEYS = [f"{f}:mousex=40" for f in range(541, 559, 2)] + ["590-619:key=W", "660-668:key=Mouse1"] + \
    [f"{f}:mousex=5" for f in range(750, 760)] + ["800-803:key=C"]
# name: the controller, settings.ini, the script, the check, more presses
RUNS = {
    "xbox": ("xbox", {}, MODERN, modern),
    "ps5": ("ps5", {}, MODERN, modern),
    "ps4": ("ps4", {}, MODERN, modern),
    "switch": ("switch", {}, MODERN, modern),
    "gamecube": ("gamecube", {}, MODERN, original),
    "original": ("xbox", {"pad_layout": "original"}, MODERN, original),
    "southpaw": ("xbox", {"pad_sticks": "southpaw"}, other_stick(MODERN), southpaw),
    "mixed": ("xbox", {}, MIXED, mixed),
    "hold": ("xbox", {"crouch_mode": "hold"}, [(500, 560, "east")], hold),
    "reload": ("xbox", {}, [(560, 620, "rt"), (700, 703, "west"), (760, 760, "drift")], reload),
    "unplugged": ("xbox", {}, [(500, 519, "rightx+"), (560, 560, "detach"), (590, 590, "attach:xbox"),
                               (620, 639, "rightx+")], unplugged),
}


def write_png(ppm, png):
    """A PPM picture as a PNG, half its size if it is large."""
    data = ppm.read_bytes()
    head = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    width, height = int(head[1]), int(head[2])
    rows = b"".join(b"\0" + data[head.end() + y * width * 3:head.end() + (y + 1) * width * 3] for y in range(height))
    chunk = lambda kind, body: struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))  # noqa: E731
    png.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                    chunk(b"IDAT", zlib.compress(rows, 1)) + chunk(b"IEND", b""))


def pictures(folder, wanted=None):
    """The dumped frames as PNGs, and each one's pixels, thinned."""
    shots = {}
    for ppm in sorted(folder.glob("*.ppm")):
        frame = int(re.search(r"(\d+)\.ppm$", ppm.name)[1])
        if wanted is None or frame in wanted:
            shots[frame] = ppm.read_bytes()[20:][::97]
            write_png(ppm, folder / f"frame_{frame}.png")
        ppm.unlink()
    return shots


def play(args, name):
    kind, settings, script, check = RUNS[name]
    presses = WAY_IN + [f"60:pad=attach:{kind}"] + [f"{a}-{b}:pad={what}" for a, b, what in script]
    presses += MIXED_KEYS if name == "mixed" else []
    out = args.out / name

    def prepare(run):
        (run.user / "settings.ini").write_text("".join(f"{k} = {v}\n" for k, v in settings.items()))

    run = Run(args, name, "--level", "1_3" if name == "reload" else LEVEL, "--player-log", winpath(out) + "\\player.log", "--dump-frames", winpath(out),
              "--dump-every", "30", "--ui-dump", winpath(out), "--press", ",".join(presses),
              frames=max(b for _, b, _ in script) + (140 if name == "mixed" else 40), prepare=prepare)
    pictures(out, {960, 1170, 1200, 1230, 1260})
    yield "the game ends well", run.code == 0 and not run.crashed(), run.code
    log = Log(out / "player.log")
    yield from check(log, run.text)


# The game's own pad's names, and the buttons in their places.
RAW = {"a": "south", "b": "east", "x": "west", "y": "north", "z": "rb", "l": "lt", "r": "rt", "start": "start",
       "up": "up", "down": "down", "left": "left", "right": "right",
       "forward": "lefty-", "back": "lefty+", "strafeleft": "leftx-", "straferight": "leftx+"}
STEP = 40  # frames from press to press
MENUS = {
    "menu_main": ("", "a down up right left a down down a b right down a down a b"),
    "menu_sticks": ("", "a back forward straferight strafeleft a back back a b straferight back a back a b"),
    "menu_pause": (LEVEL, "start right right right left left right down down up right left b start"),
}


def menu(args, name):
    level, words = MENUS[name][0], MENUS[name][1].split()
    begin = 525 if level else 925  # so that a picture comes just before the next press, when the screen has settled
    shots, codes = {}, []
    for pad in ("raw", "xbox"):
        presses = WAY_IN[:] if level else [f"{f}:start" for f in range(200, 900, 100)]
        if pad == "raw":
            presses += [f"{begin + STEP * i}:{word}" for i, word in enumerate(words)]
        else:
            presses += [f"60:pad=attach:{pad}"]
            presses += [f"{begin + STEP * i}-{begin + STEP * i + 5}:pad={RAW[word]}" for i, word in enumerate(words)]
        folder = args.out / f"{name}_{pad}"
        run = Run(args, folder.name, *(("--level", level) if level else ()), "--dump-frames", winpath(folder),
                  "--dump-every", str(STEP), "--prompts", "gamecube", "--press", ",".join(presses), frames=begin + STEP * (len(words) + 1))
        codes.append(run.code)
        shots[pad] = {f: s for f, s in pictures(folder).items() if f >= begin}
    yield "the games end well", codes == [0, 0], codes
    apart = {f: sum(abs(a - b) for a, b in zip(s, shots["xbox"].get(f, b""))) / len(s) for f, s in shots["raw"].items()}
    worst = max(apart, key=apart.get)
    yield "every screen is the same", apart[worst] < 3, f"frame {worst} is {apart[worst]:.1f} apart"
    yield "the presses change the screen", len(set(shots["raw"].values())) > len(words) / 3, len(set(shots["raw"].values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("disc")
    parser.add_argument("runs", nargs="*", metavar="RUN", help=" ".join([*RUNS, *MENUS]))
    parser.add_argument("--exe", type=Path, default=checks.ROOT / "build/windows/moh-rising-sun/moh_rising_sun.exe")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.exe = args.exe.resolve()
    names = args.runs or [*RUNS, *MENUS]
    unknown = set(names) - {*RUNS, *MENUS}
    if unknown:
        parser.error("no such run: " + ", ".join(sorted(unknown)))
    if args.out is None:
        temp = subprocess.check_output(["cmd.exe", "/c", "echo %TEMP%"], text=True, cwd="/mnt/c").strip()
        args.out = Path(subprocess.check_output(["wslpath", "-u", temp], text=True).strip())
    args.out = Path(tempfile.mkdtemp(prefix="mohrs-pads-", dir=args.out))

    def one(name):
        try:
            return list((menu if name in MENUS else play)(args, name))
        except (OSError, ValueError, IndexError, KeyError) as error:
            return [("the run can be read", False, repr(error))]

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for name, results in zip(names, pool.map(one, names)):
            bad = [f"{what} ({found})" for what, good, found in results if not good]
            failed += len(bad)
            print(f"{name:12} " + ("FAILED: " + "; ".join(bad) if bad else f"ok, {len(results)} checks"), flush=True)
    print(f"{args.out}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
