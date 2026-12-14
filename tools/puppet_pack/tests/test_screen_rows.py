"""Tests for merge_tables.check_screen_rows (fix-screen-rows-no-layout-0143, row 1098: a UIScreen row whose layout is in
no archive the game reads closed the game at its first load, reading guest 0x58). Made-up tables only.

    python tools/puppet_pack/tests/test_screen_rows.py
"""
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import byml, merge_tables as mt, sarc  # noqa: E402

try:
    import zstandard
except ImportError:  # pragma: no cover
    zstandard = None

PACK = "contents/0400486024DEC000/coop-puppet"
SEED = "randomizer-adzfteae2h83-s89dbd7a9"     # (sorts after the pack: its tables win)
CHARSEL = "zz-character-select"               # (sorts last: wins what it ships)
SCREENS = "RSDB/UIScreen.Product.111.rstbl.byml.zs"
COMMON = "UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.blarc.zs"
CATEGORY = mt.CATEGORY_FILE
GAME_ROW = {"ArchiveCategory": ["Common"], "BodyLayoutFile": "MessageDialog_00", "LifetimeGroup": "Resident",
            "Name": "MessageDialog_00"}
TITLE_ROW = {"ArchiveCategory": ["Title", "Common"], "BodyLayoutFile": "Title_00", "LifetimeGroup": "Title",
             "Name": "Title_00"}
COOP = ("CoopChat_00", "CoopFormSwap_00", "CoopMenu_00", "CoopTalk_00")


def coop_row(name):
    return {"ArchiveCategory": ["Common"], "BodyLayoutFile": name, "LifetimeGroup": "Resident", "Name": name}


def read(path):
    with open(path, "rb") as f:
        return f.read()


def z(data):
    return zstandard.ZstdCompressor(write_content_size=True).compress(data)


def unz(raw):
    return zstandard.ZstdDecompressor().decompress(raw)


@unittest.skipIf(zstandard is None, "needs zstandard")
class ScreenRowsTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="screen_rows_test_")
        self.mods = os.path.join(self.dir, "mods")
        self.romfs = os.path.join(self.dir, "romfs")
        self.lines = []
        os.makedirs(self.mods)
        # The game's own: its screens, its Common archive and layout list (no co-op layout in either).
        self.put_file(self.romfs, SCREENS, z(byml.dumps([GAME_ROW, TITLE_ROW])))
        self.put_file(self.romfs, COMMON, z(sarc.write({"MessageDialog_00.buil": b"game"})))
        self.put_file(self.romfs, "UI/Layout2Archive/Title.Product.100.Nin_Ounce_NVN2.blarc.zs",
                      z(sarc.write({"Title_00.buil": b"game"})))
        self.put_file(self.romfs, CATEGORY, z(byml.dumps({"Common": ["MessageDialog_00"], "Title": ["Title_00"]})))

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def say(self, line):
        self.lines.append(line)

    @staticmethod
    def put_file(base, rel, data):
        p = os.path.join(base, *rel.split("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)
        return p

    def put(self, mod, rel, data):
        return self.put_file(os.path.join(self.mods, *mod.split("/"), "romfs"), rel, data)

    def path(self, mod, rel):
        return os.path.join(self.mods, *mod.split("/"), "romfs", *rel.split("/"))

    def names(self, mod, rel=SCREENS):
        with open(self.path(mod, rel), "rb") as f:
            return [r["Name"] for r in byml.loads(unz(f.read()))]

    def category(self, mod):
        with open(self.path(mod, CATEGORY), "rb") as f:
            return byml.loads(unz(f.read()))

    def whole_pack(self):
        """The pack as build.py makes it: its rows, its Common archive with their layouts, its layout list."""
        self.put(PACK, SCREENS, z(byml.dumps([GAME_ROW, TITLE_ROW] + [coop_row(n) for n in COOP])))
        self.put(PACK, COMMON, z(sarc.write(dict([("MessageDialog_00.buil", b"game")]
                                                 + [(n + ".buil", b"ours") for n in COOP]))))
        self.put(PACK, CATEGORY, z(byml.dumps({"Common": ["MessageDialog_00"] + list(COOP), "Title": ["Title_00"]})))
        with open(os.path.join(self.mods, *PACK.split("/"), "coop_puppet.json"), "w") as f:
            f.write('{"pause_menu": ["%s", "%s", "%s"]}' % (COMMON, SCREENS, CATEGORY))

    def seed_merged(self):
        """A seed that ships the game's screens table, merged with the pack's rows (merge_rows)."""
        self.put(SEED, SCREENS, z(byml.dumps([GAME_ROW, TITLE_ROW])))
        failed, _ = mt.merge_rows(self.mods, self.romfs, self.say)
        self.assertEqual(failed, 0)
        self.assertEqual(sorted(self.names(SEED)), sorted(["MessageDialog_00", "Title_00"] + list(COOP)))

    def check(self, union=False):
        self.lines = []
        return mt.check_screen_rows(self.mods, self.romfs, self.say, union=union)

    def assert_every_row_loads(self):
        """No screen row the game reads without its .buil in the archive the game reads for its category."""
        order = mt.load_order(self.mods)
        _, screens = mt._served(order, self.romfs, SCREENS)
        rows = byml.loads(unz(read(screens)))
        for r in rows:
            have = set()
            for c in r["ArchiveCategory"]:
                _, arc = mt._served(order, self.romfs, mt.LAYOUT_ARCHIVE.format(c))
                if arc:
                    have |= set(sarc.read(unz(read(arc))))
            self.assertIn(r["BodyLayoutFile"] + ".buil", have, r["Name"])

    # -- zero regressions --------------------------------------------------------------------------------------------
    def test_a_whole_pack_keeps_every_screen(self):
        self.whole_pack()
        self.assertEqual(self.check(), 0)
        self.assertEqual(self.lines, [])
        self.assertEqual(sorted(self.names(PACK)), sorted(["MessageDialog_00", "Title_00"] + list(COOP)))
        self.assertFalse(os.path.isdir(os.path.join(self.mods, *PACK.split("/"), mt.SCREENS_KEEP)))

    def test_a_seed_merged_with_a_whole_pack_keeps_every_screen(self):
        self.whole_pack()
        self.seed_merged()
        before = read(self.path(SEED, SCREENS))
        self.assertEqual(self.check(), 0)
        self.assertEqual(read(self.path(SEED, SCREENS)), before)
        self.assert_every_row_loads()

    def test_solo_no_pack_no_mods_is_quiet(self):
        self.assertEqual(self.check(), 0)
        self.assertEqual(self.lines, [])
        shutil.rmtree(self.romfs)
        self.assertEqual(self.check(), 0)

    # -- door a: the pack gone or half there while a seed's merged table keeps our rows ------------------------------
    def test_pack_half_there_its_rows_go_from_the_seeds_merged_table_and_come_back(self):
        self.whole_pack()
        self.seed_merged()
        common = read(self.path(PACK, COMMON))
        os.remove(self.path(PACK, COMMON))   # (the pack loses its Common archive under a start)
        self.assertEqual(self.check(), 0)
        self.assertEqual(sorted(self.names(SEED)), ["MessageDialog_00", "Title_00"])
        self.assertTrue(any("off this start" in l for l in self.lines), self.lines)
        self.assert_every_row_loads()
        # (the module's mark names the table it serves now)
        mark = read(os.path.join(self.mods, SEED, mt.ROWS_MARK)).decode("utf-8")
        self.assertIn(mt.fnv64(self.path(SEED, SCREENS))[0], mark)
        # The next start with the pack whole merges them in again.
        self.put(PACK, COMMON, common)
        failed, _ = mt.merge_rows(self.mods, self.romfs, self.say)
        self.assertEqual(failed, 0)
        self.assertEqual(self.check(), 0)
        self.assertEqual(sorted(self.names(SEED)), sorted(["MessageDialog_00", "Title_00"] + list(COOP)))

    def test_pack_folder_gone_after_the_merge_the_seeds_rows_go(self):
        self.whole_pack()
        self.seed_merged()
        shutil.rmtree(os.path.join(self.mods, *PACK.split("/")))
        self.check()
        self.assertEqual(sorted(self.names(SEED)), ["MessageDialog_00", "Title_00"])
        self.assert_every_row_loads()

    # -- door b: the pack's menus set aside (guard_menus / park_menus / the kit) under a seed's merged table ----------
    def test_menus_set_aside_the_seeds_merged_rows_go(self):
        self.whole_pack()
        self.seed_merged()
        pack = os.path.join(self.mods, *PACK.split("/"))
        for rel in mt.menu_files(pack):   # (as guard_menus moves them)
            dst = os.path.join(pack, mt.MENU_KEEP, *rel.split("/"))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            os.replace(self.path(PACK, rel), dst)
        self.assertEqual(self.check(), 0)
        self.assertEqual(sorted(self.names(SEED)), ["MessageDialog_00", "Title_00"])
        self.assert_every_row_loads()

    # -- door c: another mod wins Common and its Common was not merged (merge_members failed) -------------------------
    def test_common_won_unmerged_the_packs_rows_and_layout_list_go_and_come_back(self):
        self.whole_pack()
        self.put(CHARSEL, COMMON, z(sarc.write({"MessageDialog_00.buil": b"game", "CharacterMenu_00.buil": b"his"})))
        pack_screens = read(self.path(PACK, SCREENS))
        pack_category = read(self.path(PACK, CATEGORY))
        self.assertEqual(self.check(), 0)
        self.assertEqual(sorted(self.names(PACK)), ["MessageDialog_00", "Title_00"])
        self.assertEqual(self.category(PACK)["Common"], ["MessageDialog_00"])   # (in step)
        self.assertEqual(self.category(PACK)["Title"], ["Title_00"])
        self.assert_every_row_loads()
        # The next start: the pack's own files back before any step reads them; checked again as they ship.
        mt.put_back_screens(self.mods)
        self.assertEqual(read(self.path(PACK, SCREENS)), pack_screens)
        self.assertEqual(read(self.path(PACK, CATEGORY)), pack_category)
        shutil.rmtree(os.path.join(self.mods, CHARSEL))
        self.assertEqual(self.check(), 0)
        self.assertEqual(sorted(self.names(PACK)), sorted(["MessageDialog_00", "Title_00"] + list(COOP)))

    def test_longshot_4_reads_every_copys_members_so_the_rows_stay(self):
        # (Longshot 4 serves an archive as every enabled copy's members: the pack's layouts are read beside his)
        self.whole_pack()
        self.put(CHARSEL, COMMON, z(sarc.write({"MessageDialog_00.buil": b"game", "CharacterMenu_00.buil": b"his"})))
        self.assertEqual(self.check(union=True), 0)
        self.assertEqual(sorted(self.names(PACK)), sorted(["MessageDialog_00", "Title_00"] + list(COOP)))
        os.remove(self.path(PACK, COMMON))
        self.check(union=True)
        self.assertEqual(sorted(self.names(PACK)), ["MessageDialog_00", "Title_00"])

    def test_a_pack_made_since_keeps_its_own_table(self):
        self.whole_pack()
        self.put(CHARSEL, COMMON, z(sarc.write({"MessageDialog_00.buil": b"game"})))
        self.check()
        fresh = z(byml.dumps([GAME_ROW, TITLE_ROW] + [coop_row(n) for n in COOP] + [coop_row("CoopNew_00")]))
        self.put(PACK, SCREENS, fresh)
        mt.put_back_screens(self.mods)
        self.assertEqual(read(self.path(PACK, SCREENS)), fresh)
        self.assertFalse(os.path.isdir(os.path.join(self.mods, *PACK.split("/"), mt.SCREENS_KEEP)))

    # -- door d: a table merged at an earlier start (its stamp names it) with Common not readable now ------------------
    def test_an_earlier_merge_left_in_place_loses_the_rows_and_merges_again(self):
        self.whole_pack()
        self.seed_merged()
        os.remove(self.path(PACK, COMMON))
        self.check()
        stamp = read(os.path.join(self.mods, SEED, mt.ROWS_KEEP, os.path.basename(SCREENS) + ".txt")).decode("utf-8")
        self.assertIn("\n" + mt.SCREENS_OFF + " screens ", stamp)
        self.assertTrue(mt.stamp_names(stamp, mt.file_line(self.mods, self.path(SEED, SCREENS))))
        # (undo puts the seed's own back: the stamp still names the file there)
        mt.undo(self.mods, self.say)
        self.assertEqual(self.names(SEED), ["MessageDialog_00", "Title_00"])
        self.assertFalse(os.path.isdir(os.path.join(self.mods, SEED, mt.ROWS_KEEP)))

    # -- other mods' rows: said, their files never edited ------------------------------------------------------------
    def test_another_mods_own_row_without_its_layout_is_said_not_edited(self):
        self.put(CHARSEL, SCREENS, z(byml.dumps([GAME_ROW, TITLE_ROW, coop_row("CoopLost_00"),
                                               {"ArchiveCategory": ["Common"], "BodyLayoutFile": "His_00",
                                                "LifetimeGroup": "Resident", "Name": "His_00"}])))
        before = read(self.path(CHARSEL, SCREENS))
        self.assertEqual(self.check(), 1)
        self.assertEqual(read(self.path(CHARSEL, SCREENS)), before)
        self.assertTrue(any("His_00" in l and "Not changed" in l for l in self.lines), self.lines)

    def test_a_layout_in_any_of_its_categories_loads(self):
        self.whole_pack()
        self.put(PACK, SCREENS, z(byml.dumps([GAME_ROW, TITLE_ROW, dict(coop_row("CoopTalk_00"),
                                                                          ArchiveCategory=["Title", "Common"])])))
        self.assertEqual(self.check(), 0)
        self.assertIn("CoopTalk_00", self.names(PACK))

    def test_a_check_that_cannot_read_says_so_and_never_raises(self):
        self.whole_pack()
        self.put(PACK, COMMON, b"not an archive")
        self.assertEqual(self.check(), 1)
        self.assertTrue(any("could not be checked" in l for l in self.lines), self.lines)


if __name__ == "__main__":
    unittest.main()
