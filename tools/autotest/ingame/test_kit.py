"""The short gate's kit smoke on the PACKAGED kit (needs_kit: runs only with --kit-ls, the kit pair the gate built from
the kit zip; the dev lanes are not what players install). Replaces the old groups.py smoke of
coord-multiplayer/offline/testkit-01113.ps1 ('[rc7]' hs-players + hs-puppets):

| Old check (testkit-01113.ps1 smoke group) | Here |
|---|---|
| A + B 'coop: connected' | test_smoke.py test_connect (same line + both games list two connected players) |
| A "coop: drawing over Hookshot's picture" | test_kit_overlay_game_look: the line on A AND B, in the game look (not the 'plain look' fallback of a game built without our patch) |
| A 'coop: mods: oot-remake-randomizer .*: on' | test_kit_randomizer_on: the mod list line on A, its exact form cited below |
| B P1 / A P2 CoopPuppet spawned | test_rows.py test_puppets_spawn (same lines + each game's world list) |
| (none: no screenshot, so every run was UNPROVEN) | the smoke tier's pause shots + a bridge shot of each game here, compared to refs |

Run (the gate's kit pair laid out as KIT_LS/lane1-A/-B, lane-server.txt by lane_record.py):
  pytest tools/autotest/ingame --lanes 1 --kit-ls KIT_LS --expect-commit SHA -k "test_smoke or test_puppets_spawn or test_kit"

Sources:
- the overlay lines: hookshot/src/coop_hookshot.cpp DrawGameLook ("coop: drawing over Hookshot's picture: chat lines,
  name tags (WxH)" + optional "; no turned pictures") and the fallback ("...); plain look: this Hookshot has no
  hos_coop_draw2"), each said once per game.
- the mod line: hookshot/src/coop_mods.cpp Loader (line = name + " (" + id + " " + version + "): " + "on"/"off"), with
  the "coop: mods: " prefix (coop_mods_runtime.cpp hooks); the mod folder and id 'oot-remake-randomizer' are the kit's
  (tools/release/kit/scripts/kit-paths.ps1 '$mods\\oot-remake-randomizer'); 0.11.13's gate log:
  "coop: mods: oot-remake-randomizer (oot-remake-randomizer " (offline/testkit-01113/result.txt).
"""
import os

import pytest

from pair import CHUNK, FPS
from test_rows import need_child_in_play

pytestmark = pytest.mark.needs_kit

OVERLAY = r"coop: drawing over Hookshot's picture: chat lines, name tags \(\d+x\d+\)"
PLAIN_LOOK = r"coop: drawing over Hookshot's picture: .*plain look"
RANDO_ON = r"coop: mods: oot-remake-randomizer \(oot-remake-randomizer \S+\): on"

# Row 432 (0.13.0 gate: kit-in-play-A colour SSIM 0.30 on the whole frame; grass and leaves move in the wind, the other
# player stands somewhere else each run, and B's shot was never taken because A's assert came first).
# (1) LOOK_QUIET: the shot waits until, on BOTH games, the other player's puppet is in the world list (CoopPuppet_ or
#     CoopNative_, as test_rows.test_puppets_spawn) and no menu has shown for 5 s of game: co-op's menus shut
#     (state coop_menu 'closed', menu.minus / menu.coop not open), not loading, no event, and a fresh Link sample (the
#     game's own pause screen runs no Link update, so its 'pos' is null: docs/playtest.md "State"). Any frame that
#     fails one of these starts the 5 s again, so the place-name banner and a closing pause are gone (Coordinator #246).
# (2) HARD on the HUD boxes that stay still run to run, SOFT (reported, the coordinator looks) on the rest
#     (Coordinator #248 15:1x 12-03, carry-design-a's middle way; release-0131 measured, imagecheck's own 320-wide 8x8
#     colour SSIM): pre-gate run 1 (c242dc3d) vs the native-OFF ref of 460df2ad7, same setup: item box 0.971, minimap
#     0.969; the ref of another camera (native ON): 0.58 / 0.42; that ref with the item box, the ammo number or the
#     minimap painted over: about 0.0 in its box. The whole frame (0.16: the windmill turns, the puppet stands
#     elsewhere) and the hearts/items row and party text (they animate: 0.45 / 0.52 at full size) are SOFT only.
#     Refs: pre-gate run 1's A and B shots (Coordinator #248 looked: HUD right, no heart ring).
#     Final gate 397923fd (16:30 UTC): B's minimap box 0.873 < 0.90 with a right picture (the world shows through the
#     minimap's edge and Link's own map arrow turns with him), so the minimap went SOFT too (Coordinator #248 16:3x);
#     only the item box stays HARD: 0.979 / 0.957 (final A / B), 0.971 (460df2ad7 ref vs run 1), item box or ammo
#     number painted over about 0.0. Every box's score is logged, HARD and SOFT.
#     Final gate rerun d9251d1a (17:36 UTC): B's item box 0.878 on a right picture (the sky/rock behind the frame;
#     passed on the rerun), so (Coordinator #248 17:4x) the item box AND the minimap are HARD at LOOK_TOLERANCE 0.75.
#     Measured (release-0131), item box / minimap: right HUD, all 3 gate runs' A/B shots vs the refs 0.957-1.000 /
#     0.873-1.000 (lowest seen: item 0.878, minimap 0.873); item box painted over -0.06, the ammo number painted over
#     0.15, ONE digit changed (43 -> 44) 0.13-0.14, the item icon mirrored -0.02, minimap painted over -0.13: all FAIL.
#     NOT caught: a change outside these two boxes (hearts, party list, the rest of the frame: SOFT, the coordinator
#     looks at the shots), and a minimap change smaller than its map art (Link's arrow turning scores right).
# (3) Both games' shots are taken before either is judged.
LOOK_QUIET_FRAMES = 5 * FPS     # 5 s of game
LOOK_WAIT_FRAMES = 1800         # ~60 s of game at most for the puppets + the quiet
LOOK_TOLERANCE = 0.75
LOOK_HARD = (("item box", (0.89, 0.03, 0.96, 0.18)),      # the item box (C buttons, ammo), top right
             ("minimap", (0.875, 0.71, 0.97, 0.93)))      # the minimap, bottom right
LOOK_HARD_BOX = [b for _, b in LOOK_HARD]                 # imagecheck.compare scores the LOWEST box: each must pass
LOOK_SOFT = (("whole frame", None),
             ("hearts + item row", (0.04, 0.05, 0.13, 0.23)),
             ("party list", (0.04, 0.415, 0.15, 0.50)))


def keep_try(path):
    """A copy of the shot at path as <name>-tryN.png beside it (N = the first free number from 1), so the rerun of a
    failed test (bt_plugin's one FLAKY rerun) does not overwrite the shot that failed (Coordinator #248 17:38 12-03:
    final gate rerun d9251d1a kept only the retry's B shot, not the 0.878 one). Returns the copy's path, or None."""
    import shutil
    if not path or not os.path.exists(path):
        return None
    stem, ext = os.path.splitext(path)
    n = 1
    while os.path.exists("%s-try%d%s" % (stem, n, ext)):
        n += 1
    out = "%s-try%d%s" % (stem, n, ext)
    shutil.copyfile(path, out)
    return out


def puppet_in_world(pair, x):
    w = pair.c[x].world().get("world") or {}
    return any((a.get("name") or "").startswith(("CoopPuppet_", "CoopNative_")) for a in w.get("actors") or ())


def look_quiet(pair, x):
    """Game x shows play with no menu now: why not (a short text), or '' when quiet."""
    st = pair.state(x)
    menu = st.get("menu") or {}
    if st.get("loading") or st.get("event"):
        return "loading or in an event"
    if (st.get("coop_menu") or "closed") != "closed" or (menu.get("minus") or {}).get("open") or (menu.get("coop") or {}).get("open"):
        return "a co-op menu is open"
    if st.get("pos") is None:
        return "no fresh Link sample (a pause screen or a load): %s" % st.get("not_ready")
    if not puppet_in_world(pair, x):
        return "no CoopPuppet_/CoopNative_ in the world list"
    return ""


def wait_look_ready(pair, games=("A", "B"), quiet_frames=LOOK_QUIET_FRAMES, max_frames=LOOK_WAIT_FRAMES):
    """Steps both games until every game of `games` has been look_quiet for quiet_frames frames in a row."""
    quiet, ran, why = 0, 0, ""
    while True:
        why = "; ".join("%s: %s" % (x, w) for x, w in ((x, look_quiet(pair, x)) for x in games) if w)
        quiet = 0 if why else quiet
        if not why and quiet >= quiet_frames:
            return ran
        if ran >= max_frames:
            raise AssertionError("the look shot's wait: not %d quiet frames with both puppets after %d frames (last: %s)"
                                 % (quiet_frames, ran, why or "quiet %d frames" % quiet))
        pair.step_both(CHUNK)
        ran += CHUNK
        if not why:
            quiet += CHUNK


@pytest.mark.budget(120)
@pytest.mark.look
@pytest.mark.row("kit smoke: co-op overlay in the game look on each game (hs-players overlay)")
def test_kit_overlay_game_look(pair):
    with pair.setup():
        need_child_in_play(pair)
    for x in ("A", "B"):
        line = pair.log[x].find(OVERLAY, pos=0)
        assert line, "%s: no '%s' since the start (the overlay never drew)" % (x, OVERLAY)
        assert not pair.log[x].find(PLAIN_LOOK, pos=0), (
            "%s draws the plain look: the kit's game misses our hos_coop_draw2 patch: %s" % (x, line))
    ran = wait_look_ready(pair)
    pair.notes.append("look shot after %d frames of wait (puppets in both worlds, %d quiet frames)" % (ran, LOOK_QUIET_FRAMES))
    import imagecheck
    fails = []
    for x in ("A", "B"):       # both shots first (row 432: B's was never taken when A failed)
        try:
            pair.check_shot(x, "kit-in-play", tolerance=LOOK_TOLERANCE, box=LOOK_HARD_BOX)   # HARD: a missing shot or a box below 0.75
        except AssertionError as e:
            fails.append(str(e))
        last = pair.shots[-1] if pair.shots else {}
        kept = keep_try(last.get("path")) if last.get("game") == x else None
        if kept:
            pair.notes.append("%s look shot of this attempt kept as %s" % (x, kept))
        if last.get("game") == x and last.get("path") and os.path.exists(last.get("ref") or ""):
            hard = ["%s %.3f" % (k, imagecheck.ssim(last["path"], last["ref"], box=b)[0]) for k, b in LOOK_HARD]
            soft = ["%s %.3f" % (k, imagecheck.ssim(last["path"], last["ref"], box=b)[0]) for k, b in LOOK_SOFT]
            pair.notes.append("%s look colour SSIM: HARD (>= %.2f) %s; SOFT (reported only, the coordinator looks) %s"
                              % (x, LOOK_TOLERANCE, ", ".join(hard), ", ".join(soft)))
    assert not fails, " | ".join(fails)


@pytest.mark.budget(60)
@pytest.mark.row("kit smoke: the kit's randomizer mod on (hs-players randomizer)")
def test_kit_randomizer_on(pair):
    with pair.setup():
        need_child_in_play(pair)
    assert pair.log["A"].find(RANDO_ON, pos=0), "A: no '%s' since the start (the kit's randomizer is not on)" % RANDO_ON
    if not pair.log["B"].find(RANDO_ON, pos=0):
        pair.notes.append("B: no randomizer-on line (the old smoke judged A only)")
