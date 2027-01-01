#!/usr/bin/env python3
"""Prints a level's scripts (.sin and .cbs class files) in readable form, for finding what a scene should do.

    python3 tools/script_dis.py DISC_IMAGE LEVEL OUT_DIR    e.g. "/mnt/c/.../disc 1.iso" 1_5 out

Writes every file of the level's archive to OUT_DIR/files and one CLASS.txt per script class to OUT_DIR. Built-in
functions have the names of bsbifunc.cpp's table; the words of a class (little-endian, unlike the rest of the disc) are numbered as the interpreter counts them.
"""
import re, struct, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OPS = ("BNE JMP ADD SUB DIV MULT NEG EQ LT GT LTE GTE AND OR NOT LW SW PUSH POP CAST FNCALL RETURN BREAK NEXTSTATE LG SG "
       "BIF LM SM GP NE TRACE LS").split()


def disc_file(image, wanted):
    with open(image, "rb") as f:
        head = f.read(0x440)
        offset, size = struct.unpack(">II", head[0x424:0x42c])
        f.seek(offset)
        table = f.read(size)
        count = struct.unpack(">I", table[8:12])[0]
        names, stack = table[count * 12:], [(count, "")]
        for i in range(1, count):
            name, start, length = struct.unpack(">III", table[i * 12:i * 12 + 12])
            while i >= stack[-1][0]:
                stack.pop()
            at = name & 0xffffff
            path = stack[-1][1] + names[at:names.index(b"\0", at)].decode("latin1")
            if name >> 24:
                stack.append((length, path + "/"))
            elif path.lower() == wanted.lower():
                f.seek(start)
                return f.read(length)
    sys.exit(f"{wanted} isn't on the disc")


def archive(data):
    if data[:2] == b"\xc0\xfb":
        count, at, wide = struct.unpack(">H", data[4:6])[0], 6, 3
    elif data[:4] in (b"BIGF", b"BIG4"):
        count, at, wide = struct.unpack(">I", data[8:12])[0], 16, 4
    else:
        sys.exit("not an archive")
    for _ in range(count):
        start, size = (int.from_bytes(data[at + k * wide:at + (k + 1) * wide], "big") for k in (0, 1))
        end = data.index(b"\0", at + 2 * wide)
        yield data[at + 2 * wide:end].decode("latin1"), data[start:start + size]
        at = end + 1


def unpack(data):
    """EA's RefPack, if the file is packed."""
    if len(data) < 5 or data[1] != 0xfb or data[0] & 0x3e != 0x10:
        return data
    at = 2 + (3 if data[0] & 1 else 0) + 3
    out = bytearray()
    while True:
        a = data[at]
        if a < 0x80:
            b = data[at + 1]; at += 2
            lit, size, back = a & 3, ((a & 0x1c) >> 2) + 3, ((a & 0x60) << 3) + b + 1
        elif a < 0xc0:
            b, c = data[at + 1:at + 3]; at += 3
            lit, size, back = b >> 6, (a & 0x3f) + 4, ((b & 0x3f) << 8) + c + 1
        elif a < 0xe0:
            b, c, d = data[at + 1:at + 4]; at += 4
            lit, size, back = a & 3, ((a & 0xc) << 6) + d + 5, ((a & 0x10) << 12) + (b << 8) + c + 1
        else:
            at += 1
            lit, size, back = (a & 3 if a >= 0xfc else ((a & 0x1f) << 2) + 4), 0, 0
        out += data[at:at + lit]; at += lit
        for _ in range(size):
            out.append(out[-back])
        if a >= 0xfc:
            return bytes(out)


def builtins():
    text = (ROOT / "build/gen/game/src/script/bsbifunc.cpp").read_text(encoding="latin1")
    return [m[1] for m in re.finditer(r"\{\s*0x[0-9a-f]+,\s*(?:BIFunc_)?(\w+)", text)]


def shown(word):
    signed = word - (1 << 32) if word >> 31 else word
    real = struct.unpack(">f", struct.pack(">I", word))[0]
    return f"{signed}" + (f" ({real:g})" if 1e-4 < abs(real) < 1e7 else f" (0x{word:08x})" if abs(signed) > 65535 else "")


def class_text(name, sin, cbs, bifs):
    u16 = lambda b, o: struct.unpack_from("<H", b, o)[0]
    u32 = lambda b, o: struct.unpack_from("<I", b, o)[0]
    out = [f"class {name}, parent {cbs[36:100].split(chr(0).encode())[0].decode('latin1') or 'none'}"]
    levels, strings, table = u16(sin, 188), u32(sin, 192), u32(sin, 196)
    texts, at = [], 264 + 4 * strings
    for i in range(strings):
        start = u32(sin, table + 4 * i)
        texts.append(sin[start:sin.index(b"\0", start)].decode("latin1"))
        at += (len(texts[-1]) + 4) & ~3
    level_at, at = at, at + 28 * levels
    entries = {}
    for i in range(levels):
        o = level_at + 28 * i
        states, words, initial, inherited = u16(sin, o + 12), u16(sin, o + 20), u16(sin, o + 22), sin[o + 24]
        out.append(f"level {i}: {states} states, starts in {initial}, {words} globals, {inherited} inherited code blocks")
        at += 4 * (inherited + 1)
        marks = [u32(sin, at + 4 * j) for j in range(states)]
        at += 4 * states
        rows = {}
        for j, mark in enumerate(marks):
            if mark < 0xfffffffe:
                rows[j] = (u32(sin, at), u16(sin, at + 12), sin[at + 14], sin[at + 15], sin[at + 16])
                at += 20
        for part in ("event", "message"):
            for j, row in rows.items():
                if part == "event":
                    out.append(f"  state {j}: code {row[0] >> 24}:{row[0] & 0xffffff}, parent {row[1]}, depth {row[2]}")
                    entries.setdefault((i, row[0]), []).append(f"state {j}")
                for _ in range(row[4] if part == "event" else row[3]):
                    code = u32(sin, at)
                    if part == "event":
                        what = f"state {j} event {u16(sin, at + 4)} bucket {sin[at + 6]} flags {sin[at + 7]}"
                        at += 8
                    else:
                        what = f"state {j} message {u16(sin, at + 8)} match {shown(u32(sin, at + 4))} kind {sin[at + 10]}"
                        at += 12
                    out.append(f"    {what}: code {code >> 24}:{code & 0xffffff}")
                    entries.setdefault((i, code), []).append(what)
    at = 104
    for i in range(u32(cbs, 100)):
        count = u32(cbs, at)
        code = struct.unpack_from(f"<{count}I", cbs, at + 4)
        at += 4 + 4 * count
        block = sin[level_at + 28 * i + 24] if i < levels else 0
        out.append(f"\ncode of level {i}, block {block}, {count} words")
        w = 0
        while w < count:
            for what in entries.get((i, block << 24 | w), []):
                out.append(f"-- {what}")
            word = code[w]
            op, arg = word & 0xff, word >> 16
            signed = arg - 65536 if arg & 0x8000 else arg
            label = OPS[op] if op < len(OPS) else f"?{op}"
            line = f"{w:6} {label:9} "
            step = 1
            if label in ("BNE", "JMP", "BREAK"):
                line += f"-> {w + signed}"
            elif label == "PUSH" and w + 1 < count:
                line, step = line + shown(code[w + 1]), 2
            elif label == "FNCALL" and w + 1 < count:
                line, step = line + f"{code[w + 1] >> 24}:{code[w + 1] & 0xffffff} args {arg & 0xff}", 2
            elif label == "BIF":
                line += bifs[arg] if arg < len(bifs) else str(arg)
            elif label == "LS":
                line += repr(texts[arg]) if arg < len(texts) else str(arg)
            elif label in ("LW", "SW", "LG", "SG", "LM", "SM", "POP", "CAST"):
                line += str(signed)
            elif label == "GP":
                line += f"{arg & 0xff}{' of frame 3' if arg >> 8 else ''}"
            elif label == "RETURN":
                line += f"args {arg >> 8} value {arg & 0xff}"
            out.append(line)
            w += step
    return "\n".join(out) + "\n"


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    image, level, folder = sys.argv[1], sys.argv[2], Path(sys.argv[3])
    (folder / "files").mkdir(parents=True, exist_ok=True)
    files = {}
    for name, data in archive(disc_file(image, f"DATA/{level.split('_')[0]}/{level}/level.viv")):
        files[name.lower()] = unpack(data)
        (folder / "files" / name.replace("/", "_").replace("\\", "_")).write_bytes(files[name.lower()])
    bifs, done, bad = builtins(), 0, []
    for name, data in files.items():
        base = name[:-4]
        if name.endswith(".sin") and base + ".cbs" in files:
            try:
                (folder / (base.replace("/", "_") + ".txt")).write_text(class_text(base, data, files[base + ".cbs"], bifs))
                done += 1
            except (IndexError, struct.error, ValueError) as error:
                bad.append(f"{name}: {error}")
    print(f"{len(files)} files, {done} classes, {len(bifs)} built-ins", *bad[:10], sep="\n")


if __name__ == "__main__":
    main()
