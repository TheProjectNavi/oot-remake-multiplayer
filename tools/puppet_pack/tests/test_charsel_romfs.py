"""fix-linux-charsel-n-key-0142: the Linux kit's Character Select step takes only the files it reads out of the game
file (.nup), with the list of every game file for part_check, and the reader lists each folder once."""
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, TOOLS)
sys.path.insert(0, os.path.join(TOOLS, "puppet_pack"))

import nup  # noqa: E402
from puppet_pack import part_check as pc  # noqa: E402

CHARSEL_SH = os.path.join(TOOLS, "release", "kit", "linux-longshot", "scripts", "charsel.sh")


def nup_code():
    with open(CHARSEL_SH, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r"^CHARSEL_NUP_PY='\n(.*?)\n'$", text, re.S | re.M)
    assert m, "CHARSEL_NUP_PY not found in charsel.sh"
    return m.group(1)


def raw(b):
    return (b, nup.CODEC_RAW)


class CharselRomfsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        t = self.tmp.name
        self.game = os.path.join(t, "game.nup")
        base = {"Pack/ZsDic.pack.zs": raw(b"dict"), "System/Resource/a.rsizetable.zs": raw(b"sizes"),
                "Model/Src.bfres.zs": raw(b"old src"), "Model/Kept.bfres.zs": raw(b"kept"),
                "Tex/Big.bntx.zs": raw(b"x" * 4096), "Sound/Other.bwav": raw(b"s")}
        update = {"Model/Src.bfres.zs": (b"new src", nup.CODEC_ZSTD)}
        tid = 0x0100000000010000
        nup.write_nup(self.game, [(tid, 0, nup.KIND_BASE, base), (tid | 0x800, 0x20000, nup.KIND_UPDATE, update)])
        self.mod = os.path.join(t, "mod")
        os.makedirs(os.path.join(self.mod, "romfs", "Model"))
        with open(os.path.join(self.mod, "romfs", "Model", "Kept.bfres.zs"), "wb") as f:
            f.write(b"his")
        self.recipes = os.path.join(t, "recipes.json")
        with open(self.recipes, "w", encoding="utf-8") as f:
            f.write('{"files": [{"path": "Model/Made.bfres.zs", "sources": [["Model/Src.bfres.zs", 7, "x"]]}]}')
        self.out = os.path.join(t, "romfs")

    def run_code(self, *extra):
        return subprocess.run([sys.executable, "-I", "-B", "-c", nup_code(), os.path.join(TOOLS, "puppet_pack"),
                               self.game, self.out, *extra], capture_output=True, text=True, check=True).stdout

    def files(self):
        return pc.files_under(self.out)

    def test_only_what_the_kit_reads_with_the_list_of_every_game_file(self):
        said = self.run_code(self.mod, self.recipes)
        self.assertEqual(self.files(), {nup.GAME_FILES, "Pack/ZsDic.pack.zs", "System/Resource/a.rsizetable.zs",
                                        "Model/Src.bfres.zs", "Model/Kept.bfres.zs"})
        with open(os.path.join(self.out, "Model", "Src.bfres.zs"), "rb") as f:
            self.assertEqual(f.read(), b"new src")   # (the update wins)
        self.assertIn("4 of 4 files", said)
        self.assertFalse(os.path.exists(self.out + ".part"))
        self.assertEqual(pc.game_files(self.out), {"Pack/ZsDic.pack.zs", "System/Resource/a.rsizetable.zs",
                                                   "Model/Src.bfres.zs", "Model/Kept.bfres.zs", "Tex/Big.bntx.zs",
                                                   "Sound/Other.bwav"})

    def test_no_recipes_takes_the_mods_paths(self):
        self.run_code(self.mod, "")
        self.assertEqual(self.files(), {nup.GAME_FILES, "Pack/ZsDic.pack.zs", "System/Resource/a.rsizetable.zs",
                                        "Model/Kept.bfres.zs"})

    def test_no_mod_takes_everything_as_before(self):
        self.run_code()
        self.assertEqual(len(self.files()), 6)
        self.assertEqual(pc.game_files(self.out), self.files())

    def test_reader_lists_a_folder_once_and_hands_out_copies(self):
        with nup.Nup(self.game) as n:
            calls = []
            entries = n._entries
            n._entries = lambda i: (calls.append(i), entries(i))[1]
            for _ in range(3):
                n.read("Model/Src.bfres.zs")
                n.read("Model/Kept.bfres.zs")
            first = len(calls)
            n.read("Model/Src.bfres.zs")
            self.assertEqual(len(calls), first)
            got = n.listdir("Model")
            got.clear()
            self.assertIn("Src.bfres.zs", n.listdir("Model"))


if __name__ == "__main__":
    unittest.main()
