#!/usr/bin/env python3
"""Checks of the whole game that play it for real, headless: run them before a release, or after a change they cover.

    python3 tools/checks.py DISC [CHECK ...] [--exe EXE] [--out DIR]

DISC is disc 1's image as Windows names it. The checks (all of them by default, three at a time, about two minutes):

  campaign   wins each level in turn, from 1_1, in one process, pressing through the screens between; must reach every
             level and come back to the main menu. Without disc 2's image beside disc 1's: disc 1's levels
  disc2      wins disc 1's last level with no disc 2 to be found: must ask for it
  multiplayer  a match on each multiplayer map (they are on disc 2), alone, one of them chosen in the menus
  restarts   changes level every 700 frames; once every level has been played, private bytes, graphics memory, heap
             bytes and handles must stay flat
  menus      walks the front end from the title with the mouse alone; each screen must come up and the pointer choose
             what it is on
  badinput   a disc image cut short, one that isn't one, one another program holds, a missing one; a window too large;
             folders that can't be written; a damaged pipeline cache: a message, never a crash

Every check has a folder of its own in DIR, a Windows folder for speed (by default in Windows' temporary folder), with
the game's output. Exit code 0 if all pass.
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import golden

ROOT = Path(__file__).resolve().parents[1]
LEVELS = golden.LEVELS
SECOND = ["1_7", "1_8", "1_9"]  # on disc 2
USAGE = re.compile(r"restart in place (\d+): private (\d+) bytes, (\d+) handles, graphics memory (\d+) bytes; "
                   r"heaps: (\d+) bytes in (\d+) blocks")


def winpath(path):
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


class Run:
    """One game, to its end. Its exit code, what it printed, its folder."""

    def __init__(self, args, name, *options, frames=600, disc=None, prepare=None, seconds=170, env=None):
        self.folder = args.out / name
        self.user = self.folder / "user"
        self.user.mkdir(parents=True)
        if prepare:
            prepare(self)
        command = [str(args.exe), "--headless", "--lockstep", "--user", winpath(self.user), "--exit-after", str(frames),
                   *options, disc or args.disc]
        try:
            done = subprocess.run(command, cwd=args.exe.parent, capture_output=True, timeout=seconds,
                                  env=env)
            self.code, self.text = done.returncode, (done.stdout + done.stderr).decode(errors="replace")
        except subprocess.TimeoutExpired as late:
            self.code, self.text = "timeout", ((late.stdout or b"") + (late.stderr or b"")).decode(errors="replace")
        (self.folder / "output.txt").write_text(self.text)

    def crashed(self):
        return "crash dump:" in self.text or "backtrace:" in self.text


def menu_log():
    """The environment in which the game prints every menu that comes up."""
    return dict(os.environ, PC_MENU_MOUSE_LOG="1", WSLENV=os.environ.get("WSLENV", "") + ":PC_MENU_MOUSE_LOG")


def presses(first, last, gap, key="a"):
    return ",".join(f"{f}:{key}" for f in range(first, last, gap))


def winning(frames):
    # A goes on from most screens; the mouse answers the two where A would go round in circles. Far enough apart for
    # Windows' longest command line, 32767 characters.
    gap = max(40, frames // 400)
    script = "@ProfileNameEntry+20:key=Enter,@ProfileNameEntry+300:key=Enter," + presses(30, frames, gap)
    for frame in range(38, frames, gap):
        script += (f",{frame}:point=268/162,{frame + 3}:key=Mouse1"      # Continue Without Saving Profile
                   f",{frame + 15}:point=140/296,{frame + 18}:key=Mouse1")  # Overwrite File
    return "--win-after", "300", "--press", script


def campaign(args):
    both = golden.second_disc(args.disc)
    levels = LEVELS + (SECOND if both else [])
    frames = 16000
    run = Run(args, "campaign", "--level", levels[0], *winning(frames), frames=frames, env=menu_log())
    won = re.findall(r"--win-after: winning level (\w+)", run.text)
    in_order = list(dict.fromkeys(won))
    yield "every level won in turn", in_order == levels, " ".join(in_order)
    if both:
        yield "then the main menu", "menu: MainMenu.fng" in run.text.partition("winning level 1_9")[2], "MainMenu"
    yield "no crash", run.code == 0 and not run.crashed(), f"exit {run.code}"


def disc2(args):
    run = Run(args, "disc2", "--level", "1_5", "--disc2", winpath(args.out) + "\\missing.iso", *winning(4000), frames=4000)
    yield "asks for disc 2", "is on disc 2" in run.text.rpartition("--win-after: winning")[2], "its message"
    yield "no crash", run.code == 0 and not run.crashed(), f"exit {run.code}"


def multiplayer(args):
    if not golden.second_disc(args.disc):
        yield "skipped", True, "disc 2's image isn't beside disc 1's"
        return
    play = presses(30, 700, 40) + ",800-900:forward,920-940:r,960-990:lookright,1000-1100:forward"
    # The title, Multiplayer, A to join, X when ready, the options as they are, Start Game.
    route = (presses(200, 460, 60) + ",@Single_Multiplayer_selection+40:point=320/248"
             ",@Single_Multiplayer_selection+44:key=Mouse1,1000:a,1100:x,1130:key=X,1300:a,1450:a,1600:a"
             ",@MPGameOptions+110:point=134/332,@MPGameOptions+114:key=Mouse1,2300-2380:forward")

    def match(n):
        name, frames = (f"map_2_{n}", 1200) if n else ("map_from_the_menus", 3000)
        options = ("--level", f"2_{n}", "--press", play) if n else ("--press", route)
        pictures = args.out / name / "user"
        run = Run(args, name, *options, "--dump-frames", winpath(args.out) + f"\\{name}\\user\\pictures", "--dump-every",
                  str(frames - 100), frames=frames)
        last = max(pictures.glob("pictures/*.ppm"), default=None)
        colours = len(set(zip(*[iter(last.read_bytes()[15:])] * 3))) if last else 0
        started = n or "the game's program starts again" in run.text
        good = run.code == 0 and not run.crashed() and started and colours > 200
        return f"map {n}" if n else "a match from the menus", good, f"exit {run.code}, a picture of {colours} colours"

    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        yield from pool.map(match, range(10))


def restarts(args):
    run = Run(args, "restarts", "--level", LEVELS[0], "--restart-every", "700:11,2,3,4,5,1", frames=22000)
    rows = [tuple(map(int, m.groups())) for m in USAGE.finditer(run.text)]
    yield "runs to its end", run.code == 0 and not run.crashed(), f"exit {run.code}"
    settled = rows[6:]
    yield "enough level changes", len(settled) >= 8, f"{len(rows)} of them"
    if len(settled) < 8:
        return
    # Levels differ, so the first half's highest is compared with the second half's.
    half = len(settled) // 2
    for name, column, bound in (("private bytes", 1, 16 << 20), ("handles", 2, 10), ("graphics bytes", 3, 16 << 20),
                                ("heap bytes", 4, 1 << 20)):
        grown = max(r[column] for r in settled[half:]) - max(r[column] for r in settled[:half])
        yield f"{name} flat", grown <= bound, f"{grown:+d}, at most {bound}"


def menus(args):
    """With the mouse alone, from the title to a new profile and through the main menu's screens."""
    route, reached = [], ["Single_Multiplayer_selection", "ProfileNameEntry", "SaveNewProfile", "MainMenu"]

    def at(menu, wait, *steps):
        for step in steps:
            route.append(f"@{menu}+{wait}:{step}")
            wait += 6
        return wait

    def click(menu, wait, x, y):
        return at(menu, wait, f"point={x}/{y}", "key=Mouse1")

    route.append(presses(200, 460, 60))  # past the logos and the title
    click("Single_Multiplayer_selection", 40, 320, 150)
    # The keyboard: one letter, then SEND.
    click("ProfileNameEntry", 60, 470, 192)
    click("ProfileNameEntry", 90, 546, 246)
    for wait in (60, 160):  # CONFIRM, then the message after saving
        click("SaveNewProfile", wait, 300, 420)
    # Every item of the main menu in turn, then empty space, which must choose nothing.
    items = {"Load Game button": (320, 182), "Options tab": (320, 238), "Medals tab": (320, 272),
             "Credits button": (320, 307), "Missions tab": (320, 150)}
    wait = 60
    for x, y in items.values():
        wait = at("MainMenu", wait, f"point={x}/{y}") + 14
    at("MainMenu", wait, "point=20/60")
    click("MainMenu", wait + 40, 320, 150)     # Missions: the map
    click("Map_overlay", 60, 60, 380)          # its empty sea: nothing
    click("Map_overlay", 160, 522, 204)        # the first mission's marker
    script = ",".join(route)
    run = Run(args, "menus", "--press", script, frames=3600, env=menu_log())
    yield "no crash", run.code == 0 and not run.crashed(), f"exit {run.code}"
    came = re.findall(r"^menu: (\w+)\.fng", run.text, re.M)
    missing = [m for m in reached if m not in came]
    yield "every screen came up", not missing, "missing: " + " ".join(missing) if missing else " ".join(reached)
    main = run.text[run.text.find("menu: MainMenu.fng"):]
    chosen = re.findall(r"menu: the pointer chooses (.+)", main[:main.find("menu: Map_overlay.fng")])
    yield "the pointer chooses each item", [c.strip() for c in chosen] == list(items), ", ".join(chosen)
    # The empty click comes 100 updates before the marker's.
    clicks = re.findall(r"menu: click at (\d+),(\d+): key (\d+)", main)
    empty = [k for x, y, k in clicks if (x, y) == ("60", "380")]
    yield "a click on the map's sea does nothing", empty == ["0"], f"key {' '.join(empty)}"
    yield "the marker opens the mission", "menu: Level01.fng" in main, "Level01"


def badinput(args):
    iso = subprocess.check_output(["wslpath", "-u", args.disc], text=True).strip()

    def case(name, wanted, *options, code=2, **more):
        run = Run(args, name, *options, seconds=60, **more)
        good = (run.code == code if code is not None else run.code != "timeout") and wanted in run.text and not run.crashed()
        return name.replace("_", " "), good, f"exit {run.code}"

    cut = args.out / "cut.iso"
    with open(iso, "rb") as f:
        cut.write_bytes(f.read(100 << 20))
    yield case("a_disc_cut_short", "can't read", "--level", "1_1", disc=winpath(cut), frames=3000)
    cut.unlink()
    no_disc = args.out / "not a disc.iso"
    no_disc.write_text("hello")
    yield case("not_a_disc", "isn't a disc image", disc=winpath(no_disc))
    yield case("a_missing_disc", "can't find the disc image", disc=winpath(args.out) + "\\missing.iso")
    held = args.out / "held.iso"
    with open(iso, "rb") as f:
        held.write_bytes(f.read(1 << 20))
    holder = subprocess.Popen(["powershell.exe", "-NoProfile", "-Command",
                               "$f=[IO.File]::Open('%s','Open','Read','None'); 'held'; Start-Sleep 20; $f.Close()"
                               % winpath(held)], stdout=subprocess.PIPE)
    holder.stdout.readline()
    yield case("a_disc_another_program_holds", "can't open the disc image", disc=winpath(held))
    holder.kill()
    yield case("a_window_too_large", "--size", "--size", "100000x100000")

    def file_in_the_way(run):
        (run.folder / "file").write_text("x")
    yield case("frames_folder_that_cant_be_made", "--dump-frames: can't make", "--dump-frames",
               winpath(args.out) + "\\frames_folder_that_cant_be_made\\file\\frames", prepare=file_in_the_way, code=None)

    first = Run(args, "a_pipeline_cache", "--level", "1_1", frames=700)
    cache = first.user / "pipeline_cache.db"
    if first.code != 0 or not cache.is_file():
        yield "a damaged pipeline cache", False, f"no cache to damage (exit {first.code})"
        return
    db = sqlite3.connect(cache)
    rows = db.execute("SELECT rowid, hash, config FROM pipeline_cache WHERE length(config) > 64").fetchall()
    for row, key, config in rows:
        # Under another key, as rows the shipped cache lacks: it would mend the others.
        bad = bytes(b ^ 0xFF if i >= 16 and (i - 16) % 7 == 0 else b for i, b in enumerate(config))
        db.execute("UPDATE pipeline_cache SET config = ?, hash = ? WHERE rowid = ?", (bad, key ^ 0x5A5A, row))
    db.commit()
    db.close()
    name, good, how = case("a_damaged_pipeline_cache", "", "--level", "1_1", frames=700, code=0,
                           prepare=lambda run: shutil.copy(cache, run.user))
    yield name, good, f"{how}, {len(rows)} rows damaged"


CHECKS = {"campaign": campaign, "disc2": disc2, "multiplayer": multiplayer, "restarts": restarts, "menus": menus, "badinput": badinput}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("disc")
    parser.add_argument("checks", nargs="*", metavar="CHECK", help=", ".join(CHECKS))
    parser.add_argument("--exe", type=Path, default=ROOT / "build/windows/moh-rising-sun/moh_rising_sun.exe")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    unknown = set(args.checks) - set(CHECKS)
    if unknown:
        parser.error("no such check: " + ", ".join(sorted(unknown)))
    args.exe = args.exe.resolve()
    if args.out is None:
        temp = subprocess.check_output(["cmd.exe", "/c", "echo %TEMP%"], text=True, cwd="/mnt/c").strip()
        args.out = Path(subprocess.check_output(["wslpath", "-u", temp], text=True).strip())
    args.out = Path(tempfile.mkdtemp(prefix="mohrs-checks-", dir=args.out))

    def one(name):
        start = time.time()
        return name, list(CHECKS[name](args)), time.time() - start

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        for name, results, seconds in pool.map(one, args.checks or CHECKS):
            print(f"{name} ({seconds:.0f} s)")
            for what, good, how in results:
                failed += not good
                print(f"  {'ok  ' if good else 'FAIL'} {what}: {how}")
    print(f"{failed} failed; the games' output is in {args.out}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
