# SPDX-License-Identifier: BSD-2-Clause-Patent
import pathlib, struct, subprocess, sys, tempfile, unittest

CHECK = pathlib.Path(__file__).resolve().parents[2] / "scripts/check-tb321fu-link-objects.py"

def obj(platform=2, version=0x1b0000, subtype=0x80000002, cpu=0x0100000c):
    cmd = struct.pack("<6I", 0x32, 24, platform, version, 0x1b0000, 0)
    return struct.pack("<8I", 0xfeedfacf, cpu, subtype, 1, 1, len(cmd), 0, 0) + cmd

class LinkObjectTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.tree = pathlib.Path(self.tmp.name)
        self.root = self.tree / "obj"
        self.root.mkdir()
        self.filelist = self.root / "link.filelist"

    def run_check(self, entries, extra=()):
        self.filelist.write_text("\n".join(map(str, entries))+"\n", encoding="utf-8")
        return subprocess.run([sys.executable, str(CHECK), "--tree", str(self.tree),
                               "--object-dir", str(self.root), "--platform", "2",
                               "--version", "27.0", *extra], capture_output=True, text=True)

    def test_all_objects_and_explicit_extras(self):
        for name in ("one.o", "two.o", "version.o"):
            (self.root/name).write_bytes(obj())
        run = self.run_check(["one.o", self.root/"two.o"], ["--extra-object", "version.o"])
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn("3/3", run.stdout)

    def test_mixed_cache_rejected_even_last_entry(self):
        (self.root/"good.o").write_bytes(obj())
        for data in (obj(version=0x110000), obj(platform=1), obj(subtype=0), obj(cpu=7), obj()[:-1],
                     obj()[:32] + struct.pack("<II", 0x32, 0) + obj()[40:]):
            (self.root/"bad.o").write_bytes(data)
            run = self.run_check(["good.o", "bad.o"])
            self.assertEqual(run.returncode, 1, run.stderr)
            self.assertIn("1/2", run.stdout)

    def test_missing_empty_and_foreign(self):
        self.assertEqual(self.run_check([]).returncode, 1)
        self.assertEqual(self.run_check(["missing.o"]).returncode, 1)
        with tempfile.TemporaryDirectory() as td:
            outside = pathlib.Path(td)/"unrelated.o"
            outside.write_bytes(obj())
            alias = self.root/"alias.o"
            try:
                alias.symlink_to(outside)
            except OSError as exc:
                if getattr(exc, "winerror", None) != 1314:
                    raise
                # Windows without developer mode: still test a real redirect outside the tree.
                import _winapi
                _winapi.CreateJunction(td, str(self.root/"redirect"))
                alias = self.root/"redirect"/outside.name
            for entry in (outside, alias.relative_to(self.root)):
                run = self.run_check([entry])
                self.assertEqual(run.returncode, 1, run.stderr)
                self.assertIn("outside tree", run.stdout)

if __name__ == "__main__":
    unittest.main()
