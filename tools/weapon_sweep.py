#!/usr/bin/env python3
"""Uses every weapon of every level, headless, and reports updates in which the weapon in hand wasn't blended.

    python3 tools/weapon_sweep.py DISC [LEVEL ...] [--exe EXE] [--jobs 2]

DISC is disc 1's image as Windows names it. Each weapon is fired, reloaded, aimed and swung (melee). An update counts as
stuck if the weapon is drawn but left where the last update put it, or if its parts were blended number by number, which
squashes a quick turn. Changing weapons isn't counted: there is nothing to blend from. Exit code 0 if none is stuck.
"""
import argparse, collections, concurrent.futures, re, subprocess, sys, tempfile, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LEVELS = "1_1 1_11 1_2 1_3 1_4 1_5 1_7 1_8 1_9 2_1 2_2 2_3 2_4 2_5 2_6 2_7 2_8 2_9".split()
START, EACH, WEAPONS = 460, 460, 6  # a change of weapon is ignored during a grenade's throw: leave it time


def crc_names():
    """The names of the player's weapons by the game's number for them, a CRC-32."""
    names = "BAR Colt45 M1Garand M9A1Bazooka Shotgun Springfield03 StenMKII T11SMG T99 Thompson Welrod"
    return {0: "mounted gun"} | {zlib.crc32(f"Player{n}".encode()): n for n in names.split()}


def script():
    keys = [f"{f}:a" for f in range(30, 440, 40)]
    for i in range(WEAPONS):
        at = START + i * EACH
        keys += [f"{at}:key=Wheel Down", f"{at + 70}-{at + 78}:key=Mouse1", f"{at + 100}:key=Q", f"{at + 150}:key=R",
                 f"{at + 270}-{at + 310}:key=Mouse2", f"{at + 290}:key=Mouse1", f"{at + 325}:key=Q", f"{at + 365}:key=F"]
    return ",".join(keys)


def sweep(level, args, folder):
    win = lambda p: subprocess.check_output(["wslpath", "-w", str(p)], text=True).strip()
    out = folder / level
    (out / "user").mkdir(parents=True)
    last = START + WEAPONS * EACH
    run = subprocess.run([str(args.exe), "--headless", "--lockstep", "--user", win(out / "user"), "--level", level, "--all-weapons",
                          "--cheats", "400", "--blend-log", win(out) + "\\blend.csv", "--blend-test", "0.5", "--blend-test-from",
                          "999999", "--dump-frames", win(out), "--dump-every", "100000", "--press", script(),
                          "--exit-after", str(last), args.disc],
                         capture_output=True, text=True, errors="replace", cwd=args.exe.parent, timeout=170)
    text = run.stdout + run.stderr
    (out / "output.txt").write_text(text)
    held = [(int(f), int(c, 16)) for f, c in re.findall(r"in hand from frame (\d+): (\w+)", text)]
    rows, rejects = {}, collections.defaultdict(list)
    lines = (out / "blend.csv").read_text().splitlines()
    for line in lines[1:]:
        cells = line.split(",")
        if cells[0] == "#reject":
            if cells[-1] == "1":
                rejects[int(cells[1])].append((int(cells[3]), float(cells[5]), float(cells[6])))
        else:
            rows[int(cells[0])] = dict(zip(lines[0].split(","), cells))
    if not held:  # a mounted gun, or (1_1) nothing before the BAR is picked up
        held = [(START, 0)]
    found = []
    for i, (start, crc) in enumerate(held):
        end = held[i + 1][0] if i + 1 < len(held) else last
        frames = [f for f in rows if start + 25 <= f < end - 25 and f >= START and rows[f]["locked"] != "0"]
        stuck = [(f, *r) for f in frames for r in rejects.get(f, [])]
        numbers = sum(rows[f]["held_by_number"] != "0" for f in frames)
        if frames:
            found.append((crc, len(frames), stuck, numbers))
    return level, run.returncode, found


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("disc")
    p.add_argument("levels", nargs="*")
    p.add_argument("--exe", type=Path, default=ROOT / "build/windows/moh-rising-sun/moh_rising_sun.exe")
    p.add_argument("--jobs", type=int, default=2)
    args = p.parse_args()
    args.exe = args.exe.resolve()
    temp = subprocess.check_output(["cmd.exe", "/c", "echo %TEMP%"], text=True, cwd="/mnt/c").strip()
    folder = Path(tempfile.mkdtemp(prefix="mohrs-weapons-", dir=subprocess.check_output(["wslpath", "-u", temp], text=True).strip()))
    names, bad = crc_names(), 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for level, code, found in pool.map(lambda l: sweep(l, args, folder), args.levels or LEVELS):
            bad += code != 0 or (not found and level != "1_1")
            print(f"{level}: exit {code}{'' if found else ', no weapon in hand: not checked'}", flush=True)
            for crc, frames, stuck, numbers in found:
                bad += bool(stuck or numbers)
                print(f"  {names.get(crc, f'{crc:08x}'):26} {frames:5} updates, {len(stuck)} left still, {numbers} number by number "
                      f"{stuck[:5] if stuck else ''}", flush=True)
    print(f"{'nothing stuck' if not bad else f'{bad} to look at'}; output in {folder}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
