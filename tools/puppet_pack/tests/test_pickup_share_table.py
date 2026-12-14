"""Tests for pickup_share_table.py (design-shared-pickups-0143 N1): the amount rules on fake packs, no romfs.

    python tools/puppet_pack/tests/test_pickup_share_table.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import pickup_share_table as t  # noqa: E402

ACTOR = "Actor/%s.engine__actor__ActorParam.bgyml"


def _pack(name, pouch=None, cure=None):
    comps = {}
    pack = {}
    if pouch is not None:
        comps["PouchContentRef"] = "?Component/PouchContentParam/%s.bgyml" % name
        pack["Component/PouchContentParam/%s.bgyml" % name] = pouch
    if cure is not None:
        comps["GameParameterTableRef"] = "?GameParameter/GameParameterTable/%s.bgyml" % name
        pack["GameParameter/GameParameterTable/%s.bgyml" % name] = {
            "Components": {"CureParam": "?GameParameter/CureParam/%s.bgyml" % name}}
        pack["GameParameter/CureParam/%s.bgyml" % name] = cure
    pack[ACTOR % name] = {"Components": comps}
    return pack


class PickupShareTableTest(unittest.TestCase):
    def test_bundle_counts_its_unit(self):
        pack = _pack("Obj_Rupee_Blue", {"IsBundle": True, "BundleActorNum": 5,
                                        "BundleActor": "Work/Actor/Obj_Rupee_Green.engine__actor__ActorParam.gyml"})
        kind, amount, source = t.row_of(pack, {}, "Obj_Rupee_Blue")
        assert (kind, amount) == ("rupee", 5)
        assert "BundleActorNum" in source

    def test_not_a_bundle_is_one_of_its_pouch_actor(self):
        pack = _pack("Obj_Bomb", {"$parent": "Work/Component/PouchContentParam/Item_Bomb.gyml", "IsBundle": False,
                                  "PouchActor": "Work/Actor/Item_Bomb.engine__actor__ActorParam.gyml"})
        assert t.row_of(pack, {}, "Obj_Bomb")[:2] == ("bomb", 1)

    def test_cure_param_wins_and_parents_merge(self):
        resident = {"Component/PouchContentParam/Default.bgyml": {"GetDemoOffsetPos": {}}}
        pack = _pack("Obj_Heart", {"$parent": "Work/Component/PouchContentParam/Default.gyml"}, {"HitPointRecover": 4})
        assert t.row_of(pack, resident, "Obj_Heart")[:2] == ("life", 4)
        pack = _pack("Obj_MagicJar_Small", {}, {"MPRecover": 60})
        assert t.row_of(pack, {}, "Obj_MagicJar_Small")[:2] == ("magic", 60)

    def test_left_out(self):
        pack = _pack("Obj_Arrow_Fire", {"PouchActor": "Work/Actor/Item_Arrow_Fire.engine__actor__ActorParam.gyml"})
        kind, amount, why = t.row_of(pack, {}, "Obj_Arrow_Fire")
        assert kind is None and "not a count" in why
        kind, _, why = t.row_of({ACTOR % "Obj_X": {"Components": {}}}, {}, "Obj_X")
        assert kind is None and why == "no PouchContentRef"
        assert t.render([("Obj_Fairy", None, None, "out by design")]).splitlines()[-1] == \
            "// Obj_Fairy: left out, out by design"
        assert t.render([("Obj_Rupee_Red", "rupee", 20, "src")]).splitlines()[-1] == \
            '{"Obj_Rupee_Red", Kind::rupee, 20},  // src'


if __name__ == "__main__":
    unittest.main()
