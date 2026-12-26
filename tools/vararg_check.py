#!/usr/bin/env python3
"""Find the port's 32-bit and big-endian types passed to printf and other functions with variable arguments.

pc::BE, pc::BEPtr32, pc::Ptr32 and pc::ScriptPtr convert when they are used as their value, but "..." takes them as they
are: sprintf("%d", record->index) prints the big-endian bytes. Compiles every game file (syntax only) with
PC_CHECK_VARARGS, which makes the compiler refuse that (pc/game_types.h). The define causes other errors, in unions say;
they are ignored. Cast the argument to its value's type: (int)record->index.

Usage: tools/vararg_check.py [--jobs N]
Exits non-zero if one is found.
"""
import argparse
import concurrent.futures
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import game_flags  # noqa: E402
import gen_sources  # noqa: E402

DECOMP = ROOT / "extern/decomp"
FOUND = re.compile(r"^(\S+?:\d+):\d+: error: (.*\[-Wnon-pod-varargs\])$", re.M)


def check(path):
    r = subprocess.run([game_flags.CXX, "-fsyntax-only", "-w", "-ferror-limit=0", "-DPC_CHECK_VARARGS",
                        *game_flags.compile_args(DECOMP), str(game_flags.GAME_SRC / path)], capture_output=True, text=True)
    return {(m[0].replace(f"{game_flags.GAME_SRC}/", ""), m[1]) for m in FOUND.findall(r.stderr)}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()
    paths = gen_sources.sources(DECOMP)
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        found = sorted(set().union(*pool.map(check, paths)))
    for where, what in found:
        print(f"{where}: {what}")
    print(f"{len(paths)} files, {len(found)} found")
    sys.exit(1 if found else 0)


if __name__ == "__main__":
    main()
