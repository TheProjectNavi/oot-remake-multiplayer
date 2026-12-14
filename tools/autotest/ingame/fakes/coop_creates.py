"""Fake reactions of the smoke's create check (smoke-drop-check, test_smoke.test_coop_creates + the end of
test_title_and_load_again; create_check.py cites every line). Only with BT_FAKE_CREATES=<mode> (both games) or
'<tag>:<mode>' (that game only); without it nothing is logged here.

Modes (the other player's copy in this game's log, from the boot; the lines are the real module's, see create_check):
  clean       the native player on, the other player's CoopNative_Child made (again after a load from the title)
  drop        the native player on, its CoopNative_Child create dropped by the game, state 4 (rc17b shot tour game A)
  timeout     the native player on, its CoopNative_Child create timed out and never made after
  nonative    the native player on, only the plain puppet made (no native copy, no fallback line)
  pvp         the native player on, PvP copies all session: only the plain _Pvp puppet made (the rc17d smoke: a FAIL
              since native-pvp-0130, B #203 11:52: a PvP copy is the native copy too)
  pvpnative   the native player on, PvP copies all session: the other player's CoopNative_Child_Pvp made (again after a
              load from the title)
  spawndrop   clean, plus a CoopShotTrail_Seed create the game dropped (rc17 shot tour, coop_spawn.cpp)
  dropload    clean at the boot; at the load from the title its CoopNative_Child create dropped (state 4)
"""
import os

SETTINGS = ("coop: puppets on, actor by age, native player: a Link with the game's own look moves as the game's own Link "
            "where the game has the input wraps (LICHII_COOP_NATIVE_PLAYER=0 turns it off)")
WRAPS = ("coop: native player: this game has the input wraps (patch 0017): a Link with the game's own look moves as the "
         "game's own Link")


def mode(game):
    for part in (os.environ.get("BT_FAKE_CREATES") or "").split(","):
        tag, _, m = part.strip().rpartition(":")
        if m and (not tag or tag == game.tag):
            return m
    return None


def _them(game):
    return 2 if game.tag == "A" else 1


def _native_made(game):
    n = _them(game)
    game.say("coop: puppet: P%d: create CoopNative_Child requested (returned 0x1), handle slot 0x1000030110" % n)
    game.say("coop: puppet: P%d CoopNative_Child spawned after 1058 ms: request 0x104cbc2788, actor 0x10525a2c30, "
             "state 4, at (-35.11, 98.05, 8.33)" % n)


def _pvp_made(game):
    n = _them(game)
    game.say("coop: puppet: P%d: create CoopPuppet_Child_Red_Carry_Pvp requested (returned 0x1), handle slot "
             "0x1000030110" % n)
    game.say("coop: puppet: P%d CoopPuppet_Child_Red_Carry_Pvp spawned after 185 ms: request 0x104cbc1cd8, actor "
             "0x1055d17fb8, state 4, at (-119.08, 96.67, 58.70), sound list CoopPuppet_Child" % n)


def _pvp_native_made(game):
    n = _them(game)
    game.say("coop: puppet: P%d: create CoopNative_Child_Pvp requested (returned 0x1), handle slot 0x1000030110" % n)
    game.say("coop: puppet: P%d CoopNative_Child_Pvp spawned after 1058 ms: request 0x104cbc2788, actor 0x10525a2c30, "
             "state 4, at (-35.11, 98.05, 8.33)" % n)


def setup(game):
    m = mode(game)
    if m is None:
        return
    n = _them(game)
    game.say(SETTINGS)
    game.say(WRAPS)
    if m in ("clean", "spawndrop", "dropload"):
        _native_made(game)
        if m == "spawndrop":
            game.say("coop: spawn: CoopShotTrail_Seed: create copy 1")
            game.say("coop: spawn: CoopShotTrail_Seed: request dropped")
    elif m == "drop":
        game.say("coop: puppet: P%d: create CoopNative_Child requested (returned 0x1), handle slot 0x1000030120" % n)
        game.say("coop: puppet: P%d: request 0x104cbc24b8 dropped (state 4); trying again in 5 s" % n)
    elif m == "timeout":
        game.say("coop: puppet: P%d: create CoopNative_Child requested (returned 0x1), handle slot 0x1000028110" % n)
        game.say("coop: puppet: P%d CoopNative_Child not spawned after 10000 ms (actor 0, state -); trying again in 5 s"
                 % n)
    elif m == "nonative":
        game.say("coop: puppet: P%d: create CoopPuppet_Child_Red requested (returned 0x1), handle slot 0x1000030110" % n)
        game.say("coop: puppet: P%d CoopPuppet_Child_Red spawned after 120 ms: request 0x104cbc2ea8, actor "
                 "0x105257a840, state 4, at (-35.11, 98.05, 8.33), sound list CoopPuppet_Child" % n)
    elif m == "pvp":
        game.say("coop: pvp native: _Pvp copies for players %#x (PvP on)" % n)
        _pvp_made(game)
    elif m == "pvpnative":
        game.say("coop: pvp native: _Pvp copies for players %#x (PvP on)" % n)
        _pvp_native_made(game)


def press(game, buttons):
    """The load from the title (Pair.load_both's A there): the other player's copy is made again, as after any load."""
    m = mode(game)
    if m in ("clean", "pvp", "pvpnative", "dropload") and game.at_title and "A" in buttons:
        made = {"clean": _native_made, "pvp": _pvp_made, "pvpnative": _pvp_native_made, "dropload": _native_dropped}[m]
        game.later(30, lambda: made(game))
    return False


def _native_dropped(game):
    n = _them(game)
    game.say("coop: puppet: P%d: create CoopNative_Child requested (returned 0x1), handle slot 0x1000030120" % n)
    game.say("coop: puppet: P%d: request 0x104cbc24b8 dropped (state 4); trying again in 5 s" % n)
