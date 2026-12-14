"""0.13.2 gate (release-0132b, Coordinator #263 08:1x UTC 2026-12-04): enemy forms on the PUBLIC kit (the kill gate, no
LICHII_COOP_FORMS_ALL), the unlock notice, a swap through the strip, the other game's copy, back to Link.

| Test | Rows | Boot | Kind |
|---|---|---|---|
| test_forms_unlock_swap | forms kill gate (design-form-unlock-counts), unlock banner (design-form-unlock-banner), strip (row 467), copies (P3) | kit with LICHII_COOP_FORMS_ALL=0 (every form is open by default since fix-forms-locked-0140) | module log + LOOK shots of both games (4) |

Steps:
1. Both child in Kokiri Forest at FrontDekuTree (test_carry_talk_0132 OPEN). A's Moblin counter
   `DefeatedEnemyNum.Enemy_Moblin` (the game's own enemy-book Int; docs/enemy-forms.md "The kill gate") set to NEED-1 = 3
   (lichii/hook/coop_form_thresholds.inc: Enemy_Moblin needs 4). After the 500 ms read, A's log has the kill-gate line
   'unlocked kinds (kills/needed on this save)' (coop_enemy_forms_unlock.cpp:312) and never the FORMS_ALL one (:311).
2. The counter to 4 (what the game's kill does: its death procedure raises the same Int): A's log 'form unlock notice:
   Enemy_Moblin earned' (coop_form_unlock_notice.cpp:59) and the banner line 'native ui: form unlock notice: <text>'
   (hookshot/src/coop_hookshot.cpp:2189); a later 'unlocked kinds' line names Moblin. Shot: the banner.
3. A holds the left stick in (LS; docs/enemy-forms.md: the forms button, held 0.5 s opens the strip): 'swap menu: opened on
   slot' (coop_enemy_forms_game.cpp:1582); RIGHT moves the cursor, a let-go takes the slot (:1586). Slots are tried in
   order until a let-go takes an unlocked form ('strip: <name> picked', :1768). B's log: 'player 1's copy is live'
   (coop_form_copies_game.cpp:555). Shots: A in the form, B seeing A's form.
4. A holds LS again (the strip opens on Link) and lets go: 'back to Link:' (:1939). No crash line in either game.
"""
import os
import re
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import test_dbno_crawl as dc   # noqa: E402  (to_place)
from bt_plugin import CRASH_LINE  # noqa: E402

OPEN = ("KokiriForest_Child", "FrontDekuTree")       # test_carry_talk_0132.py OPEN
COUNTER = "DefeatedEnemyNum.Enemy_Moblin"            # coop_form_thresholds.inc row Enemy_Moblin (needs 4)
NEED = 4
READ_FRAMES = 60      # the counters are read every 500 ms (docs/enemy-forms.md "The kill gate"): 2 s at 30 fps
NOTICE_FRAMES = 150   # the notice waits for free play (coop_form_unlock_notice.cpp:59), then the banner
HOLD_OPEN = 30        # LS held 1 s (> the 0.5 s hold that opens the strip)
MOVE = 6              # one RIGHT press inside the strip (repeat only after 400 ms held)
FORM_FRAMES = 150     # the form made + the copy live on the other game (kMakeMs-scale wait, 5 s)
MAX_SLOTS = 24        # slots tried in the strip (Link + every kind of the pack: coop_enemy_forms_kinds.h has 20)
KILL_GATE = r"unlocked kinds \(kills/needed on this save\): (.*)"
ALL_GATE = r"unlocked kinds \(all forms open"
EARNED = r"form unlock notice: Enemy_Moblin earned"
BANNER = r"coop: native ui: form unlock notice: (.*)"
OPENED = r"coop: enemy form: swap menu: opened on slot (\d+)"
CLOSED = r"coop: enemy form: swap menu: closed by ([^,]*), (.*)"
PICKED = r"coop: enemy form: strip: (.*) picked"
COPY_LIVE = r"coop: enemy form copies: player \d+'s copy is live"
BACK = r"coop: enemy form: back to Link: (.*)"


def found(pair, x, pattern, pos=0):
    rx = re.compile(pattern)
    return [m for m in (rx.search(ln) for ln in pair.log[x].since(pos)) if m]


def wait_for(pair, x, pattern, pos, frames):
    ran = 0
    while ran < frames and not found(pair, x, pattern, pos):
        pair.step_both(10)
        ran += 10
    return found(pair, x, pattern, pos)


def strip_take(pair, rights):
    """A holds LS (the strip opens), presses RIGHT `rights` times while still holding, then lets go. Returns the log
    mark before the hold."""
    a0 = pair.log["A"].mark()
    pair.press("A", ["LS"], frames=HOLD_OPEN)
    assert found(pair, "A", OPENED, a0), "A: LS held %d frames, no 'swap menu: opened' line (the forms button)" % HOLD_OPEN
    for _ in range(rights):
        pair.press("A", ["LS", "RIGHT"], frames=MOVE)
        pair.press("A", ["LS"], frames=MOVE)
    pair.press("A", [], frames=4)          # let go: takes the slot under the cursor
    pair.step_both(10)
    return a0


@pytest.mark.budget(600)   # ESTIMATED: one warp + up to ~24 strip tries + ~1500 frames + 4 shots
@pytest.mark.look
@pytest.mark.needs_kit   # the gate's kit pair only (--kit-ls): the fake game has no forms
@pytest.mark.row("0.13.2 forms on the public kit: kill gate, unlock notice, strip swap, other game's copy, back to Link")
def test_forms_unlock_swap(pair):
    notes = {}
    with pair.setup():
        pair.need_boot_place("child")
        dc.to_place(pair, "child", *OPEN)
        pair.flag("A", COUNTER, NEED - 1)
    a0 = pair.log["A"].mark()
    pair.step_both(READ_FRAMES)
    assert not found(pair, "A", ALL_GATE, 0), (
        "A: every form open (the default since fix-forms-locked-0140): this test needs LICHII_COOP_FORMS_ALL=0 in the kit")
    gate = wait_for(pair, "A", KILL_GATE, 0, READ_FRAMES)
    assert gate, "A: no 'unlocked kinds (kills/needed on this save)' line: the forms kill gate is not running"
    notes["kinds_before"] = gate[-1].group(1)[:200]
    # 2. the counter passes the gate
    pair.flag("A", COUNTER, NEED)
    earned = wait_for(pair, "A", EARNED, a0, NOTICE_FRAMES)
    banner = wait_for(pair, "A", BANNER, a0, NOTICE_FRAMES)
    notes["banner"] = banner[-1].group(1) if banner else None
    assert earned, "A: Moblin counter %d -> %d, no 'form unlock notice: Enemy_Moblin earned' line" % (NEED - 1, NEED)
    assert banner and "left stick" in banner[-1].group(1), "A: no unlock banner line naming the left stick: %r" % notes["banner"]
    pair.check_shot("A", "forms0132-banner", tolerance=0.80)
    after = found(pair, "A", KILL_GATE, a0)
    assert after and "Moblin" in after[-1].group(1), "A: Moblin not in the unlocked kinds after the counter: %r" % (
        after[-1].group(1)[:200] if after else None)
    pair.step_both(90)                      # let the banner go
    # 3. swap through the strip: try slots in order until one takes an unlocked form
    b0 = pair.log["B"].mark()
    picked, tries = None, []
    for rights in range(1, MAX_SLOTS):
        m = strip_take(pair, rights)
        closed = found(pair, "A", CLOSED, m)
        tries.append(closed[-1].group(2) if closed else "no close line")
        p = wait_for(pair, "A", PICKED, m, 30)
        if p:
            picked = p[-1].group(1)
            break
    notes["strip_tries"] = len(tries)
    assert picked, "A: no slot of the strip took a form (closes: %s)" % tries
    notes["picked"] = picked
    live = wait_for(pair, "B", COPY_LIVE, b0, FORM_FRAMES)
    assert live, "B: A took the form %r, no 'player N's copy is live' line on B" % picked
    pair.step_both(30)
    pair.check_shot("A", "forms0132-form", tolerance=0.80)
    pair.check_shot("B", "forms0132-copy", tolerance=0.80)
    # 4. back to Link: the strip opens on Link in a form, a let-go takes it
    m = strip_take(pair, 0)
    back = wait_for(pair, "A", BACK, m, 90)
    assert back, "A: in the form %r, LS held and let go, no 'back to Link' line" % picked
    notes["back"] = back[-1].group(1)
    pair.step_both(60)
    for x in ("A", "B"):
        pair.never_log(x, CRASH_LINE)
    pair.check_shot("A", "forms0132-link", tolerance=0.80)
    pair.notes.append("forms0132: " + ", ".join("%s=%r" % kv for kv in sorted(notes.items())))
