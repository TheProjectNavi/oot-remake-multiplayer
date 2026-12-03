"""Tests for the enemy kill counters table (row 342 kill gate, defeat_counters.py). Synthetic data only: no game files.

    python tools/puppet_pack/tests/test_defeat_counters.py
"""
import os
import re
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import byml, defeat_counters  # noqa: E402
from puppet_pack.boss_beaten import murmur3  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
INC = os.path.join(REPO, "lichii", "hook", "coop_enemy_defeat_counters.inc")
GPT = "GameParameter/GameParameterTable/"
ECP = "GameParameter/EnemyCommonParam/"


def common(counter, increment=True):
    return byml.dumps({
        "DefeatedNumGameDataHash": byml.UInt(murmur3("DefeatedEnemyNum." + counter) if counter else 0),
        "DefeatedNumGameDataName": ("Work/GameData/Entity/DefeatedEnemyNum.gmdentity.json?DefeatedEnemyNum." + counter)
        if counter else "",
        "IsIncrementDefeatedNumOnDeath": increment,
    })


def pack(actor, table, param_member, param, actor_parent=None, table_parent=None):
    """A pack: the actor's ActorParam names `table`, which names `param_member` (= `param`)."""
    files = {}
    ap = {"Components": {"GameParameterTableRef": "?" + GPT + table + ".engine__actor__GameParameterTable.bgyml"}}
    if actor_parent:
        files["Actor/" + actor_parent + ".engine__actor__ActorParam.bgyml"] = byml.dumps(ap)
        files["Actor/" + actor + ".engine__actor__ActorParam.bgyml"] = byml.dumps(
            {"$parent": "Work/Actor/" + actor_parent + ".engine__actor__ActorParam.gyml", "Components": {}})
    else:
        files["Actor/" + actor + ".engine__actor__ActorParam.bgyml"] = byml.dumps(ap)
    t = {"Components": {"EnemyCommonParam": "?" + ECP + param_member}}
    if table_parent:
        files[GPT + "Enemy_Common.engine__actor__GameParameterTable.bgyml"] = byml.dumps(
            {"Components": {"EnemyCommonParam": "?" + ECP + "Default.game__enemy__EnemyCommonParam.bgyml"}})
        t["$parent"] = "Work/" + GPT + "Enemy_Common.engine__actor__GameParameterTable.gyml"
    files[GPT + table + ".engine__actor__GameParameterTable.bgyml"] = byml.dumps(t)
    files[ECP + "Default.game__enemy__EnemyCommonParam.bgyml"] = common("")
    files[ECP + param_member] = param
    return files


class CounterOf(unittest.TestCase):
    def test_own_counter(self):
        files = pack("Enemy_Stalchild", "Enemy_Stalchild", "Enemy_Stalchild.game__enemy__EnemyCommonParam.bgyml",
                     common("Enemy_Stalchild"), table_parent=True)
        self.assertEqual(defeat_counters.counter_of("Enemy_Stalchild", files),
                         ("Enemy_Stalchild", murmur3("DefeatedEnemyNum.Enemy_Stalchild")))

    def test_variant_takes_the_base_counter_through_its_actor_parent(self):
        # Enemy_Stalfos_ForChild: its ActorParam's $parent is Enemy_Stalfos's, whose table names Stalfos's param.
        files = pack("Enemy_Stalfos_ForChild", "Enemy_Stalfos", "Enemy_Stalfos.game__enemy__EnemyCommonParam.bgyml",
                     common("Enemy_Stalfos"), actor_parent="Enemy_Stalfos")
        self.assertEqual(defeat_counters.counter_of("Enemy_Stalfos_ForChild", files)[0], "Enemy_Stalfos")

    def test_table_not_named_after_the_actor(self):
        # Enemy_Keese: its table is Keese.engine__actor__GameParameterTable (not Enemy_Keese's).
        files = pack("Enemy_Keese", "Keese", "Keese.game__enemy__EnemyCommonParam.bgyml", common("Enemy_Keese"))
        self.assertEqual(defeat_counters.counter_of("Enemy_Keese", files)[0], "Enemy_Keese")

    def test_no_count(self):
        files = pack("Enemy_X", "Enemy_X", "Enemy_X.game__enemy__EnemyCommonParam.bgyml", common("Enemy_X", False))
        self.assertIsNone(defeat_counters.counter_of("Enemy_X", files))
        files = pack("Enemy_Y", "Enemy_Y", "Default.game__enemy__EnemyCommonParam.bgyml", common(""))
        self.assertIsNone(defeat_counters.counter_of("Enemy_Y", files))
        self.assertIsNone(defeat_counters.counter_of("Enemy_Z", {}))

    def test_wrong_hash_is_an_error(self):
        bad = byml.dumps({"DefeatedNumGameDataHash": byml.UInt(1), "IsIncrementDefeatedNumOnDeath": True,
                          "DefeatedNumGameDataName": "x?DefeatedEnemyNum.Enemy_A"})
        files = pack("Enemy_A", "Enemy_A", "Enemy_A.game__enemy__EnemyCommonParam.bgyml", bad)
        with self.assertRaises(ValueError):
            defeat_counters.counter_of("Enemy_A", files)

    def test_render(self):
        text = defeat_counters.render([("Enemy_A", "Enemy_A", 5)])
        self.assertIn('{"Enemy_A", "Enemy_A", 5u},', text)


class TheFile(unittest.TestCase):
    """The checked-in table (read by coop_enemy_forms_unlock.cpp's binary search)."""

    def rows(self):
        with open(INC, encoding="utf-8") as f:
            return re.findall(r'^\{"([^"]+)", "([^"]+)", (\d+)u\},$', f.read(), re.M)

    def test_sorted_and_hashes_match(self):
        rows = self.rows()
        self.assertGreater(len(rows), 100)
        self.assertEqual([r[0] for r in rows], sorted(r[0] for r in rows))
        for actor, counter, h in rows:
            self.assertEqual(int(h), murmur3("DefeatedEnemyNum." + counter), actor)

    def test_known_rows(self):
        rows = {r[0]: r[1] for r in self.rows()}
        self.assertEqual(rows["Enemy_Stalchild"], "Enemy_Stalchild")
        self.assertEqual(rows["Enemy_Stalchild_Big"], "Enemy_Stalchild")
        self.assertEqual(rows["Enemy_Stalfos_ForChild"], "Enemy_Stalfos")


if __name__ == "__main__":
    unittest.main()
