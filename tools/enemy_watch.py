#!/usr/bin/env python3
"""What the enemies do with a player in plain view: reads tours (--parity-tour of the port, original.py record --tour).

    python3 tools/enemy_watch.py TRACE... [--idle]

A chance is a stretch of 4 s or more in which one enemy, alive, has a clear line to the player within 20 m. Per trace:
the chances, and the part of them in which the enemy took the player as its target, fired, turned to face the player,
or did none of these (idle); blind counts the chances in which it could see the player, by the game's own test, for LONG
without a target. --idle lists those, by script class and state.
"""
import argparse
import re
from collections import Counter

NEAR, LONG, FACING = 2000, 120, 40


def chances(path):
    """(enemy, class, records) of each stretch; records are dicts of the V lines' fields."""
    open_, names, done, every = {}, {}, [], 5
    level = 0

    def close(key):
        rows = open_.pop(key)
        if rows[-1]["u"] - rows[0]["u"] >= LONG:
            done.append((key, names.get(key, "?"), rows))

    for line in open(path):
        if line.startswith("PT 0 B"):
            level += 1
            for key in list(open_):
                close(key)
        m = re.match(r"PT (\d+) T E (\d+) class=(\S+)", line)
        if m:
            names[level, int(m[2])] = m[3]
        m = re.match(r"PT (\d+) V (.*)", line)
        if not m:
            continue
        row = {}
        for field in m[2].split():
            name, _, value = field.partition("=")
            row[name] = value if name == "at" else int(value, 16 if name == "flags" else 10)
        row["u"] = int(m[1])
        if row.get("team") == 0 or row.get("cone") == 2578:  # a civilian: on no side, and never set to look
            continue
        key = level, row["id"]
        if key in open_ and row["u"] - open_[key][-1]["u"] > 2 * every:
            close(key)
        if row["clear"] and row["far"] < NEAR:
            open_.setdefault(key, []).append(row)
        elif key in open_:
            close(key)
    for key in list(open_):
        close(key)
    return done


def unseeing(rows):
    """The longest time, in updates, the game's own sight test passed for the player, who was not its target.
    A gag (script state 13) plays its part and looks for nobody."""
    best = start = 0
    for r in rows:
        if r.get("sees") and r["target"] == 0 and r["script"] != 13:
            start = start or r["u"]
            best = max(best, r["u"] - start)
        else:
            start = 0
    return best


def judge(rows):
    target = next((r["u"] - rows[0]["u"] for r in rows if r["target"] == 1), None)
    return {"target": target, "shots": rows[-1]["shots"] - rows[0]["shots"],
            "faces": any(min(r["body"], r["head"]) < FACING for r in rows),
            "unseeing": unseeing(rows), "turned": any(abs(r["body"] - rows[0]["body"]) > 15 for r in rows), "state": max(r["state"] for r in rows)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("traces", nargs="+")
    parser.add_argument("--idle", action="store_true")
    args = parser.parse_args()
    print("%-22s %7s %7s %7s %7s %7s %7s %8s %7s %6s" % ("trace", "enemies", "chances", "target%", "fired%", "facing%", "idle%",
                                                   "s to see", "shots/s", "blind"))
    for path in args.traces:
        found = [(k, n, r, judge(r)) for k, n, r in chances(path)]
        if not found:
            print("%-22s no chances" % path.split("/")[-1])
            continue
        part = lambda f: 100.0 * sum(map(bool, map(f, found))) / len(found)
        idle = [f for f in found if f[3]["target"] is None and not f[3]["shots"]]
        seen = sorted(f[3]["target"] for f in found if f[3]["target"])
        seconds = sum(f[2][-1]["u"] - f[2][0]["u"] for f in found) / 30.0
        print("%-22s %7d %7d %7.0f %7.0f %7.0f %7.0f %8s %7.2f %6d" % (
            path.split("/")[-1], len({f[0] for f in found}), len(found), part(lambda f: f[3]["target"] is not None),
            part(lambda f: f[3]["shots"]), part(lambda f: f[3]["faces"]), 100.0 * len(idle) / len(found),
            "%.1f" % (seen[len(seen) // 2] / 30.0) if seen else "-", sum(f[3]["shots"] for f in found) / seconds,
            sum(f[3]["unseeing"] >= LONG for f in found)))
        if args.idle:
            for key, name, rows, j in [f for f in found if f in idle or f[3]["unseeing"] >= LONG]:
                r = rows[0]
                print("    %d/%d %s from %d for %.0f s: state %s does %s script %s target %s flags %s far %.0f body %d-%d in view %.0f s at %s" % (
                    *key, name, r["u"], (rows[-1]["u"] - r["u"]) / 30.0, *(
                        "/".join("%d" % v for v, _ in Counter(x[f] for x in rows).most_common(4)) for f in ("state", "does", "script", "target", "flags")),
                    r["far"] / 100.0, min(x["body"] for x in rows), max(x["body"] for x in rows), j["unseeing"] / 30.0,
                    r["at"]))


if __name__ == "__main__":
    main()
