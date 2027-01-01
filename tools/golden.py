#!/usr/bin/env python3
"""Golden fingerprints: play the levels in lockstep with a fixed script and check that game state hasn't changed.

    python3 tools/golden.py record DISC [--exe EXE] [--levels 1_1,1_4]
    python3 tools/golden.py check  DISC [the same options]

DISC is the image of disc 1 as Windows names it. With disc 2's beside it, that one's levels are played too. Each level
is played headless for FRAMES frames: the opening skipped, then walking, turning, firing, reloading, crouching, jumping,
aiming, melee and a grenade, and at the end a change of level in place (not on the multiplayer maps).
tests/golden/LEVEL.txt holds a hash of game memory and one of the game's globals every 50 frames (--fingerprint), nothing
of the game's. A change to the port that isn't meant to change play must leave them the same; one that is, or that adds a
variable to a game class or a global to game code, needs `record`, with the reason in the commit.

Where a level differs, `check` names the first frame, and --dump-state writes that frame's state from both builds to
compare. Exit code 0 if all are the same.

What is left of a pointer in memory used again can pass for one into the program (pc/main/fingerprint.cpp), at perhaps one
address in a hundred of those Windows loads it at. So a level that differs is played again from a copy of the program, which
gets an address of its own, and is the same if that run is.
"""

import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GOLDEN = os.path.join(ROOT, "tests", "golden")
LEVELS = ["1_1", "1_11", "1_2", "1_3", "1_4", "1_5"]
SECOND = ["1_7", "1_8", "1_9", "2_1", "2_5", "2_9"]  # disc 2's: its campaign, and three of the multiplayer maps
FRAMES = 2400
CHANGE = 2000  # the next level starts here, in the same process


def second_disc(disc):
    """Whether disc 2's image is beside disc 1's, where the game looks for it."""
    there = subprocess.check_output(["wslpath", "-u", disc], text=True).strip()
    folder, name = os.path.split(there)
    other = re.sub(r"(?i)(dis[ck][ _-]*)1", r"\g<1>2", name)
    return other != name and os.path.isfile(os.path.join(folder, other))


def script():
    presses = ["%d:a" % f for f in range(30, 700, 40)]
    for at in range(720, CHANGE, 320):
        presses += ["%d-%d:forward" % (at, at + 90), "%d-%d:lookright" % (at + 60, at + 85), "%d-%d:r" % (at + 100, at + 115),
                    "%d:key=R" % (at + 125), "%d-%d:strafeleft" % (at + 160, at + 190), "%d:key=C" % (at + 195),
                    "%d:key=Space" % (at + 215), "%d-%d:key=Mouse2" % (at + 230, at + 250), "%d:mousex=-300" % (at + 240),
                    "%d:key=Q" % (at + 262), "%d:key=F" % (at + 285)]
    return ",".join(presses)


def play(exe, disc, runs, level):
    out = os.path.join(runs, level)
    os.makedirs(out, exist_ok=True)
    windows = subprocess.check_output(["wslpath", "-w", out], text=True).strip()
    prints = os.path.join(out, "fingerprint.txt")
    order = LEVELS if level in LEVELS else SECOND[:3]
    after = order[(order.index(level) + 1) % len(order)].split("_")[1] if level in order else ""
    change = ["--restart-every", "%d:%s" % (CHANGE, after)] if after else []
    with open(os.path.join(out, "log.txt"), "wb") as log:
        code = subprocess.call(
            [exe, "--headless", "--lockstep", "--user", windows + "\\user", "--level", level, "--press", script(),
             "--exit-after", str(FRAMES), *change, "--fingerprint",
             windows + "\\fingerprint.txt", disc], stdout=log, stderr=log, timeout=300)
    lines = open(prints).read().splitlines() if os.path.exists(prints) else []
    # frame, everything, game memory, globals
    return code, [" ".join([f[0], f[2], f[3]]) for f in (line.split() for line in lines)]


def elsewhere(args, runs, level):
    """Plays the level from a copy of the program: Windows loads each file at an address of its own."""
    folder = os.path.join(runs, level + "-again", "program")
    shutil.copytree(os.path.dirname(args.exe), folder)
    try:
        return play(os.path.join(folder, os.path.basename(args.exe)), args.disc, os.path.join(runs, level + "-again"), level)
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", choices=["record", "check"])
    parser.add_argument("disc")
    parser.add_argument("--exe", default=os.path.join(ROOT, "build/windows/moh-rising-sun/moh_rising_sun.exe"))
    parser.add_argument("--levels")
    args = parser.parse_args()
    if args.levels is None:
        args.levels = ",".join(LEVELS + (SECOND if second_disc(args.disc) else []))
    temp = subprocess.check_output(["cmd.exe", "/c", "echo %TEMP%"], text=True, cwd="/mnt/c").strip()
    temp = subprocess.check_output(["wslpath", temp], text=True).strip()
    runs = os.path.join(temp, "mohrs", "golden-%s-%d" % (time.strftime("%H%M%S"), os.getpid()))
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        for level, future in [(v, pool.submit(play, args.exe, args.disc, runs, v)) for v in args.levels.split(",")]:
            code, got = future.result()
            path = os.path.join(GOLDEN, level + ".txt")
            if code != 0 or len(got) != FRAMES // 50:
                print("%-5s exit %d, %d fingerprints: %s" % (level, code, len(got), os.path.join(runs, level)))
                failed += 1
            elif args.what == "record":
                os.makedirs(GOLDEN, exist_ok=True)
                open(path, "w").write("\n".join(got) + "\n")
                print("%-5s recorded, %d fingerprints" % (level, len(got)))
            else:
                want = open(path).read().splitlines()
                at = next((i for i in range(max(len(got), len(want))) if got[i:i + 1] != want[i:i + 1]), None)
                if at is None:
                    print("%-5s the same" % level)
                elif elsewhere(args, runs, level) == (0, want):
                    print("%-5s the same in a second run, loaded at another address; the first differed from frame %s"
                          % (level, got[at].split()[0]))
                else:
                    failed += 1
                    a, b = (x[at].split() if at < len(x) else ["", "", ""] for x in (want, got))
                    print("%-5s DIFFERS from frame %s: %s%s" % (level, b[0] or a[0], "game memory " * (a[1] != b[1]),
                                                               "globals" * (a[2] != b[2])))
            sys.stdout.flush()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
