"""Tests for tools/squadala_ui_mod.py: the Squadala window mod copied into a v4 tree, and the check of a copy."""

import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import squadala_ui_mod  # noqa: E402


class TestCopy(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.tree = self.tmp.name
        os.makedirs(os.path.join(self.tree, "game", "mods"))
        with open(os.path.join(self.tree, "game", "mods", "tsconfig.base.json"), "w") as f:
            f.write("{}")

    def tearDown(self):
        self.tmp.cleanup()

    def test_the_mod_is_ours_and_a_system_mod_with_ipc(self):
        with open(os.path.join(squadala_ui_mod.SOURCE, "mod.toml"), encoding="utf-8") as f:
            toml = f.read()
        self.assertIn('id = "system/squadala"', toml)
        self.assertIn('author = "daurosk"', toml)
        self.assertIn('"pipe:squadala-ui-{0-65535}-{0-65535}"', toml)
        self.assertIn('entry = "src/main.tsx"', toml)
        self.assertIn("src/main.tsx", squadala_ui_mod.files(squadala_ui_mod.SOURCE))

    def test_copy_then_check_is_clean_and_a_change_is_seen(self):
        self.assertEqual(squadala_ui_mod.main([self.tree, "--check"]), 1)   # missing
        self.assertEqual(squadala_ui_mod.main([self.tree]), 0)
        self.assertEqual(squadala_ui_mod.main([self.tree, "--check"]), 0)
        target = os.path.join(self.tree, squadala_ui_mod.TARGET)
        with open(os.path.join(target, "src", "proto.ts"), "a", encoding="utf-8") as f:
            f.write("// changed\n")
        with open(os.path.join(target, "stray.txt"), "w") as f:
            f.write("x")
        diff = squadala_ui_mod.differences(squadala_ui_mod.SOURCE, target)
        self.assertIn("changed: src/proto.ts", diff)
        self.assertIn("extra: stray.txt", diff)
        self.assertEqual(squadala_ui_mod.main([self.tree]), 0)   # copied again whole: the stray file goes
        self.assertFalse(os.path.exists(os.path.join(target, "stray.txt")))
        self.assertEqual(squadala_ui_mod.main([self.tree, "--check"]), 0)

    def test_stamp_follows_the_files(self):
        # (the builder list's "squadala_ui"; make_kit_hookshot.ps1 Get-KitSquadalaUiStamp makes the same, owner5b 5a)
        self.assertRegex(squadala_ui_mod.stamp(), r"^[0-9a-f]{64}$")
        self.assertEqual(squadala_ui_mod.main(["--stamp"]), 0)
        self.assertEqual(squadala_ui_mod.main([self.tree]), 0)
        target = os.path.join(self.tree, squadala_ui_mod.TARGET)
        self.assertEqual(squadala_ui_mod.stamp(target), squadala_ui_mod.stamp())
        os.makedirs(os.path.join(target, "types"))
        with open(os.path.join(target, "types", "x.d.ts"), "w") as f:
            f.write("x")
        self.assertEqual(squadala_ui_mod.stamp(target), squadala_ui_mod.stamp(), "types/ is not shipped")
        with open(os.path.join(target, "src", "proto.ts"), "a", encoding="utf-8") as f:
            f.write("// changed\n")
        self.assertNotEqual(squadala_ui_mod.stamp(target), squadala_ui_mod.stamp())

    def test_not_a_v4_tree(self):
        with tempfile.TemporaryDirectory() as other:
            self.assertEqual(squadala_ui_mod.main([other]), 2)


if __name__ == "__main__":
    unittest.main()
