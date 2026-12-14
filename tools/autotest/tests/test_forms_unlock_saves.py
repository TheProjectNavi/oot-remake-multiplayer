"""Tests for tools/autotest/forms_unlock_saves.py on made-up saves laid out as the owner kits' (v4 home, v3 game)."""
import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import forms_unlock_saves as fu  # noqa: E402
import save_flags as sf  # noqa: E402
from test_save_flags import make_save  # noqa: E402

USER = "5a3c9e1f0b7d24680000000000000001"


class FormsUnlockSaves(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        self.rows = fu.targets()
        self.stamp = "20261209-000000"
        self.log = []

    def tearDown(self):
        self.tmp.cleanup()

    def save(self, rel, counts=None, drop=()):
        """A save under root/rel with every counter (0 unless in counts) and a bool with the same hash as the first."""
        counts = counts or {}
        ints = [(h, counts.get(a, 0)) for a, h, _ in self.rows if a not in drop] + [(0x11111111, 5)]
        data = make_save({0: [(self.rows[0][1], 0)], 2: ints})
        path = os.path.join(self.root, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def run_it(self, check=False):
        return fu.unlock([self.root], check=check, rows=self.rows, stamp=self.stamp, say=self.log.append)

    def test_table_matches_module(self):
        names = [a for a, _, _ in self.rows]
        self.assertEqual(len(names), len(set(names)))
        self.assertGreater(len(names), 50)
        self.assertIn(("Enemy_Wolfos", 2390730896, 8), self.rows)
        self.assertTrue(all(n >= 1 for _, _, n in self.rows))

    def test_v4_home_and_v3_game_all_unlocked(self):
        paths = [self.save(f"profile/saves/save/{USER}/slot_00/progress.sav"),
                 self.save(f"profileB/saves/save-work/{USER}-coop/slot_01/progress.sav"),
                 self.save(f"user/save/{USER}/slot_02/progress.sav", counts={"Enemy_Stalchild": 99})]
        before = [sf.read_file(p) for p in paths]
        self.assertEqual(self.run_it(), (3, 3, 0))
        for p, old in zip(paths, before):
            data = sf.read_file(p)
            self.assertEqual(len(data), len(old))
            for actor, h, needed in self.rows:
                want = 99 if (actor == "Enemy_Stalchild" and "user" in p) else needed
                self.assertEqual(sf.get(data, 2, h), want, actor)
            self.assertEqual(sf.get(data, 2, 0x11111111), 5)          # other Ints untouched
            self.assertEqual(sf.get(data, 0, self.rows[0][1]), 0)    # a Bool with a counter's hash untouched
            backup = os.path.join(self.root, fu.BACKUP, self.stamp, os.path.relpath(p, self.root))
            self.assertEqual(sf.read_file(backup), old)

    def test_idempotent(self):
        p = self.save(f"profile/saves/save/{USER}/slot_00/progress.sav")
        self.run_it()
        after = sf.read_file(p)
        self.stamp = "20261209-000001"
        self.assertEqual(self.run_it(), (1, 0, 0))
        self.assertEqual(sf.read_file(p), after)
        self.assertFalse(os.path.exists(os.path.join(self.root, fu.BACKUP, self.stamp)))
        self.assertEqual(self.run_it(check=True), (1, 0, 0))

    def test_check_writes_nothing(self):
        p = self.save(f"user/save/{USER}/slot_00/progress.sav")
        old = sf.read_file(p)
        self.assertEqual(self.run_it(check=True), (1, 1, 0))
        self.assertEqual(sf.read_file(p), old)
        self.assertFalse(os.path.exists(os.path.join(self.root, fu.BACKUP)))

    def test_missing_counter_left_alone(self):
        p = self.save(f"user/save/{USER}/slot_00/progress.sav", drop={"Enemy_Wolfos"})
        old = sf.read_file(p)
        self.assertEqual(self.run_it(), (1, 0, 1))
        self.assertEqual(sf.read_file(p), old)

    def test_backup_folders_skipped(self):
        self.save(f"{fu.BACKUP}/x/user/save/{USER}/slot_00/progress.sav")
        self.save(f"autotest-save-backup/slot_00/progress.sav")
        self.save(f"coop-test-save-kept/slot_00/progress.sav")
        self.assertEqual(self.run_it(), (0, 0, 1))  # (no save found: a problem)

    def test_not_a_save(self):
        p = os.path.join(self.root, "user", "save", USER, "slot_00", "progress.sav")
        os.makedirs(os.path.dirname(p))
        with open(p, "wb") as f:
            f.write(b"\x00" * 64)
        self.assertEqual(self.run_it(), (1, 0, 1))

    def test_main_exit_codes(self):
        self.save(f"user/save/{USER}/slot_00/progress.sav")
        self.assertEqual(fu.main(["--check", self.root]), 1)
        self.assertEqual(fu.main([self.root]), 0)
        self.assertEqual(fu.main(["--check", self.root]), 0)
        self.assertEqual(fu.main([os.path.join(self.root, "nope")]), 2)


if __name__ == "__main__":
    unittest.main()
