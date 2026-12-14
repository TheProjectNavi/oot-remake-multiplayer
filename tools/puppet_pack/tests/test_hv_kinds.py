"""Heroes vs Villains: the kinds a Villain may take (coop/protocol heroes_villains.hpp kHvKinds) are the enemy forms
kinds (enemy_forms.py KINDS) by the rule of design-hv-villain-world-0143 V3 (owner Q2, 2026-12-13). Reads files only.

    python tools/puppet_pack/tests/test_hv_kinds.py
"""
import os
import re
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from puppet_pack import enemy_forms  # noqa: E402

HPP = os.path.join(ROOT, "coop", "protocol", "include", "coop", "protocol", "heroes_villains.hpp")

# Kinds left out by name, with the reason (no flag in KINDS says it):
MINI_BOSS_PREFIX = "Enemy_MiddleBoss_"  # the mid-bosses (their packs' EnemyMiddleBoss battle presentation, enemy_forms.py)
LATER_PREFIX = "Enemy_IronKnuckle_"     # docs/heroes-villains.md "First kinds": Iron Knuckles later


def hv_kinds():
    """kHvKinds' names, in order, from the header."""
    with open(HPP, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r"kHvKinds\s*=\s*\{(.*?)\};", text, re.S)
    if not m:
        raise AssertionError("kHvKinds not found in " + HPP)
    count = re.search(r"std::array<std::string_view,\s*(\d+)>\s*kHvKinds", text)
    names = re.findall(r'"([^"]+)"', m.group(1))
    if not count or int(count.group(1)) != len(names):
        raise AssertionError("kHvKinds' array size is not its name count")
    return names


def wanted():
    """The rule: every forms kind with a Foe (not FOE_REFUSED) whose Foe swings (not FOE_ATTACK_OFF), no mini-boss,
    no Iron Knuckle; in KINDS' order."""
    attack_off = {enemy for enemy, _ in enemy_forms.FOE_ATTACK_OFF}
    return [enemy for enemy, _, _ in enemy_forms.KINDS
            if enemy not in enemy_forms.FOE_REFUSED and enemy not in attack_off
            and not enemy.startswith(MINI_BOSS_PREFIX) and not enemy.startswith(LATER_PREFIX)]


class HvKindsTest(unittest.TestCase):
    def test_kinds_follow_the_forms_list(self):
        self.assertEqual(hv_kinds(), wanted())

    def test_owner_q2_kinds(self):
        kinds = set(hv_kinds())
        for k in ("Enemy_Stalchild", "Enemy_Moblin", "Enemy_Stalfos", "Enemy_Wolfos", "Enemy_Dinolfos",
                  "Enemy_Wolfos_White", "Enemy_Tektite_Blue", "Enemy_Tektite_Red", "Enemy_Dodongo",
                  "Enemy_BabyDodongo", "Enemy_Freezard", "Enemy_TorchSlug", "Enemy_Gibdo", "Enemy_ReDead"):
            self.assertIn(k, kinds)
        for k in ("Enemy_LikeLike", "Enemy_MiddleBoss_Lizalfos", "Enemy_MiddleBoss_BigOcto",
                  "Enemy_IronKnuckle_Black", "Enemy_IronKnuckle_Silver", "Enemy_IronKnuckle_White"):
            self.assertNotIn(k, kinds)


if __name__ == "__main__":
    unittest.main()
