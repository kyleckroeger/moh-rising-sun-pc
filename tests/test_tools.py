"""Tests for the Python tools and the documents. Run: python3 -m unittest discover -s tests"""
import re
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import checks  # noqa: E402
import game_src  # noqa: E402
import golden  # noqa: E402
import make_icon  # noqa: E402
import original  # noqa: E402
import package  # noqa: E402
import proto_check  # noqa: E402


class ProtoCheck(unittest.TestCase):
    def test_only_harmful_declarations_are_reported(self):
        harm = proto_check.harm
        self.assertIn("returns i8", harm(("i8", []), "i32", [], True))
        self.assertIsNone(harm(("i8", []), "i32", [], False))          # nobody reads it
        self.assertIsNone(harm(("i32", []), "i8", [], True))           # a narrower read
        self.assertIsNone(harm(("i1", []), "i8", [], True))
        self.assertIn("returns nothing", harm(("void", []), "i32", [], True))
        self.assertIn("argument 2", harm(("void", ["i32", "ptr"]), "void", ["i32", "i32"], False))
        self.assertIn("takes 2", harm(("void", ["i32", "i32"]), "void", ["i32"], False))
        self.assertIsNone(harm(("void", ["ptr", "..."]), "void", ["ptr"], False))

    def test_calls_are_read_from_ir(self):
        ir = ("define dso_local signext i8 @f(i32 noundef %0) #0 {\n  ret i8 1\n}\n"
              "define dso_local i32 @g() #0 {\n  %1 = call i32 @f(i32 noundef 1)\n"
              "  %2 = call noundef i32 @f(i32 noundef 2)\n  ret i32 %2\n}\n")
        defines, calls = proto_check.parse(ir)
        self.assertEqual(defines["f"], ("i8", ["i32"]))
        self.assertEqual(calls, [("f", "i32", ["i32"], False), ("f", "i32", ["i32"], True)])


class GameSource(unittest.TestCase):
    def test_long_becomes_32_bits(self):
        cases = {
            "unsigned long a; long b;": "unsigned int a; int b;",
            "long int a; unsigned long *p;": "int a; unsigned int *p;",
            "long long a; unsigned long long b; long double c;": "long long a; unsigned long long b; long double c;",
            'f("a long way"); // so long\n/* long */ long x;': 'f("a long way"); // so long\n/* long */ int x;',
            "x = 0x10UL + 5L + 7LL;": "x = 0x10U + 5 + 7LL;",
            "int longest, belong;": "int longest, belong;",
            "void* operator new(unsigned long size, long tag);": "void* operator new(__SIZE_TYPE__ size, int tag);",
            "void* operator new[](unsigned int size);": "void* operator new[](__SIZE_TYPE__ size);",
        }
        for before, after in cases.items():
            self.assertEqual(game_src.rewrite(before), after)

    def test_patches_round_trip_and_unsaved_edits_are_kept(self):
        with tempfile.TemporaryDirectory() as d:
            decomp, gen, patches = Path(d, "decomp"), Path(d, "gen"), Path(d, "patches")
            src = decomp / "src/game/a.cpp"
            src.parent.mkdir(parents=True)
            src.write_text("long a;\nint b;\n")
            game_src.prepare(decomp, gen, patches)
            out = gen / "game/src/game/a.cpp"
            self.assertEqual(out.read_text(), "int a;\nint b;\n")
            out.write_text("int a;\nint c;\n")
            with self.assertRaises(SystemExit):
                game_src.prepare(decomp, gen, patches)
            game_src.save([], gen, patches)
            game_src.prepare(decomp, gen, patches)
            self.assertEqual(out.read_text(), "int a;\nint c;\n")
            src.write_text("long a;\nint changed;\n")
            with self.assertRaises(SystemExit):
                game_src.prepare(decomp, gen, patches)


class Golden(unittest.TestCase):
    def test_script_is_fixed_in_frame_order_and_fits_a_command_line(self):
        script = golden.script()
        self.assertEqual(script, golden.script())
        self.assertLess(len(script), 8000)
        starts = [int(re.match(r"\d+", p)[0]) for p in script.split(",")]
        self.assertLess(max(starts), golden.CHANGE)

    def test_every_level_is_recorded(self):
        for level in golden.LEVELS:
            rows = (ROOT / "tests/golden" / (level + ".txt")).read_text().splitlines()
            self.assertEqual(len(rows), golden.FRAMES // 50, level)
            self.assertTrue(all(len(r.split()) == 3 for r in rows), level)


class Original(unittest.TestCase):
    TRACE = "PT 0 S rand=1 path=2\nnoise\nPT 0 P hp=%s pos=3f800000 yaw=1\nPT 5 A 3 state=4 vel=0\n"

    def hashes(self, text):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d, "trace.txt")
            path.write_text(text)
            return original.events(path)

    def test_events_leave_out_positions_but_not_health(self):
        base = self.hashes(self.TRACE % 100)
        self.assertEqual(sorted(base), [0, 5])
        self.assertEqual(base, self.hashes((self.TRACE % 100).replace("3f800000", "3f800001")))
        hurt = self.hashes(self.TRACE % 90)
        self.assertNotEqual(base[0], hurt[0])
        self.assertEqual(base[5], hurt[5])

    def test_floats_show_as_numbers_and_random_numbers_dont(self):
        self.assertEqual(original.value("3f800000", "pos"), "1")
        self.assertEqual(original.value("3f800000", "rand"), "3f800000")

    def test_every_level_is_kept(self):
        for level in golden.LEVELS:
            rows = (ROOT / "tests/parity" / (level + ".txt")).read_text().splitlines()
            updates = [int(r.split()[0]) for r in rows]
            self.assertEqual(updates, sorted(set(updates)))
            self.assertGreaterEqual(updates[-1], 1490, level)


class Checks(unittest.TestCase):
    LINE = "restart in place %d: private %d bytes, %d handles, graphics memory 5 bytes; heaps: 6 bytes in 7 blocks, 8 committed"

    def test_restart_usage_is_read_from_the_log(self):
        self.assertEqual(checks.USAGE.findall(self.LINE % (3, 100, 480)), [("3", "100", "480", "5", "6", "7")])

    def test_presses(self):
        self.assertEqual(checks.presses(10, 40, 10), "10:a,20:a,30:a")

    def test_every_check_is_described(self):
        for name in checks.CHECKS:
            self.assertRegex(checks.__doc__, r"(?m)^  %s " % name)


class Release(unittest.TestCase):
    def test_icon_is_the_scripts(self):
        self.assertEqual((ROOT / "pc/main/moh_rising_sun.ico").read_bytes(), make_icon.build(),
                         "pc/main/moh_rising_sun.ico isn't tools/make_icon.py's: run it, or drop this test for your own icon")

    def test_notices_name_every_license_text(self):
        notices = (ROOT / "THIRD_PARTY_NOTICES.md").read_text()
        cmake = (ROOT / "pc/main/CMakeLists.txt").read_text()
        for kept in (ROOT / "pc/licenses").iterdir():
            self.assertIn("`%s`" % kept.name, notices)
            self.assertIn(kept.stem, cmake)


    def test_package_finds_what_the_exe_loads(self):
        exe = ROOT / "build/windows/moh-rising-sun/moh_rising_sun.exe"
        if not exe.exists():
            self.skipTest("not built")
        loads = package.imports(str(exe))
        self.assertIn("kernel32.dll", loads)
        self.assertNotIn("sdl3.dll", loads)  # loaded after the Visual C++ runtime check
        self.assertIn("sdl3.dll", package.PE(str(exe)).delay_imports())
        package.check_imports(str(exe.parent))  # exits if a DLL is missing
        delayed, built, need = package.check_runtime_first(str(exe.parent))  # exits if the runtime loads first
        self.assertIn("webgpu_dawn.dll", delayed)
        self.assertLessEqual(built, need)

    def test_package_reads_vc_runtime_cpp(self):
        dlls, need = package.vc_runtime_check()
        self.assertIn("vcruntime140.dll", dlls)
        self.assertGreaterEqual(need, (14, 40))  # std::mutex's constexpr constructor (Visual C++ 17.10)

    def test_package_version_is_version_h(self):
        self.assertRegex(package.version(), r"^\d+\.\d+\.\d+")


class Docs(unittest.TestCase):
    """The player and release docs: links to files and headings that exist, and PLAYING.txt fit for Notepad."""

    DOCS = ("README.md", "RELEASE_CHECKLIST.md", "THIRD_PARTY_NOTICES.md", "docs/PORTING.md", "docs/SETTINGS.md", "docs/BUILDING.md",
            "docs/TESTING.md")

    @staticmethod
    def anchors(path):
        """GitHub's anchors for a Markdown file's headings: lower case, punctuation dropped, spaces to dashes, and
        -1, -2... after repeats."""
        seen, out = {}, set()
        fenced = False
        for line in path.read_text(encoding="utf-8").splitlines():
            if line.startswith("```"):
                fenced = not fenced
            m = None if fenced else re.match(r"^#{1,6} +(.*?) *#*$", line)
            if m:
                slug = re.sub(r"[^\w\- ]", "", m.group(1).lower()).replace(" ", "-")
                n = seen.get(slug, 0)
                seen[slug] = n + 1
                out.add(slug if n == 0 else "%s-%d" % (slug, n))
        return out

    def links(self, text):
        text = re.sub(r"```.*?```", "", text, flags=re.S)
        return re.findall(r"\]\(([^)\s]+)\)", text)

    def test_relative_links_and_anchors_resolve(self):
        for doc in self.DOCS:
            for link in self.links((ROOT / doc).read_text(encoding="utf-8")):
                if re.match(r"^[a-z]+:", link):
                    continue
                target, _, anchor = link.partition("#")
                path = (ROOT / doc).parent / target if target else ROOT / doc
                self.assertTrue(path.exists(), "%s links to %s, which isn't there" % (doc, link))
                if anchor:
                    self.assertIn(anchor, self.anchors(path), "%s links to %s: no such heading" % (doc, link))

    def test_playing_txt_reads_in_notepad(self):
        text = (ROOT / "pc/release/PLAYING.txt").read_text(encoding="utf-8")
        self.assertIn("@VERSION@", text.splitlines()[0])  # tools/package.py fills it in
        for n, line in enumerate(text.splitlines(), 1):
            self.assertLessEqual(len(line), 120, "PLAYING.txt line %d is longer than 120 characters" % n)
            self.assertNotIn("`", line, "PLAYING.txt line %d: Markdown in a text file" % n)

    def test_every_setting_is_in_the_settings_document(self):
        code = (ROOT / "pc/main/user_settings.cpp").read_text()
        rows = dict(re.findall(r"^\| `(\w+)` \|.*?\| `([^`]+)` \| [^|]*\|$",
                               (ROOT / "docs/SETTINGS.md").read_text(), re.M))
        kept = dict(re.findall(r'add\(\{\.key = "(\w+)".*?\.fallback = "([^"]+)"', code, re.S))
        self.assertGreater(len(kept), 25)
        self.assertEqual(rows, kept)

    def test_tools_the_documents_name_exist(self):
        for doc in self.DOCS:
            for tool in re.findall(r"\btools/\w+\.(?:py|ps1)", (ROOT / doc).read_text(encoding="utf-8")):
                self.assertTrue((ROOT / tool).exists(), "%s names %s" % (doc, tool))


class Workflow(unittest.TestCase):
    def test_what_the_automatic_build_uploads_is_what_the_build_makes(self):
        text = (ROOT / ".github/workflows/build.yml").read_text()
        cmake = "".join((ROOT / p).read_text() for p in ("CMakeLists.txt", "pc/sdk/CMakeLists.txt", "pc/main/CMakeLists.txt"))
        self.assertIn("moh-rising-sun", cmake)
        for folder in re.findall(r"build/windows/([\w-]+)/", text):
            self.assertIn(folder, ("moh-rising-sun", "pc"))
        for tool in re.findall(r"python3 (tools/\w+\.py)", text):
            self.assertTrue((ROOT / tool).exists(), tool)


if __name__ == "__main__":
    unittest.main()
