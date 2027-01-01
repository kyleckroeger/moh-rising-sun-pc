#!/usr/bin/env python3
"""Checks of the whole game that play it for real, headless: run them before a release, or after a change they cover.

    python3 tools/checks.py DISC [CHECK ...] [--exe EXE] [--out DIR]

DISC is disc 1's image as Windows names it. The checks (all of them by default, three at a time, about four minutes):

  campaign   wins each level in turn, from 1_1, in one process, pressing through the screens between; must reach every
             level and come back to the main menu. Without disc 2's image beside disc 1's: disc 1's levels
  disc2      wins disc 1's last level with no disc 2 to be found: must ask for it
  multiplayer  a match on each multiplayer map (they are on disc 2), alone, one of them chosen in the menus
  restarts   changes level every 700 frames; once every level has been played, private bytes, graphics memory, heap
             bytes and handles must stay flat
  menus      walks the front end from the title with the mouse alone; each screen must come up and the pointer choose
             what it is on
  menus_options  the options' screens, with the mouse alone: the pointer goes over every item of each ("sweep"), which must
             become the current one in one step, with one sound at most; a list of values must take one; clicks go on
             and back. So too:
  menus_missions  the map and every mission's screen, all unlocked by password, medals, saved games, choosing a profile
  menus_multiplayer  a player's profile, a match's options and characters
  pause      the pause screen. A click on a tab must open its page and none between, one on a slider take it there in one
             press
  pause_multiplayer  the same in a match
  saving     a level's save point, over an earlier save too, and loading from the pause screen
  ends       the screens after a mission and after a match
  aim        shots while the mouse turns the view, with frames between updates: they must go where the crosshair was shown
  badinput   a disc image cut short, one that isn't one, one another program holds, a missing one; a window too large;
             folders that can't be written; a damaged pipeline cache: a message, never a crash

Every check has a folder of its own in DIR, a Windows folder for speed (by default in Windows' temporary folder), with
the game's output. Exit code 0 if all pass.
"""
import argparse
import concurrent.futures
import math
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


def tabs(args, name, level, pages, clicks, more=""):
    """Clicks on the pause screen's tabs, 50 frames apart; the pages that opened, without those of the previews."""
    script = presses(30, 440, 40) + ",600:key=Escape"
    for n, (x, _) in enumerate(clicks):
        script += f",{660 + 50 * n}:point={x}/84,{661 + 50 * n}:key=Mouse1"
    run = Run(args, name, "--level", level, "--press", script + more, frames=1200, env=menu_log())
    text = run.text.partition("menu: click at")[2]
    opened = [m for m in re.findall(r"^menu: (\w+)\.fng", text, re.M) if m in pages]
    opened = [m for m, before in zip(opened, [None] + opened) if m != before]
    return run, opened, [pages[page] for _, page in clicks]


TITLE = ["200:key=Enter", "260:key=Enter", "320:key=Enter", "380:key=Enter", "440:key=Enter"]  # past the logos and the title
LEVEL = [f"{f}:a" for f in range(30, 390, 40)]  # past a level's opening


def click(menu, wait, *places, gap=8):
    """Clicks at places (x, y) of the 640x448 screen, the first `wait` frames after a menu first appears."""
    steps = []
    for n, (x, y) in enumerate(places):
        steps += [f"@{menu}+{wait + n * gap}:point={x}/{y}", f"@{menu}+{wait + n * gap + 2}:key=Mouse1"]
    return steps


def sweep(menu, wait=45, at=None):
    return [f"@{at or menu}+{wait}:sweep"]


def back(menu, wait):
    return [f"@{menu}+{wait}:key=Mouse2"]


def typed(menu, wait, text):
    """A word clicked on the large keyboard, then SEND."""
    rows = {"1234567890": (64, 88, 53), "QWERTYUIOP": (90, 138, 53), "ASDFGHJKL@": (108, 193, 52), "ZXCVBNM.": (138, 244, 51)}
    places = [(left + step * row.index(c), y) for c in text for row, (left, y, step) in rows.items() if c in row]
    return click(menu, wait, *places, (546, 246))


NEW_PROFILE = TITLE + click("Single_Multiplayer_selection", 40, (320, 150)) + typed("ProfileNameEntry", 60, "K") + \
    click("SaveNewProfile", 60, (320, 265)) + click("SaveNewProfile", 160, (300, 420))


def swept(args, name, steps, screens, *options, frames, wanted=()):
    """Runs steps; every screen of `screens` must have been swept without a fault, with that many items, and every pattern
    of `wanted` printed."""
    run = Run(args, name, *options, "--press", ",".join(steps), frames=frames, env=menu_log())
    yield "no crash", run.code == 0 and not run.crashed(), f"exit {run.code}"
    done = {}
    for screen, moves in re.findall(r"menu: sweep (\w+)\.fng: done, (\d+) moves", run.text):
        done[screen] = max(done.get(screen, 0), int(moves))
    faults = re.findall(r"menu: sweep (.*FAILED.*)", run.text)
    faults += [f"{s}: {done.get(s, 'no')} moves, not {n}" for s, n in screens.items() if done.get(s, -1) < n]
    yield "every item at the first move", not faults, "; ".join(faults) or " ".join(screens)
    missing = [w for w in wanted if not re.search(w, run.text)]
    if wanted:
        yield "clicks do what they should", not missing, "not seen: " + "; ".join(missing) if missing else f"{len(wanted)} of them"


def tour(menu, wait, *stops):
    """The steps of opening screens from a menu and going back from each: (place, screen, items moved over, places to
    click then). And when the last has closed."""
    steps = []
    for place, screen, moves, *clicks in stops:
        steps += click(menu, wait, place) + sweep(screen)
        menu, wait = screen, 60 + 5 * moves
        steps += click(menu, wait, *clicks, gap=24)
        wait += 24 * len(clicks)
        steps += back(menu, wait)
        wait += 45
    return steps, menu, wait


def menus_options(args):
    o = "Option_overlay"
    steps, menu, wait = tour(
        o, 170, ((320, 156), "ControllerOptions", 8), ((320, 183), "HUD", 2, (440, 147)),
        ((320, 203), "Audio_overlay", 8, (440, 255), (440, 251)), ((320, 232), "Difficulty", 6),
        ((320, 312), "MPGameGlobalOptions", 10), ((320, 256), "VirtualKeyboard", 82))
    steps = NEW_PROFILE + click("MainMenu", 60, (320, 238)) + sweep(o) + steps
    layout, custom = "ControllerBackground", "CustomController2"
    steps += click(menu, wait, (320, 130)) + click(layout, 60, (320, 127), (260, 154), (160, 200), gap=30)
    steps += sweep(custom) + click(custom, 170, (286, 164), (286, 200), (260, 420), gap=30) + back(custom, 290)
    steps += click(custom, 340, (320, 370)) + sweep("SaveOptionsProfile")
    yield from swept(args, "menus_options", steps, {
        o: 18, "ControllerOptions": 8, "HUD": 2, "Audio_overlay": 8, "Difficulty": 6, "MPGameGlobalOptions": 10,
        "VirtualKeyboard": 82, custom: 20, "SaveOptionsProfile": 1}, frames=3600, wanted=[
        "list goes from Mono|list goes from Stereo", "list goes from MOH Sharpshooter to Custom 1",
        "list goes from R to D-pad right"])


def menus_missions(args):
    o, y = "Option_overlay", "SaveConfirmProfile"
    steps = NEW_PROFILE + click("MainMenu", 60, (320, 238)) + click(o, 60, (320, 256))
    steps += typed("VirtualKeyboard", 40, "ZFBDIQV") + typed("VirtualKeyboard", 110, "LOACH")  # all levels, a bonus
    steps += back("VirtualKeyboard", 170) + click("VirtualKeyboard", 220, (320, 284)) + sweep("Bonus_overlay")
    steps += back("Bonus_overlay", 90) + back("Bonus_overlay", 140) + sweep(y) + back(y, 70)
    steps += click(y, 130, (320, 150)) + sweep("Map_overlay")
    markers = {"07": (85, 197), "08": (103, 217), "05": (126, 284), "09": (154, 252), "02": (200, 250), "04": (352, 330),
               "03": (353, 316), "11": (524, 215)}
    more, menu, wait = tour("Map_overlay", 160, *((place, "Level" + n, 2) for n, place in markers.items()))
    steps += more + click(menu, wait, (522, 202))
    steps += sweep("Level01") + click("Level01", 75, (320, 183)) + back("StatsScreen", 60) + back("StatsScreen", 110)
    steps += back("StatsScreen", 160)
    more, menu, wait = tour("StatsScreen", 210, ((320, 182), "LoadGameOverlay", 0), ((320, 272), "Medals_overlay", 0))
    steps += more + back(menu, wait) + sweep("MainMenuWarning") + click("MainMenuWarning", 70, (90, 296))
    steps += click("MainMenuWarning", 130, (320, 150)) + sweep("ProfileSelect") + click("ProfileSelect", 80, (320, 185))
    steps += click("ProfileSelect", 150, (320, 307))
    yield from swept(args, "menus_missions", steps, {
        "Bonus_overlay": 0, y: 1, "Map_overlay": 18, "Level01": 2, **{"Level" + n: 2 for n in markers}, "LoadGameOverlay": 0,
        "Medals_overlay": 0, "MainMenuWarning": 2, "ProfileSelect": 2}, frames=4300, wanted=["click at 320,307: key 119"])


def menus_multiplayer(args):
    m, bots = "MPGameOptions", "MPBotArrows"
    # Single player's new profile first: only with one is there a choice. The second, M, then saves at the same place.
    steps = NEW_PROFILE + back("MainMenu", 60) + click("MainMenuWarning", 60, (90, 296))
    steps += click("MainMenuWarning", 120, (320, 248)) + click("MPJoin", 60, (320, 224))
    steps += click("MPWaitingJoin", 60, (320, 224)) + sweep("MPSelectProfile") + click("MPSelectProfile", 70, (176, 129))
    steps += sweep("MPProfileNameEntry") + typed("MPProfileNameEntry", 480, "M")
    steps += click("MPProfileNameEntry", 560, (320, 265)) + click("MPProfileNameEntry", 660, (300, 420)) + sweep(m)
    steps += click(m, 170, (260, 92), (260, 140), (125, 235), gap=30) + sweep(bots)
    steps += click(bots, 240, (385, 135), (400, 180), (305, 380), gap=30)
    yield from swept(args, "menus_multiplayer", steps, {
        "MPSelectProfile": 2, "MPProfileNameEntry": 82, m: 20, bots: 34}, frames=3400,
                     wanted=["list goes from Battleship Raiders to", r"list goes from \S+ .*to (?!.*Battleship)"])


def pause(args):
    pages = ["ObjectivesOverlay", "Notes", "Preferences", "LoadRestart"]
    # Exit, Objectives, Preferences, Objectives, Exit, Notes, Preferences; then its Audio, and the first slider's low end.
    audio = ",1020:point=80/205,1021:key=Mouse1,@Audio+20:point=460/131,@Audio+22:key=Mouse1," \
            "@Audio+23:key=Mouse1,@Audio+24:key=Mouse1,@Audio+25:key=Mouse1"
    run, opened, wanted = tabs(args, "pause", "1_1", pages,
                               [(560, 3), (100, 0), (400, 2), (100, 0), (560, 3), (240, 1), (400, 2)], audio)
    yield "a pause tab opens at once", opened == wanted and run.code == 0, " ".join(opened)
    moves = re.findall(r"menu: the slider goes from (\S+) to (\S+)", run.text)
    yield "a slider goes there at once", len(moves) == 1 and moves[0][1] == "0.1", str(moves)
    p, c = "Preferences", "CustomController"
    steps = LEVEL + ["600:key=Escape"] + sweep("ObjectivesOverlay", 60)
    steps += click("ObjectivesOverlay", 70, (240, 84)) + sweep("Notes") + click("Notes", 90, (400, 84)) + sweep(p)
    more, menu, wait = tour(p, 100, ((135, 171), "ControllerOptions", 8), ((80, 205), "Audio", 6), ((115, 245), "HUD", 2))
    steps += more + click(menu, wait, (130, 133))
    layout = "ControllerBackground"
    steps += click(layout, 60, (455, 125), (455, 142), (455, 200), gap=40) + sweep(c)
    steps += click(c, 170, (549, 224), (549, 260), gap=30) + back(c, 230) + back(c, 280) + click(c, 330, (560, 84))
    more, menu, wait = tour("LoadRestart", 90, ((80, 130), "ConfirmRestart", 2), ((135, 205), "ConfirmQuit", 2))
    yield from swept(args, "pause_pages", steps + sweep("LoadRestart") + more, {
        "ObjectivesOverlay": 0, "Notes": 6, p: 8, "ControllerOptions": 8, "Audio": 6, "HUD": 2, c: 20, "LoadRestart": 2,
        "ConfirmRestart": 2, "ConfirmQuit": 2}, "--level", "1_1", frames=2200,
        wanted=["list goes from MOH Sharpshooter to Custom 1", "list goes from (?!MOH)"])


def pause_multiplayer(args):
    if not golden.second_disc(args.disc):
        yield "skipped", True, "disc 2's image isn't beside disc 1's"
        return
    run, opened, wanted = tabs(args, "pause_multiplayer", "2_1", ["MPLeaderBoard", "MPPreferences", "MPLoadRestart"],
                               [(570, 2), (100, 0), (320, 1), (570, 2)])
    yield "a pause tab opens at once", opened == wanted and run.code == 0, " ".join(opened)
    p = "MPPreferences"
    steps = LEVEL + ["600:key=Escape"] + sweep("MPLeaderBoard", 60) + click("MPLeaderBoard", 70, (320, 84)) + sweep(p)
    more, menu, wait = tour(p, 100, ((135, 171), "ControllerOptions", 8), ((80, 205), "MPAudio", 2), ((115, 245), "HUD", 2))
    steps += more + click(menu, wait, (570, 84)) + sweep("MPLoadRestart")
    more, menu, wait = tour("MPLoadRestart", 90, ((80, 130), "MPConfirmRestart", 2), ((160, 171), "MPConfirmToSetup", 2),
                            ((135, 205), "MPConfirmQuit", 2))
    yield from swept(args, "pause_pages_multiplayer", steps + more, {
        "MPLeaderBoard": 0, p: 8, "ControllerOptions": 8, "MPAudio": 2, "HUD": 2, "MPLoadRestart": 6, "MPConfirmRestart": 2,
        "MPConfirmToSetup": 2, "MPConfirmQuit": 2}, "--level", "2_1", frames=1900)


def saving(args):
    """Saves at a level's save point twice, the second time over the first, then loads it from the pause screen."""
    slots, load = "SaveSlotSelect", "LoadSlotSelect"
    keys = click("ProfileNameEntry", 480, (320, 231), (455, 260), gap=40)
    steps = LEVEL + sweep("ProfileNameEntry") + keys + sweep(slots) + click(slots, 100, (175, 199)) + sweep("SaveProfile")
    steps += click("SaveProfile", 70, (320, 265)) + click("SaveProfile", 150, (300, 420))
    steps += ["@SaveProfile+360:key=Escape"] + click("SaveProfile", 420, (560, 84), (100, 171), gap=50) + sweep(load)
    steps += click(load, 100, (380, 210)) + sweep("ConfirmLoad") + click("ConfirmLoad", 70, (100, 296))
    # At 2500 the level starts again, and again saves at 200 updates; the menus' names count from their first time.
    steps += [f"{f}:a" for f in range(2530, 2800, 40)] + ["3250:point=175/199", "3252:key=Mouse1"]
    steps += sweep("ConfirmOverwriteSlot")
    steps += click("ConfirmOverwriteSlot", 70, (110, 300))
    yield from swept(args, "saving", steps, {
        "ProfileNameEntry": 82, slots: 8, "SaveProfile": 1, load: 8, "ConfirmLoad": 2,
        "ConfirmOverwriteSlot": 2}, "--level", "1_1", "--save-after",
        "200", "--restart-every", "2500:1,1", frames=3600)


def aim(args):
    """Clicks in 1_4 while the mouse turns, each shot against the view that the last redraw before it showed."""
    keys = [f"{f}:a" for f in range(30, 440, 40)] + [f"{f}:key=Mouse1" for f in range(520, 800, 40)]
    keys += [f"{f}:mouse{axis}={step if f // 50 % 2 else -step}" for f in range(500, 800) for axis, step in (("x", 60), ("y", 10))]
    log = args.out / "aim.csv"
    run = Run(args, "aim", "--level", "1_4", "--smooth-motion", "on", "--blend-test", "0.5", "--blend-test-from", "999999",
              "--dump-frames", winpath(args.out), "--dump-every", "100000", "--view-log", winpath(log),
              "--press", ",".join(keys), frames=820)
    views, off = {}, []
    for cells in (line.split(",") for line in log.read_text().splitlines()[1:]):
        if cells[0] != "shot":
            views[int(cells[0])] = [float(cell) for cell in cells[8:12]]  # the next frame's yaw and pitch; the mouse's turn
    for cells in (line.split(",") for line in log.read_text().splitlines()[1:]):
        if cells[0] == "shot" and int(cells[1]) in views and int(cells[1]) - 1 in views:
            before, mouse = views[int(cells[1]) - 1], views[int(cells[1])][2:]
            off += [abs(math.remainder(float(cells[5 + i]) - before[i] - mouse[i], math.tau)) for i in (0, 1)]
    worst = math.degrees(max(off, default=9))
    yield "mouse", run.code == 0 and len(off) >= 10 and worst < 0.02, f"{len(off) // 2} shots, {worst:.3f} degrees off at most"
    # Turning with the stick while walking sideways, each shot against the view on screen at that moment.
    keys = [f"{f}:a" for f in range(30, 440, 40)] + ["500-800:lookright", "500-800:strafeleft"]
    keys += [f"{f}-{f + 6}:r" for f in range(520, 800, 40)]
    log = args.out / "aim_stick.csv"
    run = Run(args, "aim_stick", "--level", "1_4", "--smooth-motion", "on", "--blend-test", "0.5", "--blend-test-from", "999999",
              "--dump-frames", winpath(args.out), "--dump-every", "100000", "--view-log", winpath(log),
              "--press", ",".join(keys), frames=820)
    shots = [[float(cell) for cell in line.split(",")[2:12]] for line in log.read_text().splitlines() if line[:5] == "shot,"]
    turn = math.degrees(max((abs(math.remainder(s[3] - s[8], math.tau)) for s in shots), default=0))
    step = max((math.dist(s[:3], s[5:8]) for s in shots), default=0)
    yield "stick, walking sideways", run.code == 0 and len(shots) >= 7 and turn < 0.02 and step < 0.001, \
        f"{len(shots)} shots, {turn:.2f} degrees and {step * 100:.1f} cm off at most"


def ends(args):
    """A mission's end, then a match's."""
    end, out = "EndOfLevelSummary", "OutroSaveMenu"
    steps = LEVEL + click(end, 60, (320, 240)) + sweep(out) + click(out, 90, (200, 122))
    steps += click("ProfileNameEntry", 40, (320, 231), (455, 260), gap=40)
    steps += click("SaveProfile", 50, (320, 265)) + click("SaveProfile", 130, (300, 420))
    yield from swept(args, "a_missions_end", steps, {out: 6}, "--level", "1_1", "--win-after", "300", frames=1500,
                     wanted=["click at 300,420: key 119"])
    # To the main menu with no name yet: saving the profile there asks for one.
    steps = LEVEL + click(end, 60, (320, 240)) + click(out, 50, (200, 233)) + click("MainMenu", 80, (320, 238))
    steps += click("Option_overlay", 60, (320, 370)) + sweep("SaveProfileKeyboard") + typed("SaveProfileKeyboard", 480, "K")
    yield from swept(args, "a_profile_without_a_name", steps + sweep("SaveOptionsProfile"), {
        "SaveProfileKeyboard": 82, "SaveOptionsProfile": 1}, "--level", "1_1", "--win-after", "300", frames=1900)
    if golden.second_disc(args.disc):
        board, leave = "MPOutroLeaderBoard", "MPOutroExit"
        steps = LEVEL + click(board, 60, (570, 84)) + sweep(leave) + click(leave, 100, (120, 84), (570, 84), gap=50)
        yield from swept(args, "a_matchs_end", steps, {leave: 4}, "--level", "2_1", "--win-after", "300", frames=1500)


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


CHECKS = {check.__name__: check for check in (
    campaign, disc2, multiplayer, restarts, menus, menus_options, menus_missions, menus_multiplayer, pause,
    pause_multiplayer, saving, ends, aim, badinput)}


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
