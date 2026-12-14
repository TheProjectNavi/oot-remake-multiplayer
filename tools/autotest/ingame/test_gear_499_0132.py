"""0.13.2 gate (release-0132b, Coordinator #263 08:23 UTC 2026-12-04, owner row 499): the guest (game 2 = B) puts on the
Kokiri Sword and the Deku Shield; both show on B's Link on both screens and B's sword swings.

| Test | Rows | Boot | Kind |
|---|---|---|---|
| test_guest_sword_shield | 499 | default kit (native other Player on) | state equips + module log + LOOK shots of both games (4) |

Steps:
1. Both child in Kokiri Forest at FrontDekuTree (test_carry_talk_0132 OPEN), facing each other (test_rows.face_each_other).
2. The row-499 cause (reports/design-fix-499.md s1): another player's real Player deleted in our game unregisters OUR
   EquipmentUser from the game's one slot. A leaves to the Deku Tree and comes back (B's copy of A deleted, made again);
   B's log must then say fix-499's re-register line (SLOT_OURS) after the delete. The same the other way (B leaves and
   comes back, A's log).
3. B is given both (`give` PouchData.<name>.StockNum, test_gear.py's way), then wears them (`wear weapon` / `wear shield`,
   coop_testinput.cpp WearFlag: EquipWeapon / EquipShield) and `dress all`; B's state `equips` names both (docs/playtest.md
   "State"); A's log 'P2 PLAYER_EQUIP: weapon 'Weapon_Sword_Kokiri', shield 'Weapon_Shield_Deku'' (coop_puppet.cpp
   player_equip Note). Shots of both games.
4. B presses Y (the sword, docs/playtest.md use_item), shots of both games mid-swing.
NOTE: the pause menu's own Equipment page is not driven here (the bridge has no menu cursor); `dress` is the same game
equip call the page makes. The owner's menu path is in the owner check.
"""
import os
import re
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import test_dbno_crawl as dc   # noqa: E402  (to_place)
import game_names   # noqa: E402
from test_rows import face_each_other   # noqa: E402
from bt_plugin import CRASH_LINE  # noqa: E402

OPEN = ("KokiriForest_Child", "FrontDekuTree")       # test_carry_talk_0132.py OPEN
SWORD = game_names.KOKIRI_SWORD                      # "Weapon_Sword_Kokiri"
SHIELD = "Weapon_Shield_Deku"                        # the child's shield (romfs actor name, 50 uses in the repo)
EQUIP_B = r"P2 PLAYER_EQUIP: weapon '%s', shield '%s'" % (SWORD, SHIELD)   # coop_puppet.cpp player_equip Note on A
SWING_FRAMES = 8
AWAY = ("InsideTheDekuTree", "Entrance")             # lichii/hook/coop_start_points.inc:79 (test_carry_talk_0132 DEKU)
# fix-499's line after a remote Player delete/make: our Link's EquipmentUser is the game's slot again. SET FROM THE
# MERGED fix-499 (design-fix-499 Owner check 3 names 'our Link's EquipmentUser registered again (row 499)').
SLOT_FIELD = "equip_slot_ours"   # fix-499 bridge state (Coordinator #263): [[main+0x4c7e0d0]]+0x470 == our Link's EquipmentUser
SLOT_OURS = r"our Link's EquipmentUser registered again \(row 499\)"


@pytest.mark.budget(480)   # ESTIMATED: five warps + ~1200 frames + 4 shots
@pytest.mark.look
@pytest.mark.needs_kit
@pytest.mark.row("499: the guest's Kokiri Sword + Deku Shield show on both screens and the sword swings (0.13.2 gate)")
def test_guest_sword_shield(pair):
    notes = {}
    with pair.setup():
        pair.need_boot_place("child")
        dc.to_place(pair, "child", *OPEN)
        face_each_other(pair)
        for name in (SWORD, SHIELD):
            pair.give("B", "PouchData.%s.StockNum" % name)
    # 2. the other player's real Player deleted and made again in each game, then our slot must be ours again
    for away, seer in (("A", "B"), ("B", "A")):
        m = pair.log[seer].mark()
        pair.warp_one(away, *AWAY)
        pair.step_both(90)
        pair.warp_one(away, *OPEN)
        pair.until_in_play("%s back in play at %s" % (away, OPEN[1]), games=(away,), max_frames=600)
        pair.step_both(120)
        got = [ln for ln in pair.log[seer].since(m) if re.search(SLOT_OURS, ln)]
        notes["slot_ours_" + seer] = len(got)
        assert got, "%s: %s left and came back (its copy deleted and made in %s), no fix-499 line %r" % (
            seer, away, seer, SLOT_OURS)
        for x in ("A", "B"):     # the slot itself (fix-499's bridge state field): our own Link's EquipmentUser
            ours = pair.state(x).get(SLOT_FIELD)
            notes["%s_after_%s_left" % (SLOT_FIELD, away) + "_" + x] = ours
            assert ours is True, "%s: state %s = %r after %s left and came back (want true: the game's equip slot names %s's own Link)" % (
                x, SLOT_FIELD, ours, away, x)
    with pair.setup():
        dc.to_place(pair, "child", *OPEN)
        face_each_other(pair)
    pair.log["A"].mark()
    pair.act("B", "wear weapon %s" % SWORD)
    pair.expect_log("B", r"coop: test wear weapon %s: set" % SWORD, max_frames=60)
    pair.act("B", "wear shield %s" % SHIELD)
    pair.expect_log("B", r"coop: test wear shield %s: set" % SHIELD, max_frames=60)
    pair.step_both(30)
    pair.act("B", "dress all")
    pair.step_both(60)
    e = pair.state("B").get("equips") or {}
    notes["B_equips"] = {k: e.get(k) for k in ("weapon", "shield")}
    assert e.get("weapon") == SWORD and e.get("shield") == SHIELD, "B's own equips after dress: %s" % notes["B_equips"]
    pair.expect_log("A", EQUIP_B, max_frames=300)
    for x in ("A", "B"):
        pair.check_shot(x, "gear499-worn", tolerance=0.80)
    pair.press("B", ["Y"], frames=SWING_FRAMES)
    for x in ("A", "B"):
        pair.check_shot(x, "gear499-swing", tolerance=0.80)
    pair.step_both(30)
    for x in ("A", "B"):
        pair.never_log(x, CRASH_LINE)
    pair.notes.append("gear499: " + ", ".join("%s=%r" % kv for kv in sorted(notes.items())))
