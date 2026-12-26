#!/usr/bin/env python3
"""Group the game files' compile errors by cause, to see what to fix next.

Usage: tools/error_summary.py [--only SUBSTR] [--top N]
"""
import argparse
import collections
import concurrent.futures
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compile_check as cc  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("--only", default="")
ap.add_argument("--top", type=int, default=40)
a = ap.parse_args()
c = cc.gen_sources.c_sources(cc.DECOMP)
paths = [p for p in cc.gen_sources.sources(cc.DECOMP) if a.only in p]
with concurrent.futures.ThreadPoolExecutor(4) as pool:
    errors = dict(zip(paths, pool.map(lambda p: cc.check(p, p in c), paths)))
files = collections.defaultdict(set)
for p, es in errors.items():
    for e in es:
        files[re.sub(r"^.*?(build/gen/game/|extern/)", "", e)].add(p)
for e, ps in sorted(files.items(), key=lambda kv: -len(kv[1]))[:a.top]:
    print(len(ps), e[:230])
folder = collections.Counter(p.split("/")[1] for p, es in errors.items() if es)
print("failing by folder:", dict(folder.most_common()))
print(f"{sum(not e for e in errors.values())} of {len(paths)} compile; {len(files)} distinct errors")
