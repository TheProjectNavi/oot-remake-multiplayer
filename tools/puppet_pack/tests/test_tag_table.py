"""PvP gap 3 (pvp-cursor): the game's actor tag table (tag_table.py) and the _Pvp actors' LockOnCursorAsEnemy."""

import glob
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import byml, tag_table as tt  # noqa: E402

__all__ = ["TagTableTest"]   # (only the test class, should another test file import this one with *)

A, S = tt.ACTOR_PREFIX, tt.ACTOR_SUFFIX
SCENE = ("Work/Scene/", "Castle", ".engine__scene__SceneParam.gyml")
TAGS = ["Amos", "IsGamePlayer", tt.LOCK_ON_ENEMY, "Zzz"]


def game_like():
    """A small table shaped as the game's: Actor rows then a Scene row, tags sorted."""
    rows = [(A, "Enemy_Amos", S, frozenset({"Amos"})), (A, "Obj_AttentionRock_A_01", S, frozenset({tt.LOCK_ON_ENEMY})),
            (A, "Player_Child", S, frozenset({"IsGamePlayer"})), (*SCENE, frozenset({"Zzz"}))]
    return byml.dumps(tt.table(rows, TAGS))


def bit(doc, row, tag):
    b = row * len(doc["TagList"]) + tag
    return (bytes(doc["BitTable"].v)[b >> 3] >> (b & 7)) & 1


class TagTableTest(unittest.TestCase):
    def test_layout_is_the_games(self):
        # BitTable bit row * tags + tag, low bit first; RankTable per tag ceil(rows / 32) u32, inclusive block counts.
        doc = byml.loads(game_like())
        self.assertEqual(sorted(doc), sorted(tt.KEYS))
        self.assertEqual(doc["PathList"][:3], [A, "Enemy_Amos", S])
        self.assertEqual(doc["PathList"][-3:], list(SCENE))
        self.assertEqual(len(bytes(doc["BitTable"].v)), (4 * 4 + 7) // 8)
        self.assertEqual(bit(doc, 1, TAGS.index(tt.LOCK_ON_ENEMY)), 1)
        self.assertEqual(bit(doc, 0, TAGS.index(tt.LOCK_ON_ENEMY)), 0)
        self.assertEqual(struct.unpack("<4I", bytes(doc["RankTable"].v)), (1, 1, 1, 1))

    def test_rank_counts_are_inclusive_per_32_rows(self):
        rows = [(A, f"Obj_{i:03}", S, frozenset({"Amos"} if i % 3 == 0 else ())) for i in range(70)]
        doc = tt.table(rows, ["Amos"])
        self.assertEqual(struct.unpack("<3I", bytes(doc["RankTable"].v)), (11, 22, 24))

    def test_a_pvp_actor_gets_a_row_with_only_the_tag_in_order(self):
        old = game_like()
        new, added = tt.with_tag(old, ["CoopPuppet_Child_Pvp", "CoopNative_Adult_Pvp", "Obj_AttentionRock_A_01"])
        self.assertEqual(added, ["CoopNative_Adult_Pvp", "CoopPuppet_Child_Pvp"])
        self.assertFalse(tt.has_tag(old, "CoopPuppet_Child_Pvp"))
        rows = tt.rows_of(byml.loads(new))
        self.assertEqual([r[:3] for r in rows], sorted(r[:3] for r in rows))   # (PathList is searched by halves)
        got = {r[1]: r[3] for r in rows}
        self.assertEqual(got["CoopPuppet_Child_Pvp"], {tt.LOCK_ON_ENEMY})
        self.assertEqual(got["CoopNative_Adult_Pvp"], {tt.LOCK_ON_ENEMY})
        self.assertEqual(got["Player_Child"], {"IsGamePlayer"})     # the game's rows keep their own tags
        self.assertEqual(got["Enemy_Amos"], {"Amos"})
        self.assertEqual(got["Castle"], {"Zzz"})
        self.assertEqual(byml.loads(new)["TagList"], TAGS)

    def test_a_table_without_the_tag_is_refused(self):
        with self.assertRaises(tt.TagError):
            tt.with_tag(byml.dumps(tt.table([(A, "X", S, frozenset())], ["Amos"])), ["X_Pvp"])
        with self.assertRaises(tt.TagError):
            tt.rows_of([{"__RowId": "X"}])

    def test_merge_rows_round_trip(self):
        data = game_like()
        self.assertEqual(byml.loads(tt.merge_dumps(tt.merge_rows(data), [tt.tag_list(data)])), byml.loads(data))

    def test_the_games_own_table(self):
        # With the dumped game (not in CI): the game's table read and made again is the game's, value for value.
        romfs = os.path.join(os.path.dirname(os.path.abspath(__file__)), *[".."] * 4, "dump", "romfs")
        hits = glob.glob(os.path.join(romfs, tt.GLOB))
        if not hits:
            self.skipTest("no dumped game")
        from puppet_pack import zs
        with open(hits[0], "rb") as f:
            doc = byml.loads(zs.Dicts.from_romfs(romfs).decompress(f.read()))
        again = tt.table(tt.rows_of(doc), doc["TagList"])
        self.assertEqual(byml.dumps(again), byml.dumps(doc))
        self.assertEqual(doc["TagList"].index(tt.LOCK_ON_ENEMY), 88)


if __name__ == "__main__":
    unittest.main()
