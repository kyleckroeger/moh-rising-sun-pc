#!/usr/bin/env python3
"""Plays levels headless with random but reproducible input, and reports what broke.

    python3 tools/soak.py --disc 'C:\\...\\disc 1.iso' [--seeds 1-8] [--frames 5000] [--jobs 4] [--levels 1_1,1_3]

Each seed makes one press list (Python's random.Random(seed)): walking, turning, firing, weapon keys, jumping, the use
key, aiming, the pause screen and the settings. Half the seeds are immortal; the others die and restart. A run is bad
if it ends with anything but its last frame. Logs and crash dumps are in OUT/SEED,
on a Windows drive for speed: Windows' temporary folder by default.
"""
import argparse, concurrent.futures, os, random, re, subprocess, time

import golden

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.environ.get("SOAK_EXE") or os.path.join(ROOT, "build/windows/moh-rising-sun/moh_rising_sun.exe")
LEVELS = ["1_1", "1_2", "1_3", "menu", "1_4", "1_5", "1_11"]  # menu: from the title screen, keys and clicks at random
SECOND = ["1_7", "1_8", "1_9", "2_1", "2_2", "2_3", "2_4", "2_5", "2_6", "2_7", "2_8", "2_9"]  # when disc 2's image is there
KEYS = {"E": 8, "R": 3, "Space": 5, "Ctrl": 3, "C": 3, "1": 3, "2": 3, "3": 2, "4": 3, "Q": 3, "Wheel Up": 3, "Wheel Down": 2,
        "Tab": 1, "V": 1, "F": 2}


def presses(rng, frames):
    out = [f"{f}:a" for f in range(30, 420, 40)]  # past the intro
    at = 430
    while at < frames - 60 and sum(map(len, out)) < 27000:  # Windows takes 32K of command line
        kind = rng.random()
        n = rng.randint(20, 160)
        if kind < 0.90:
            out.append(f"{at}-{at + n}:key={rng.choice('WWWWWAD S'.replace(' ', ''))}")
            for _ in range(rng.randint(0, 3)):
                f = at + rng.randint(0, n)
                out.append(f"{f}-{f + rng.randint(3, 25)}:mousex={rng.randint(-60, 60)}")
            if rng.random() < 0.3:
                f = at + rng.randint(0, n)
                out.append(f"{f}-{f + rng.randint(2, 8)}:mousey={rng.randint(-25, 25)}")
            if rng.random() < 0.55:
                f = at + rng.randint(0, n)
                out.append(f"{f}-{f + rng.randint(2, 40)}:key=Mouse1")
            if rng.random() < 0.2:
                f = at + rng.randint(0, n)
                out.append(f"{f}-{f + rng.randint(20, 60)}:key=Mouse2")
            for _ in range(rng.randint(0, 2)):
                key = rng.choices(list(KEYS), KEYS.values())[0]
                out.append(f"{at + rng.randint(0, n)}:key={key}")
        elif kind < 0.97:
            out.append(f"{at}:key=Escape")  # the pause screen's pages, and back
            f = at + 30
            for _ in range(rng.randint(0, 3)):
                out.append(f"{f}:key={rng.choice(['Left', 'Right', 'Up', 'Down'])}")
                f += 12
            out.append(f"{f + 20}:key=Escape")
            n = f + 60 - at
        else:
            out += [f"{at}:ui=open", f"{at + 8}:ui=tab:{rng.choice(['Video', 'Controls', 'Cheats'])}", f"{at + 20}:ui=close",
                    f"{at + 40}:key=Escape"]
            n = 80
        at += n
    return ",".join(out)


def menu_presses(rng, frames):
    out = [f"{f}:key=Enter" for f in range(30, 420, 40)]
    at = 430
    while at < frames - 60 and sum(map(len, out)) < 27000:
        kind = rng.random()
        if kind < 0.55:
            key = rng.choices(["Enter", "Escape", "Up", "Down", "Left", "Right", "P", "X", "Y"], [30, 10, 10, 20, 8, 12, 3, 2, 2])[0]
            out.append(f"{at}:key={key}")
        else:
            out += [f"{at}:point={rng.randint(40, 600)}/{rng.randint(40, 430)}", f"{at + 3}:key={rng.choice(['Mouse1'] * 5 + ['Mouse2'])}"]
        at += rng.randint(8, 40)
    return ",".join(out)


# --pads: the controller's button or stick for each key and mouse move, in the Modern layout.
PADS = {"W": "lefty-", "S": "lefty+", "A": "leftx-", "D": "leftx+", "Mouse1": "rt", "Mouse2": "lt", "Space": "south",
        "C": "east", "R": "west", "E": "north", "Q": "rs", "F": "lb", "V": "ls", "1": "up", "2": "down", "3": "right",
        "4": "left", "Tab": "back", "Wheel Down": "rb", "Wheel Up": "left", "Escape": "start", "Left": "left",
        "Right": "right", "Up": "up", "Down": "down"}
MENU_PADS = {**PADS, "Enter": "south", "Escape": "east", "P": "start", "X": "west", "Y": "north"}


def on_a_pad(items, seed, menu):
    kind = ("xbox", "ps5", "switch", "ps4", "gamecube")[seed % 5]
    out = [f"20:pad=attach:{kind}"]
    for item in items.split(","):
        frames, what = item.split(":", 1)
        name, _, value = what.partition("=")
        first, last = (frames.split("-") + [None])[:2]
        frames = f"{first}-{last or int(first) + 3}"
        if name == "key" and value in (MENU_PADS if menu else PADS):
            out.append(f"{frames}:pad={(MENU_PADS if menu else PADS)[value]}")
        elif name in ("mousex", "mousey"):
            out.append(f"{frames}:pad=right{name[-1]}{'-' if int(value) < 0 else '+'}")
        elif name != "point":
            out.append(item)
    return ",".join(out)


def alive(pid):
    out = subprocess.run(["tasklist.exe", "/FI", f"PID eq {pid}", "/NH"], capture_output=True, text=True, errors="replace").stdout
    return "moh_rising" in out


def run(seed, args):
    rng = random.Random(seed)
    level = args.levels[seed % len(args.levels)]
    folder = os.path.join(args.out, str(seed))
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, "out.txt")
    user = subprocess.run(["wslpath", "-w", folder], capture_output=True, text=True, check=True).stdout.strip()
    items = (menu_presses if level == "menu" else presses)(rng, args.frames)
    if args.pads:
        items = on_a_pad(items, seed, level == "menu")
    command = [EXE, "--headless", "--lockstep", "--user", user, "--exit-after", str(args.frames),
               "--cheats", "400" if seed % 2 else "0", "--press", items]
    if level != "menu":
        command += ["--level", level]
        if args.warp:
            command += ["--warp", str(args.warp + seed)]  # the interval is the places' seed too
    if args.pictures:
        command += ["--dump-frames", user, "--dump-every", str(args.pictures)]
    command.append(args.disc)
    start = time.time()
    code = "timed out"
    with open(path, "wb") as log:
        try:
            code = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=args.timeout).returncode
        except subprocess.TimeoutExpired:
            pass
    log_file = os.path.join(folder, "logs/moh_rising_sun.log")  # out.txt's two streams can overwrite each other
    read = lambda: open(log_file if os.path.exists(log_file) else path, encoding="latin-1").read()
    text = read()
    # A level's end goes on in a new process.
    while (last := re.findall(r"restarted as process (\d+)", text)) and alive(last[-1]):
        if time.time() - start > args.timeout:
            subprocess.run(["taskkill.exe", "/F", "/PID", last[-1]], capture_output=True)
            code = "timed out"
            break
        time.sleep(1)
        text = read()
    good = code == 0 and f"stopping after {args.frames} frames" in text
    what = re.findall(r"(?:Access violation|Exception|Aborted|not understood|stall).*", text)
    trace = re.findall(r"^backtrace:.*", text, re.M)
    return seed, level, good, code, time.time() - start, what[:2], trace[:1]


def names(trace):
    out = []
    for address in re.findall(r"0x[0-9a-f]+", trace)[:10]:
        out.append(subprocess.run([os.path.join(ROOT, "build/tools/llvm-mingw/bin/llvm-symbolizer"), "--relative-address",
                                   "--obj=" + EXE, "-f", "-C", "-s", address], capture_output=True, text=True).stdout.replace("\n", " "))
    return "\n    ".join(out)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--disc", required=True)
    p.add_argument("--seeds", default="1-8")
    p.add_argument("--frames", type=int, default=5000)
    p.add_argument("--pictures", type=int, default=0, help="write every Nth frame too")
    p.add_argument("--pads", action="store_true", help="play with a virtual controller, a kind for each seed")
    p.add_argument("--warp", type=int, default=0, help="move the player to a random place about every N updates")
    p.add_argument("--out", help="where the runs' folders go")
    p.add_argument("--jobs", type=int, default=4)
    p.add_argument("--timeout", type=int, default=90)
    p.add_argument("--levels", type=lambda s: s.split(","))
    args = p.parse_args()
    if not args.levels:
        args.levels = LEVELS + (SECOND if golden.second_disc(args.disc) else [])
    if not args.out:
        temp = subprocess.run(["cmd.exe", "/c", "echo %TEMP%"], capture_output=True, text=True, cwd="/mnt/c").stdout.strip()
        args.out = os.path.join(subprocess.run(["wslpath", temp], capture_output=True, text=True).stdout.strip(), "mohrs-soak")
    print("in", args.out)
    first, _, last = args.seeds.partition("-")
    seeds = range(int(first), int(last or first) + 1)
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for seed, level, good, code, seconds, what, trace in pool.map(lambda s: run(s, args), seeds):
            bad += not good
            print(f"seed {seed} {level}: {'ok' if good else 'BAD, exit ' + str(code)} {seconds:.0f} s {'; '.join(what)}", flush=True)
            if trace and not good:
                print("    " + names(trace[0]))
    print(f"{len(seeds)} runs, {bad} bad")
    return 1 if bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
