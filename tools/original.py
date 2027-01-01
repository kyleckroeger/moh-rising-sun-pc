#!/usr/bin/env python3
"""The original game in Dolphin as the reference: plays a level with a script and records the parity trace.

    python3 tools/original.py setup DISC.iso DOLPHIN.exe      once: a copy of the disc and a Dolphin profile in WORK
                                                              (disc 2's levels need a WORK of their own)
    python3 tools/original.py record 1_1 [1_4 ...]            play the levels in Dolphin; traces go to WORK/LEVEL.txt
    python3 tools/original.py record 1_5 --length 3000 --goto 30:45.9,37.1,-3 --goto 60:31.4,45.2,-1.5
                                                              instead of the script, put the player at places (the port:
                                                              --parity-goto), and record each soldier as well
    python3 tools/original.py maths                           its maths library's results, for the port's tests
    python3 tools/original.py keep                            the recorded traces' events, hashed, to tests/parity
    python3 tools/original.py check DISC                      plays the same in the port: is it as the original? (no
                                                              Dolphin or decompilation needed; about a minute)
    python3 tools/original.py compare A.txt B.txt             where two traces part, field by field

pc/parity/parity_trace.cpp (the script and the trace) and original_probe.cpp (the hooks) are built by the original's
compiler and linked against the addresses in the original program. They go into a segment of their own where the heap
used to start; the first instruction of each function a "// replaces:" line names becomes a branch to its replacement.
All else is the original's. This needs the decompilation's folder set up for building (--decomp: its compilers,
binutils and orig/). The program goes back onto the disc copy in its old place, without its symbols, so that it fits.

Dolphin opens a (minimized) window. Only the process started here is stopped. Every run starts with an empty memory
card. WORK must be on a Windows drive. Traces hold numbers of the game's state, none of its data.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import golden

ROOT = Path(__file__).resolve().parents[1]
EVENTS = ROOT / "tests/parity"
LEVELS = ["1_1", "1_11", "1_2", "1_3", "1_4", "1_5"]
SECOND = ["1_7", "1_8", "1_9"]  # on disc 2
PROBE = 0x8049C200  # where the arena starts: the end of the original's stack
LIMIT = 0x80500000  # the disc's loader (STUBRDVD.ELF) runs from here
PROGRAM = "MOH3RDVD.ELF"
START_LEVEL = {0x8005A838: 0x38800000, 0x8005A840: 0x38A00000}  # li r4,mission and li r5,level in main
SET_INTRO = 0x8005A848  # main shows the legal screens first
NOP = 0x60000000
INCLUDES = ["game", "dolphin-sn", "newlib-compiler", "newlib", "dolphin-sdk", "stlport-runtime", "stlport-containers",
            "game-containers"]
DOLPHIN_INI = """[Analytics]
Enabled = False
PermissionAsked = True
[Interface]
ConfirmStop = False
UsePanicHandlers = False
[Display]
RenderToMain = True
[Core]
CPUThread = False
GFXBackend = Null
EnableCustomRTC = True
CustomRTCValue = 946684800
EmulationSpeed = 0.00000000
[DSP]
Backend = No Audio Output
Volume = 0
"""
LOGGER_INI = """[Options]
Verbosity = 3
WriteToFile = True
WriteToConsole = False
WriteToWindow = False
[Logs]
OSREPORT = True
OSREPORT_HLE = True
BOOT = True
MI = True
"""
RUN_PS1 = """param($exe,$iso,$user,$pidfile)
$p=Start-Process -FilePath $exe -ArgumentList @('-b','-u',('"'+$user+'"'),'-e',('"'+$iso+'"')) -PassThru -WindowStyle Minimized
Set-Content -Path $pidfile -Value $p.Id
"""
POWERSHELL = "/mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe"


def winpath(path):
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def powershell(*args):
    return subprocess.run([POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", *args], capture_output=True,
                          text=True, timeout=60).stdout.strip()


def symbols(decomp):
    """Every name in the original program with one address."""
    found = {}
    for line in subprocess.check_output([decomp / "build/tools/powerpc-eabi-nm", decomp / "orig/GR8E69" / PROGRAM],
                                        text=True).splitlines():
        address, _, name = line.split(maxsplit=2)
        found.setdefault(name, set()).add(int(address, 16))
    return {name: next(iter(at)) for name, at in found.items() if len(at) == 1}


def compile_probe(decomp, build, name, defines):
    compiler = decomp / "build/compiler/ProDG/3.9.3"
    wrapper = decomp / "build/compiler/wibo"
    env = dict(os.environ, SN_NGC_PATH="Z:" + str(compiler).replace("/", "\\"))
    root = os.path.relpath(decomp, build)
    shutil.copy(ROOT / "pc/parity" / (name + ".cpp"), build)
    steps = [[wrapper, compiler / "ngccc.exe", "-O2", "-G0", "-fno-exceptions", "-fno-static-dtors", *defines,
              *[f"-I{root}/include/{d}" for d in INCLUDES], "-S", name + ".cpp", "-o", name + ".s"],
             # GNU's assembler: ld takes SN's objects for broken.
             [decomp / "build/tools/powerpc-eabi-as", "-mgekko", "-mregnames", name + ".s", "-o", name + ".o"]]
    for step in steps:
        done = subprocess.run([str(a) for a in step], cwd=build, env=env, capture_output=True, text=True, timeout=60)
        if done.returncode or not (build / step[-1]).exists():
            sys.exit("%s\n%s%s" % (" ".join(map(str, step)), done.stdout, done.stderr))
    return name + ".o"


def make_program(decomp, build, every, length, vsyncs, draws=False, maths=False, places=(), tour=0, bot=None, match=None):
    """The original program with the probe in it, before a level is chosen: (header + segments, file offset of address)."""
    build.mkdir(parents=True, exist_ok=True)
    if bot:  # the same file as the port's --parity-bot
        rows = [line.split("#")[0].split() for line in Path(bot).read_text().splitlines()]
        (build / "bot.inc").write_text("".join("{%s},\n" % ", ".join("%ff" % float(n) for n in (r + ["0"] * 6)[:6]) for r in rows if r))
    defines = [f"-DPARITY_BOT={int(bool(bot))}", f"-DPARITY_EVERY={every}", f"-DPARITY_LENGTH={length}", f"-DPARITY_VSYNCS={vsyncs}",
               f"-DPARITY_DRAWS={int(draws)}", f"-DPARITY_MATHS={int(maths)}", f"-DPARITY_TOUR={tour}",
               "-DPARITY_GOTO=" + ",".join("{%s}" % ",".join(str(n) + "f" for n in p) for p in places)]
    if match:
        defines += ["-DPARITY_MATCH=1", "-DPARITY_MAP=%d" % match[0], "-DPARITY_MATCH_LIST=" + ",".join(map(str, match[1]))]
    else:
        defines.append("-DPARITY_MATCH=0")
    objects = [compile_probe(decomp, build, n, defines) for n in ("parity_trace", "original_probe")]
    ld, nm, objcopy = (decomp / "build/tools" / ("powerpc-eabi-" + t) for t in ("ld", "nm", "objcopy"))
    known = symbols(decomp)
    wanted = {line.split()[-1] for o in objects
              for line in subprocess.check_output([nm, "-u", o], cwd=build, text=True).splitlines()}
    made = {line.split()[-1] for o in objects
            for line in subprocess.check_output([nm, "--defined-only", o], cwd=build, text=True).splitlines()}
    needs = sorted(n for n in wanted - made if n != "ProbeEnd")
    missing = [n for n in needs if n not in known]
    if missing:
        sys.exit("not in the original program: " + ", ".join(missing))
    script = "".join(f"{n if re.fullmatch(r'[A-Za-z_][A-Za-z0-9_.$]*', n) else chr(34) + n + chr(34)} = {known[n]:#x};\n"
                     for n in needs)
    script += ("SECTIONS { .probe %#x : { *(.text .text.* .gnu.linkonce.t.*) . = ALIGN(8); *(.rodata .rodata.* .sdata2 .data "
               ".data.* .sdata .gnu.linkonce.*) *(.bss .bss.* .sbss COMMON) . = ALIGN(32); ProbeEnd = .; } "
               "/DISCARD/ : { *(.comment .debug* .line .ctors .dtors) } }\n") % PROBE
    (build / "probe.ld").write_text(script)
    done = subprocess.run([ld, "-T", "probe.ld", *objects, "-o", "probe.elf"], cwd=build, capture_output=True, text=True)
    if done.returncode:
        sys.exit(done.stdout + done.stderr)
    subprocess.check_call([objcopy, "-O", "binary", "--set-section-flags", ".probe=alloc,load,contents", "probe.elf",
                           "probe.bin"], cwd=build)
    probe = (build / "probe.bin").read_bytes()
    if PROBE + len(probe) > LIMIT:
        sys.exit("the probe is too big")
    at = {line.split()[2]: int(line.split()[0], 16)
          for line in subprocess.check_output([nm, "probe.elf"], cwd=build, text=True).splitlines() if len(line.split()) == 3}

    data = (decomp / "orig/GR8E69" / PROGRAM).read_bytes()
    phoff, phsize, phnum = struct.unpack_from(">I", data, 0x1C)[0], *struct.unpack_from(">HH", data, 0x2A)
    segments = [list(struct.unpack_from(">8I", data, phoff + phsize * i)) for i in range(phnum)]
    end = max(s[1] + s[4] for s in segments)
    # There is no room for another segment's header, so .sbss, which has no bytes in the file, joins .sdata before it.
    small = next(i for i, s in enumerate(segments) if s[2] == 0x80451F20 and s[4] == 0)
    before = segments[small - 1]
    before[5] = segments[small][2] + segments[small][5] - before[2]
    del segments[small]
    out = bytearray(data[:end])
    out += bytes(-len(out) % 32)
    segments.append([1, len(out), PROBE, 0, len(probe), len(probe), 7, 32])
    out += probe + bytes(-len(probe) % 32)
    for i, s in enumerate(segments):
        struct.pack_into(">8I", out, phoff + phsize * i, *s)
    struct.pack_into(">H", out, 0x2C, len(segments))
    struct.pack_into(">I", out, 0x20, 0)       # no section headers
    struct.pack_into(">HH", out, 0x30, 0, 0)

    def offset(address):
        return next(s[1] + address - s[2] for s in segments if s[2] <= address < s[2] + s[4])

    for name in re.findall(r"^// replaces%s: (\S+)" % ("(?:-if-bot)?" if bot else "(?:-if-draws)?" if draws else ""),
                           (ROOT / "pc/parity/original_probe.cpp").read_text(), re.M):
        struct.pack_into(">I", out, offset(known[name]), 0x48000000 | (at[name] - known[name]) & 0x3FFFFFC)
    # A "calls:" line names a function of the original's and one that it calls: its first call of it goes to ours.
    for where, callee in re.findall(r"^// calls: (\S+) (\S+)", (ROOT / "pc/parity/original_probe.cpp").read_text(), re.M) if match else ():
        ours = re.search(rf"^// calls: {where} {callee}\nextern \"C\" void (\w+)", (ROOT / "pc/parity/original_probe.cpp").read_text(), re.M)[1]
        address = known[where]
        while struct.unpack_from(">I", out, offset(address))[0] != 0x48000001 | (known[callee] - address) & 0x3FFFFFC:
            address += 4
        struct.pack_into(">I", out, offset(address), 0x48000001 | (at[ours] - address) & 0x3FFFFFC)
    return out, offset


def match_setup(text):
    """--match as the port takes it: teams, friendly fire, weapons, minutes, kills, bots, the character, the bots' skins."""
    want = {"teams": 0, "ff": 0, "weapons": 1, "time": 15, "kills": 20, "bots": 1, "character": 0, "skins": ""}
    for item in text.split(","):
        name, equals, number = item.partition("=")
        if name not in want:
            raise argparse.ArgumentTypeError("teams,ff,weapons=N,time=N,kills=N,bots=N,character=N,skins=N/N/...")
        want[name] = (number if name == "skins" else int(number)) if equals else 1
    skins = [int(n) for n in want.pop("skins").split("/") if n]
    return list(want.values()) + (skins + [25] * 7)[:7]


def disc_file(f, name):
    f.seek(0x424)
    at, size = struct.unpack(">II", f.read(8))
    f.seek(at)
    table = f.read(size)
    count = struct.unpack_from(">I", table, 8)[0]
    for i in range(1, count):
        word, where, length = struct.unpack_from(">III", table, i * 12)
        start = count * 12 + (word & 0xFFFFFF)
        if not word >> 24 and table[start:table.index(b"\0", start)].decode("latin1") == name:
            return where, length
    sys.exit(f"{name} isn't on the disc")


def events(path):
    """A hash for each record of a trace, of all but positions, speeds and angles, whose last bits may differ."""
    found = {}
    for line in Path(path).read_text().splitlines():
        m = re.match(r"PT (\d+) ([SPA])\b(.*)", line)
        if m:
            kept = [f for f in m[3].split() if f.split("=")[0] not in ("pos", "vel", "yaw", "pitch")]
            found.setdefault(int(m[1]), hashlib.sha256()).update((m[2] + " ".join(kept) + "\n").encode())
    return {u: h.hexdigest()[:8] for u, h in found.items()}


def fight(path):
    """As events(), for a fight (tests/parity/fight-*.bot): who is hurt and killed by what, each bullet and grenade in
    flight, the rounds in every weapon, for each half second."""
    found = {}
    for line in Path(path).read_text().splitlines():
        m = re.match(r"PT (\d+) ([HITNJB]) (.*)", line)
        if m:
            kept = [f for f in m[3].split() if f.split("=")[0] not in ("at", "pos", "vel", "to", "speed", "next", "kick", "view")]
            if m[2] == "B" and "target" not in kept:
                continue
            found.setdefault(int(m[1]) // 30 * 30, hashlib.sha256()).update((m[2] + " ".join(kept) + "\n").encode())
    found.pop(max(found, default=0), None)  # cut short by the end
    return {u: h.hexdigest()[:8] for u, h in found.items()}


def keep(args):
    if args.fight:
        level, = args.levels
        steps = sum(bool(line.strip()) for line in open(args.fight))
        # The two programs stop differently: only what came before the last command.
        end = min(int(u) for u, step in re.findall(r"^PT (\d+) B (\d+) op=", (args.work / (level + ".txt")).read_text(), re.M)
                  if int(step) >= steps - 1)
        rows = sorted((u, h) for u, h in fight(args.work / (level + ".txt")).items() if u + 30 <= end)
        (EVENTS / f"fight-{level}.txt").write_text("".join("%d %s\n" % row for row in rows))
        shutil.copyfile(args.fight, EVENTS / f"fight-{level}.bot")
        print(level, len(rows), "half seconds of the fight kept")
        return 0
    for level in args.levels:
        lines = ["%d %s\n" % row for row in sorted(events(args.work / (level + ".txt")).items())]
        (EVENTS / (level + ".txt")).write_text("".join(lines))
        print(level, len(lines), "records kept")
    return 0


def check(args):
    def one(level):
        folder = Path(tempfile.mkdtemp(prefix="mohrs-parity-", dir=args.out))
        trace = folder / "trace.txt"
        command = [str(args.exe), "--headless", "--lockstep", "--level", level.split("-")[-1], "--user", winpath(folder), "--parity",
                   winpath(folder) + "\\trace.txt"]
        if level.startswith("fight-"):
            shutil.copyfile(EVENTS / (level + ".bot"), folder / "bot.txt")
            command += ["--parity-bot", winpath(folder) + "\\bot.txt", "--parity-length", "20000"]
        command += [args.disc]
        with open(folder / "log.txt", "w") as log:
            subprocess.run(command, cwd=args.exe.parent, stdout=log, stderr=log, timeout=args.seconds)
        want = {int(a): b for a, b in (line.split() for line in open(EVENTS / (level + ".txt")))}
        got = (fight if level.startswith("fight-") else events)(trace) if trace.exists() else {}
        parted = next((u for u in sorted(want) if got.get(u) != want[u]), None)
        print("%-9s %s" % (level, "as the original throughout" if parted is None
                           else f"PARTS from the original at update {parted}: {trace}"))
        return parted is None
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        return 0 if all(list(pool.map(one, args.levels))) else 1


def setup(args):
    work = args.work
    (work / "user/Config").mkdir(parents=True, exist_ok=True)
    print("copying the disc...")
    shutil.copyfile(args.disc, work / "disc.iso")
    (work / "user/Config/Dolphin.ini").write_text(DOLPHIN_INI)
    (work / "user/Config/Logger.ini").write_text(LOGGER_INI)
    (work / "run.ps1").write_text(RUN_PS1)
    (work / "dolphin.json").write_text(json.dumps({"dolphin": args.dolphin}))


def place(text):
    """UPDATE:X,Y,Z[,YAW,PITCH] as six floats."""
    update, _, at = text.partition(":")
    numbers = [float(n) for n in [update, *at.split(",")]]
    if len(numbers) not in (4, 5, 6):
        raise argparse.ArgumentTypeError("UPDATE:X,Y,Z[,YAW,PITCH]")
    return numbers + [0.0] * (6 - len(numbers))


def play(args, program, offset, level):
    work = args.work
    mission, stage = map(int, level.split("_"))
    out = bytearray(program)
    for (address, code), value in zip(START_LEVEL.items(), (mission, stage)):
        struct.pack_into(">I", out, offset(address), code | value)
    struct.pack_into(">I", out, offset(SET_INTRO), NOP)
    with open(work / "disc.iso", "r+b") as f:
        where, length = disc_file(f, PROGRAM)
        if len(out) > length:
            sys.exit("the program doesn't fit in its place on the disc")
        f.seek(where)
        f.write(out + bytes(length - len(out)))
    for card in (work / "user/GC").glob("**/*"):  # made by Dolphin, in this folder
        if card.is_file() and ("MemoryCard" in card.name or card.suffix == ".gci"):
            card.unlink()
    log = work / "user/Logs/dolphin.log"
    log.unlink(missing_ok=True)
    pid_file = work / "pid.txt"
    pid_file.unlink(missing_ok=True)
    dolphin = json.loads((work / "dolphin.json").read_text())["dolphin"]
    powershell("-File", winpath(work / "run.ps1"), "-exe", dolphin, "-iso", winpath(work / "disc.iso"), "-user",
               winpath(work / "user"), "-pidfile", winpath(work) + "\\pid.txt")
    pid = int(pid_file.read_text().strip())
    start, end, text = time.time(), "ran out of time", ""
    while time.time() - start < args.seconds:
        time.sleep(1)
        text = log.read_text(errors="replace") if log.exists() else ""
        if "PT END" in text:
            end = "finished"
            break
        if "Unhandled Exception" in text or "PanicAlert" in text:
            end = "crashed"
            break
        if powershell("-Command", f"[bool](Get-Process -Id {pid} -ErrorAction SilentlyContinue)") != "True":
            end = "Dolphin closed"
            break
    powershell("-Command", f"Get-Process -Id {pid} -ErrorAction SilentlyContinue | Where-Object ProcessName -eq 'Dolphin' "
               "| Stop-Process -Force")
    (work / (level + ".log")).write_text(text)
    trace = re.findall(r"(PT .*|SLIP .*)", text)
    (work / (level + ".txt")).write_text("\n".join(trace) + "\n")
    print("%-5s %s after %d s: %d lines, %d slips -> %s" % (level, end, time.time() - start, len(trace),
                                                          sum(t.startswith("SLIP") for t in trace), work / (level + ".txt")))
    return end == "finished"


def maths(args):
    """The maths library's results on many arguments, as the port's test wants them."""
    program, offset = make_program(args.decomp, ROOT / "build/original", 5, 5, 2, maths=True)
    if not play(args, program, offset, "1_1"):
        return 1
    rows = re.findall(r"^.*NM (\w+) ([0-9a-f ]+) = ([0-9a-f]+)", (args.work / "1_1.log").read_text(), re.M)
    out = ROOT / "pc/sdk/tests/newlib_math_vectors.inc"
    out.write_text("// The original's own results, from tools/original.py maths. Do not edit.\n" + "".join(
        "{pcNl_%s, {%s}, 0x%s},\n" % (name, ", ".join("0x" + a for a in given.split()), result) for name, given, result in rows))
    print(len(rows), "results ->", out)
    return 0


def value(text, field):
    if field not in ("rand", "path", "banks") and re.fullmatch(r"[0-9a-f]{8}", text):
        number = struct.unpack(">f", bytes.fromhex(text))[0]
        return "%.5g" % number if 1e-6 < abs(number) < 1e9 or number == 0 else text
    return text


def read_trace(path):
    records = {}
    for line in Path(path).read_text().splitlines():
        m = re.match(r"PT (\d+) ([SP]|A \d+) (.*)", line)
        if m:
            for field in m.group(3).split():
                name, _, values = field.partition("=")
                records[int(m.group(1)), m.group(2), name] = values
    return records


def compare(args):
    """Per field: the first update where the traces differ, and by how much there and at the end."""
    a, b = read_trace(args.a), read_trace(args.b)
    updates = sorted({k[0] for k in a} & {k[0] for k in b})
    if not updates:
        sys.exit("no update in common")
    first, last = {}, {}
    for key in sorted(set(a) & set(b)):
        if a[key] != b[key]:
            name = key[1][0] + " " + key[2]
            first.setdefault(name, key)
            last[name] = key
    same = sum(all(a.get(k) == b.get(k) for k in a if k[0] == u) for u in updates)
    print("%d updates in common, up to %d; %d the same in every field" % (len(updates), updates[-1], same))
    for name, key in sorted(first.items(), key=lambda x: x[1][0]):
        show = lambda k: "%s: %s | %s" % (k[1], *(",".join(value(v, k[2]) for v in t[k].split(",")) for t in (a, b)))
        print("  %-8s from %-5d %s   ... at %d %s" % (name, key[0], show(key), last[name][0], show(last[name])))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work", type=Path, default=os.environ.get("MOHRS_DOLPHIN"), help="or MOHRS_DOLPHIN")
    parser.add_argument("--decomp", type=Path, default=ROOT.parent / "moh-rising-sun")
    commands = parser.add_subparsers(dest="command", required=True)
    p = commands.add_parser("setup")
    p.add_argument("disc")
    p.add_argument("dolphin")
    p = commands.add_parser("record")
    p.add_argument("levels", nargs="+", metavar="LEVEL")
    p.add_argument("--every", type=int, default=5)
    p.add_argument("--length", type=int, default=1500)
    p.add_argument("--vsyncs", type=int, default=2)
    p.add_argument("--seconds", type=int, default=300)
    p.add_argument("--draws", action="store_true", help="also print the callers of every random number")
    p.add_argument("--goto", type=place, action="append", default=[], metavar="UPDATE:X,Y,Z[,YAW,PITCH]",
                   help="instead of playing the script, put the player there at that update (0,0: only turn it); again for more places")
    p.add_argument("--bot", help="a file of commands for the player to carry out (the port: --parity-bot; "
                                 "pc/parity/parity_trace.cpp says what they do)")
    p.add_argument("--match", type=match_setup, help="for a multiplayer map, 2_N, with --bot: the match, as the port's --match has it")
    p.add_argument("--tour", action="store_true", help="instead of the script, visit every trigger and enemy (enemy_watch.py)")
    p.add_argument("--tour-onward", action="store_true", help="the same without the first 60 m, where out of order 1_5 crashes")
    p.add_argument("--rays", action="store_true", help="a tour that fires rays at soldiers and the world from each place")
    p.add_argument("--shots", action="store_true", help="the same, and fire bullets of every weapon, and record every bullet")
    p.add_argument("--crouch", action="store_true", help="the tour crouched")
    p.add_argument("--lean", action="store_true", help="the tour leaning out")
    p.add_argument("--fight", action="store_true", help="a tour on which the player attacks each enemy")
    p = commands.add_parser("maths")
    p.add_argument("--seconds", type=int, default=120)
    p = commands.add_parser("keep")
    p.add_argument("levels", nargs="*", default=LEVELS)
    p.add_argument("--fight", help="the level was recorded with this --bot file, a fight: keep both")
    p = commands.add_parser("check")
    p.add_argument("disc", help="disc 1's image, as Windows names it; with disc 2's beside it, its levels too")
    p.add_argument("levels", nargs="*")
    p.add_argument("--exe", type=Path, default=ROOT / "build/windows/moh-rising-sun/moh_rising_sun.exe")
    p.add_argument("--out", default=None, help="a folder on a Windows drive, for speed")
    p.add_argument("--seconds", type=int, default=120)
    p = commands.add_parser("compare")
    p.add_argument("a")
    p.add_argument("b")
    args = parser.parse_args()
    if args.command == "compare":
        return compare(args)
    if args.command == "check":
        args.exe = args.exe.resolve()
        if not args.levels:
            args.levels = LEVELS + (SECOND if golden.second_disc(args.disc) else [])
            args.levels += [f.stem for f in sorted(EVENTS.glob("fight-*.bot")) if f.stem.split("-")[1] in args.levels]
        return check(args)
    if args.work is None:
        parser.error("--work, a folder on a Windows drive")
    if args.command == "setup":
        return setup(args)
    if args.command == "keep":
        return keep(args)
    if args.command == "maths":
        args.decomp = args.decomp.resolve()
        return maths(args)
    program, offset = make_program(args.decomp.resolve(), ROOT / "build/original", args.every, args.length, args.vsyncs,
                                   args.draws, places=args.goto, tour=(193 if args.shots else 65 if args.rays else 33 if args.fight else 17 if args.tour_onward else int(args.tour))
                                   | 2 * args.crouch | 256 * args.lean, bot=args.bot,
                                   match=(int(args.levels[0].split("_")[1]), args.match) if args.match else None)
    return 0 if all([play(args, program, offset, level) for level in args.levels]) else 1


if __name__ == "__main__":
    sys.exit(main())
