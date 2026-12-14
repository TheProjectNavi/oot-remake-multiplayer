"""Tests for bean_spots.py (the bean spots' saved planted bools). Synthetic data only.

    python tools/puppet_pack/tests/test_bean_spots.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import bean_spots as bs  # noqa: E402
from puppet_pack.autogen_flags import murmur3  # noqa: E402

KOKIRI = 6092667454768667954  # 0x548d80c51011dd32
ZORA = 0xED33BCD7F15CBAC0


def soil(gyaml, h, at=(1.0, 2.0, 3.0)):
    return {"Gyaml": gyaml, "Hash": h, "Translate": list(at)}


def gamedata(soils, extra=(), reset=24):
    """GameDataList Data with IsPlantedMagicBean_SmallFarm holding `soils` (+ extra (member, value)) and their Bools."""
    members = [{"Hash": murmur3(str(s)), "Value": murmur3(bs.bool_name(s))} for s in soils]
    members += [{"Hash": m, "Value": v} for m, v in extra]
    return {
        "Struct": [{"Hash": murmur3("SomethingElse"), "DefaultValue": []},
                   {"Hash": murmur3(bs.STRUCT), "DefaultValue": members}],
        "Bool": [{"Hash": m["Value"], "ResetTypeValue": reset, "SaveFileIndex": 0} for m in members],
    }


def bancs():
    kokiri = {"Actors": [soil("Obj_SmallFarm_A_01", KOKIRI, (8.2, 112.4, -23.3)), soil("Obj_SmallFarm_A_03", 77)]}
    zora = {"Actors": [soil("Obj_SmallFarm_A_02", ZORA), soil("Obj_Pot_A_01", 42)]}
    # The Child and Adult files of an area hold the same placements.
    return [("KokiriForest", kokiri), ("KokiriForest", kokiri), ("ZoraRiver", zora)]


class BeanSpotsTest(unittest.TestCase):
    def test_the_name_rule_gives_the_design_vectors(self):
        self.assertEqual(bs.bool_name(KOKIRI), "IsPlantedMagicBean_SmallFarm.6092667454768667954")
        self.assertEqual(murmur3(bs.bool_name(KOKIRI)), 0xB55ACADD)
        self.assertEqual(murmur3(bs.bool_name(ZORA)), 0x5EEA40A6)
        self.assertEqual(murmur3(bs.STRUCT), 0x820C6B5E)

    def test_one_row_per_soil_the_lift_and_others_left_out(self):
        rows = bs.soils(bancs())
        self.assertEqual([(r["area"], r["soil"]) for r in rows], [("ZoraRiver", ZORA), ("KokiriForest", KOKIRI)])
        self.assertEqual(rows[1]["at"], (8.2, 112.4, -23.3))
        data = gamedata([KOKIRI, ZORA])
        bs.check(rows, bs.struct_members(data), bs.bool_resets(data))

    def test_a_member_with_no_soil_fails(self):
        data = gamedata([KOKIRI, ZORA], extra=[(murmur3("123"), murmur3(bs.bool_name(123)))])
        with self.assertRaisesRegex(bs.BeanSpotError, "has no soil"):
            bs.check(bs.soils(bancs()), bs.struct_members(data), bs.bool_resets(data))

    def test_a_soil_not_in_the_struct_fails(self):
        data = gamedata([KOKIRI])
        with self.assertRaisesRegex(bs.BeanSpotError, "not in IsPlantedMagicBean_SmallFarm"):
            bs.check(bs.soils(bancs()), bs.struct_members(data), bs.bool_resets(data))

    def test_a_bool_that_is_not_saved_fails(self):
        data = gamedata([KOKIRI, ZORA], reset=9)
        with self.assertRaisesRegex(bs.BeanSpotError, "ResetTypeValue 9"):
            bs.check(bs.soils(bancs()), bs.struct_members(data), bs.bool_resets(data))

    def test_a_bool_missing_from_the_table_fails(self):
        data = gamedata([KOKIRI, ZORA])
        data["Bool"] = data["Bool"][:1]
        with self.assertRaisesRegex(bs.BeanSpotError, "not in the Bool table"):
            bs.check(bs.soils(bancs()), bs.struct_members(data), bs.bool_resets(data))

    def test_no_struct_fails(self):
        with self.assertRaises(bs.BeanSpotError):
            bs.struct_members({"Struct": []})

    def test_one_soil_in_two_areas_fails(self):
        a = {"Actors": [soil("Obj_SmallFarm_A_01", KOKIRI)]}
        with self.assertRaisesRegex(bs.BeanSpotError, "placed in"):
            bs.soils([("KokiriForest", a), ("LostWood", a)])

    def test_table_lines(self):
        lines = bs.table(bs.soils(bancs()))
        self.assertIn("std::array<Spot, 2>", lines[0])
        self.assertIn('{0x5eea40a6, 0xed33bcd7f15cbac0ULL, "ZoraRiver"}', lines[1])
        self.assertTrue(lines[1].endswith("Obj_SmallFarm_A_02"))


if __name__ == "__main__":
    unittest.main()
