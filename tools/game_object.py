#!/usr/bin/env python3
"""The compiler launcher for game code (pc/main/CMakeLists.txt): compiles, then moves what the compiler put in the
object's .bss and .data into sections of the port's own.

Game code's globals go to .gdata and .gbss (pc/game_prelude.h), but #pragma clang section doesn't reach the guard
variables of function-local statics, which the compiler leaves in .bss with the host's. A restart of the game inside
the process has to put those back too, as a new process has them, so they go to .pchostz (and anything in .data to
.pchost, with the PC_HOST_STATIC statics).

The game's static constructors go from .ctors, which Windows' start-up code runs before main(), to .gctor, which
pc/main/game_constructors.cpp runs when the SDK is ready.

llvm-objcopy can't rename COFF sections, so this renames them in the object's section table: the names are 8 bytes
there, and the new ones fit.

It also refuses an object that calls the C++ library's operator new or delete: the game's are pcGameNew and so on
(pc/game_prelude.h), and memory from one heap freed in the other damages it. The compiler falls back to the library's
name in one case: when the code takes the operator's address after <new> is included. A lambda that calls it is right.

And it fuses products with sums where the original's compiler did, and only there (game_flags.py has
-ffp-contract=fast, which alone is too eager). The last bit decides whether the player touches the ground. That compiler

  - fuses a*b - c, but never c - a*b: its program doesn't have one fnmsubs;
  - doesn't fuse a product that is written to memory, as in "direction *= t; closest += direction": the product is
    needed there. Clang keeps such vectors in registers and fuses. A float of the function's own is in a register in both,
    and so is a member that is written over at once, as in "p.x = a.x * b.x; p.x += a.y * b.y".

Clang has no options for that, but its intermediate code says for each operation whether it may be fused ("contract"):

The original built some files, the player's and the matrices' among them, with -ffast-math (they have
PC_ORIGINAL_FAST_MATH here), and that compiler then moves constants in products: x / C becomes x * (1 / C), (x * C) * b
becomes x * (b * C), and a * (x * C) becomes (a * C) * x. So do we, in the first step.

  1. compiled without optimising, products that are stored lose the word, and so does every subtraction: optimising can
     turn c - a*2 into c + a*-2, which would be fused as a sum;
  2. optimised; then a*b - c gets it back, and a*b + -2, which was a*b - 2;
  3. made into an object, which follows the words (-ffp-contract=on).
"""

import os
import re
import struct
import subprocess
import sys

RENAMES = {b".bss": b".pchostz", b".data": b".pchost", b".ctors": b".gctor$m"}


HOST_OPERATORS = {b"_Znwy", b"_Znay", b"_ZdlPv", b"_ZdaPv", b"_ZdlPvy", b"_ZdaPvy"}


def host_operators(data, at, count, size):
    """The C++ library's operators among the undefined names of a symbol table of count entries of size bytes."""
    strings = at + count * size
    found = set()
    i = 0
    while i < count:
        entry = at + i * size
        name = bytes(data[entry:entry + 8])
        if name[:4] == b"\0\0\0\0":
            start = strings + struct.unpack_from("<I", name, 4)[0]
            name = bytes(data[start:data.index(0, start)])
        else:
            name = name.rstrip(b"\0")
        section = struct.unpack_from("<i" if size == 20 else "<h", data, entry + 12)[0]
        if section == 0 and name in HOST_OPERATORS:
            found.add(name.decode())
        i += 1 + data[entry + size - 1]  # the auxiliary entries
    return sorted(found)


def finish_object(path):
    with open(path, "r+b") as f:
        data = bytearray(f.read())
        if len(data) >= 56 and struct.unpack_from("<HH", data, 0) == (0, 0xFFFF):  # /bigobj
            sections = struct.unpack_from("<I", data, 44)[0]
            table = 56
            symbols = struct.unpack_from("<II", data, 48) + (20,)
        else:
            sections = struct.unpack_from("<H", data, 2)[0]
            size_of_optional = struct.unpack_from("<H", data, 16)[0]
            table = 20 + size_of_optional
            symbols = struct.unpack_from("<II", data, 8) + (18,)
        host = host_operators(data, *symbols)
        changed = False
        for i in range(sections):
            at = table + 40 * i
            name = bytes(data[at:at + 8]).rstrip(b"\0")
            new = RENAMES.get(name)
            if new is not None:
                data[at:at + 8] = new.ljust(8, b"\0")
                changed = True
        if changed:
            f.seek(0)
            f.write(data)
    return host


VALUE = r"(%[\w.]+|[-+\w.]+)"
SUBTRACT = re.compile(r"^(  %[\w.]+ = fsub )((?:\w+ )*?)contract ", re.M)
RESULT = re.compile(r"^  (%[\w.]+) = (\w+) (.*)$")
OPERANDS = re.compile(r"^((?:[a-z]+ )*)(float|double) " + VALUE + ", " + VALUE)


NAME = re.compile(r"%[\w.]+")
LOCAL = re.compile(r"^  (%[\w.]+) = alloca (?:float|double)\b")
STORE = re.compile(r"^  store (?:volatile )?(?:float|double) (%[\w.]+), ptr (%[\w.]+)")
LOAD = re.compile(r"^  %[\w.]+ = load (?:float|double), ptr (%[\w.]+)")
ADDRESS = re.compile(r"^  (%[\w.]+) = (getelementptr .*|load ptr, .*)$")
PRODUCT = re.compile(r"^  (%[\w.]+) = fmul ")


def keep_stored(function):
    """The lines of an unoptimised function, with the products it writes to memory marked as not to be fused."""
    local, elsewhere, stores, products, places = set(), set(), [], {}, {}
    ends = [0]  # where straight code stops: at labels, branches and calls
    for i, line in enumerate(function):
        if m := LOCAL.match(line):
            local.add(m[1])
        elif m := STORE.match(line):
            stores.append((i, m[1], m[2]))
        elif m := PRODUCT.match(line):
            products[m[1]] = i
        elif not LOAD.match(line) and "llvm.lifetime" not in line and "#dbg_" not in line:
            elsewhere.update(NAME.findall(line))  # an address that is passed on is memory
            if m := ADDRESS.match(line):  # what the address is made of, the same for the same member
                places[m[1]] = NAME.sub(lambda n: places.get(n[0], n[0]), m[2].split(", !")[0].split(", align")[0])
            elif not line.startswith("    ") and (line[0] != " " or " call " in line or line.startswith("  br ")):
                ends.append(i)
    for n, (at, value, to) in enumerate(stores):
        if value not in products or to in local and to not in elsewhere:
            continue
        place = places.get(to, to)
        end = next((e for e in ends if e > at), len(function))
        if any(i < end and places.get(t, t) == place for i, _, t in stores[n + 1:]):
            continue
        function[products[value]] = function[products[value]].replace(" contract ", " ", 1)
    return function


MULTIPLY = re.compile(r"^  (%[\w.]+) = (fmul|fdiv) ((?:[a-z]+ )*)(float|double) " + VALUE + ", " + VALUE + "(.*)$")


def constant_text(value, kind):
    if kind == "float":
        value = struct.unpack("<f", struct.pack("<f", value))[0]
    return "0x" + struct.pack(">d", value).hex().upper()


def move_constants(function):
    """The products of an unoptimised function as the original's compiler's -ffast-math orders them."""
    uses = {}
    for line in function:
        if "#dbg_" not in line:
            for name in NAME.findall(line):
                uses[name] = uses.get(name, 0) + 1
    trees = {}  # a product: its two sides, each a name, a constant or another product
    made = 0

    def side(text, kind):
        value = constant(text)
        if value is not None:
            return value
        return trees[text] if uses.get(text) == 2 and trees.get(text, (0, 0, ""))[2] == kind else text

    def multiply(a, b, kind):
        if isinstance(a, float):
            a, b = b, a
        if isinstance(a, tuple) and isinstance(a[1], float):
            inner = a[1] * b if isinstance(b, float) else multiply(b, a[1], kind)
            return (a[0], inner, kind)
        if isinstance(b, tuple) and isinstance(b[1], float):
            return (multiply(a, b[1], kind), b[0], kind)
        return (a, b, kind)

    for i, line in enumerate(function):
        m = MULTIPLY.match(line)
        if not m:
            continue
        name, what, flags, kind, a, b, rest = m.groups()
        a, b = side(a, kind), side(b, kind)
        if what == "fdiv":
            if not isinstance(b, float) or b == 0 or isinstance(a, float):
                continue
            b = 1 / b
            if kind == "float":
                b = struct.unpack("<f", struct.pack("<f", b))[0]
        elif isinstance(a, float) and isinstance(b, float):
            continue
        tree = trees[name] = multiply(a, b, kind)
        lines = []

        def write(node, result=None):
            nonlocal made
            if isinstance(node, float):
                return constant_text(node, kind)
            if isinstance(node, str):
                return node
            sides = [write(n) for n in node[:2]]
            if result is None:
                made += 1
                result = f"%moved.{made}"
            lines.append(f"  {result} = fmul {flags}{kind} {sides[0]}, {sides[1]}{rest}\n")
            return result

        write(tree, name)
        function[i] = "".join(lines)
    return [l for line in function for l in line.splitlines(keepends=True)]


def mark_unfused(text, fast_math=False):
    out, function = [], None
    for line in SUBTRACT.sub(r"\1\2", text).splitlines(keepends=True):
        if line.startswith("define "):
            function = []
        if function is None:
            out.append(line)
            continue
        function.append(line)
        if line.startswith("}"):
            out += keep_stored(move_constants(function) if fast_math else function)
            function = None
    return "".join(out)


def constant(value):
    """The number an operand is, or None if it is another operation's result."""
    if value.startswith("0x"):
        return struct.unpack(">d", bytes.fromhex(value[2:]))[0]
    try:
        return float(value)
    except ValueError:
        return None


def fuse_differences(text):
    """a*b - c may be fused, in optimised code whose subtractions may not."""
    lines = text.splitlines(keepends=True)
    start = 0
    for end, line in enumerate(lines):
        if line.startswith("define "):
            start = end
        elif line.startswith("}"):
            uses = {}
            for name in NAME.findall("".join(l for l in lines[start:end] if "#dbg_" not in l)):
                uses[name] = uses.get(name, 0) + 1
            products = {}
            for i in range(start, end):
                if not lines[i].startswith(" "):
                    products = {}  # another block: neither compiler fuses across
                m = RESULT.match(lines[i])
                operands = OPERANDS.match(m[3]) if m and m[2] in ("fmul", "fsub", "fadd") else None
                if not operands:
                    continue
                if m[2] == "fmul":
                    by = constant(operands[4])
                    if uses[m[1]] == 2 and "contract" in operands[1]:  # where it is made, and one use
                        products[m[1]] = by is not None and by < 0  # by a negative number: it was c - a*b
                elif "contract" not in operands[1] and operands[3] in products and (
                        m[2] == "fsub" or constant(operands[4]) is not None and not products[operands[3]]):
                    lines[i] = lines[i].replace(f"= {m[2]} ", f"= {m[2]} contract ", 1)
    return "".join(lines)


def compile_game(args, out):
    """The compiler's work in three steps (above). Its exit code."""
    text = out + ".ll"
    try:
        first = [text if a == out else a for a in args if a != "-c"]
        result = subprocess.run([*first, "-S", "-emit-llvm", "-Xclang", "-disable-llvm-passes"]).returncode
        if result != 0:
            return result
        with open(text, encoding="latin-1") as f:
            code = f.read()
        code = mark_unfused(code, "-DPC_ORIGINAL_FAST_MATH" in args)
        # What still counts once the source is read.
        keep = [a for a in args[1:] if re.match(r"-O|-g|-m|-f(no-)?(slp-)?vectorize|--target|-fno-delete-null|-fdebug", a)]
        rest = [args[0], *keep, "-ffp-contract=on", "-w", "-x", "ir", "-", "-o"]
        done = subprocess.run([*rest, "-", "-S", "-emit-llvm"], input=code.encode("latin-1"), stdout=subprocess.PIPE)
        if done.returncode != 0:
            return done.returncode
        code = fuse_differences(done.stdout.decode("latin-1"))
        return subprocess.run([*rest, out, "-c", "-Xclang", "-disable-llvm-passes"], input=code.encode("latin-1")).returncode
    finally:
        if os.path.exists(text):
            os.remove(text)


def main():
    args = sys.argv[1:]
    out = args[args.index("-o") + 1] if "-o" in args[:-1] else ""
    if "-c" in args and "-ffp-contract=fast" in args and out.endswith((".obj", ".o")):
        result = compile_game(args, out)
    else:
        result = subprocess.run(args).returncode
    if result != 0:
        return result
    for i, arg in enumerate(args):
        if arg == "-o" and i + 1 < len(args):
            out = args[i + 1]
            break
        if arg.startswith("-o") and len(arg) > 2:
            out = arg[2:]
            break
    else:
        return 0  # nothing written (a dependency scan, say)
    if out.endswith(".obj") or out.endswith(".o"):
        host = finish_object(out)
        if host:
            os.remove(out)
            print(f"{out}: error: game code uses the C++ library's {', '.join(host)}; see tools/game_object.py",
                  file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
