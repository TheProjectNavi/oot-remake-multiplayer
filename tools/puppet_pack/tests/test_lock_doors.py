"""Tests for lock_doors.py (the locked doors' saved open bools). Synthetic data only.

    python tools/puppet_pack/tests/test_lock_doors.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import lock_doors as ld  # noqa: E402
from puppet_pack.autogen_flags import murmur3  # noqa: E402

WELL_DOOR = 15964434394101837654
WELL_LOCKS = (13936830990940936217, 6473379215105332547)


def link(src, dst, name="Reference"):
    return {"Src": src, "Dst": dst, "Name": name, "Gyaml": name}


def actor(gyaml, h, links=()):
    a = {"Gyaml": gyaml, "Hash": h}
    if links:
        a["Links"] = [link(h, d) for d in links]
    return a


def gamedata(doors, extra=()):
    """GameDataList Data with IsChainLockDoorOpen holding `doors` (+ extra (member, value)) and their Bools."""
    members = [{"Hash": murmur3(str(d)), "Value": murmur3(ld.bool_name(d))} for d in doors]
    members += [{"Hash": m, "Value": v} for m, v in extra]
    return {
        "Struct": [{"Hash": murmur3("SomethingElse"), "DefaultValue": []},
                   {"Hash": murmur3(ld.STRUCT), "DefaultValue": members}],
        "Bool": [{"Hash": m["Value"], "ResetTypeValue": 24, "SaveFileIndex": 0} for m in members],
    }


def well():
    return ("BottomOfTheWell", {"Actors": [
        actor("Obj_DoorChainLock_A_01", WELL_LOCKS[0]),
        actor("Obj_DoorChainLock_A_01", WELL_LOCKS[1]),
        actor("Obj_Well_SwitchShutter_A_01", WELL_DOOR, WELL_LOCKS),
        actor("Obj_Pot_A_01", 42, (7,)),
    ]})


class LockDoorsTest(unittest.TestCase):
    def test_the_name_rule_gives_the_design_vectors(self):
        self.assertEqual(ld.bool_name(WELL_DOOR), "IsChainLockDoorOpen.15964434394101837654")
        self.assertEqual(murmur3(ld.bool_name(WELL_DOOR)), 0xDCA8147A)
        self.assertEqual(murmur3(ld.bool_name(3180753716225647997)), 0xA671B161)
        self.assertEqual(murmur3(ld.bool_name(10618823405418294250)), 0xDDD94D9D)
        self.assertEqual(murmur3(ld.STRUCT), 0x5DCE1B79)

    def test_a_door_with_two_locks_is_one_row(self):
        rows = ld.doors([well()])
        self.assertEqual(len(rows), 1)
        r = rows[0]
        self.assertEqual(r["hash"], 0xDCA8147A)
        self.assertEqual(r["door"], WELL_DOOR)
        self.assertEqual(r["scene"], "BottomOfTheWell")
        self.assertEqual([h for h, _ in r["locks"]], sorted(WELL_LOCKS))
        self.assertFalse(r["boss"])
        ld.check(rows, ld.struct_members(gamedata([WELL_DOOR])), {murmur3(ld.bool_name(WELL_DOOR))})

    def test_the_market_shop_locks_and_event_askers_are_no_doors(self):
        banc = ("HyruleCity", {"Actors": [
            actor("Obj_HrlCity_Shop_DoorChainLock_A_01", 1),
            actor("Obj_HrlCity_Shop_Door_A_01", 2, (1,)),
        ]})
        fortress = ("GerudoFortress", {"Actors": [
            actor("Obj_DoorChainLock_A_01", 3),
            actor("Obj_Gerudo_SwitchShutter_A_03", 4, (3,)),
            actor("EventRequestActor", 5, (3,)),
        ]})
        rows = ld.doors([banc, fortress])
        self.assertEqual([(r["door"], r["door_gyaml"]) for r in rows], [(4, "Obj_Gerudo_SwitchShutter_A_03")])

    def test_only_reference_links_make_a_door(self):
        banc = ("FireTemple", {"Actors": [
            actor("Obj_DoorChainLock_A_01", 3),
            {"Gyaml": "Obj_FireTemple_Door_A_01", "Hash": 4, "Links": [link(4, 3, "Basic")]},
        ]})
        self.assertEqual(ld.doors([banc]), [])

    def test_the_boss_bit(self):
        banc = ("FireTemple", {"Actors": [
            actor("Dm_Obj_DoorChainLock_A_01", 3),
            actor("Obj_FireTemple_Door_A_01", 4, (3,)),
            actor("Obj_DoorChainLock_A_02", 5),
            actor("Obj_FireTemple_Door_A_01", 6, (5,)),
            actor("Obj_DoorChainLock_A_04", 7),
            actor("Obj_FireTemple_Door_A_01", 8, (7,)),
        ]})
        boss = {r["door"]: r["boss"] for r in ld.doors([banc])}
        self.assertEqual(boss, {4: True, 6: True, 8: False})
        lines = ld.tables(ld.doors([banc]))
        self.assertIn("    {3ull, %#010x, true}," % murmur3(ld.bool_name(4)), lines)
        self.assertIn("    {7ull, %#010x, false}," % murmur3(ld.bool_name(8)), lines)

    def test_a_door_not_in_the_struct_fails(self):
        rows = ld.doors([well()])
        with self.assertRaises(ld.LockDoorError) as e:
            ld.check(rows, ld.struct_members(gamedata([])), set())
        self.assertIn("not in IsChainLockDoorOpen", str(e.exception))

    def test_a_struct_member_with_no_door_fails(self):
        rows = ld.doors([well()])
        data = gamedata([WELL_DOOR, 999])
        with self.assertRaises(ld.LockDoorError) as e:
            ld.check(rows, ld.struct_members(data), {b["Hash"] for b in data["Bool"]})
        self.assertIn("has no door", str(e.exception))

    def test_a_member_value_that_is_not_the_name_fails(self):
        rows = ld.doors([well()])
        members = {murmur3(str(WELL_DOOR)): 0x12345678}
        with self.assertRaises(ld.LockDoorError) as e:
            ld.check(rows, members, {0x12345678})
        self.assertIn("!= murmur3", str(e.exception))

    def test_a_value_not_in_the_bool_table_fails(self):
        rows = ld.doors([well()])
        with self.assertRaises(ld.LockDoorError):
            ld.check(rows, ld.struct_members(gamedata([WELL_DOOR])), set())

    def test_no_struct_fails(self):
        with self.assertRaises(ld.LockDoorError):
            ld.struct_members({"Struct": []})

    def test_the_ai_root_follows_the_parent_chains(self):
        # Obj_SpiritTemple_DoorChainLock_A_01: own -> Base_A_03 -> Base_A_01 (AIInfoRef); boss AIInfo has a $parent.
        docs = {
            "Actor/Obj_SpiritTemple_DoorChainLock_A_01.engine__actor__ActorParam.bgyml":
                {"$parent": "Work/Actor/Obj_Base_DoorChainLock_A_03.engine__actor__ActorParam.gyml"},
            "Actor/Obj_Base_DoorChainLock_A_03.engine__actor__ActorParam.bgyml":
                {"$parent": "Work/Actor/Obj_Base_DoorChainLock_A_01.engine__actor__ActorParam.gyml"},
            "Actor/Obj_Base_DoorChainLock_A_01.engine__actor__ActorParam.bgyml":
                {"Components": {"AIInfoRef": "?AI/AIInfo/DoorChainLock.engine__actor__AIInfo.bgyml"}},
            "AI/AIInfo/DoorChainLock.engine__actor__AIInfo.bgyml":
                {"RootAIRef": "Work/AI/Root/DoorChainLock.root.ain"},
            "Actor/Obj_DoorChainLock_A_02.engine__actor__ActorParam.bgyml":
                {"Components": {"AIInfoRef": "?AI/AIInfo/BossDoorChainLock.engine__actor__AIInfo.bgyml"}},
            "AI/AIInfo/BossDoorChainLock.engine__actor__AIInfo.bgyml":
                {"$parent": "Work/AI/AIInfo/DoorChainLock.engine__actor__AIInfo.gyml",
                 "RootAIRef": "Work/AI/Root/BossDoorChainLock.root.ain"},
        }
        self.assertEqual(ld.ai_root(docs, "Obj_SpiritTemple_DoorChainLock_A_01"), "DoorChainLock.root")
        self.assertEqual(ld.ai_root(docs, "Obj_DoorChainLock_A_02"), "BossDoorChainLock.root")
        with self.assertRaises(ld.LockDoorError):
            ld.ai_root(docs, "Obj_Missing")

    def test_an_unknown_ai_root_fails(self):
        ld.check_ai({"Obj_DoorChainLock_A_01": "DoorChainLock.root", "Obj_DoorChainLock_A_02": "BossDoorChainLock.root"})
        with self.assertRaises(ld.LockDoorError) as e:
            ld.check_ai({"Obj_NewLock": "SomethingElse.root"})
        self.assertIn("Obj_NewLock", str(e.exception))


if __name__ == "__main__":
    unittest.main()
