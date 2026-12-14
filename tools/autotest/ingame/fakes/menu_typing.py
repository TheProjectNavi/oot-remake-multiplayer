"""Fake-game reactions for row 297 (ingame/test_menu_typing.py). After menu_pages.py (file-name order): on its - menu
state (game.mp_minus, the tree's page: design-menu-ux G3b), co-op's pages as the module has them:
- a page of the tree has the pad on its list at once (TreeFollow -> MinusEnterList): menu.minus.list true, view "main".
- on Co-op settings' list: UP / DOWN move over ROWS (menu.coop rows, focused, focused_name, typing); A on Room name
  types (typing true, the list the keys: menu.minus.keys, typed_chars = the name + its cursor mark); while typing A
  types the Letter key's letter (typed_chars + 1), B cancels (menu_pages' B leaves it alone then; with no typing it
  goes a page back).
BT_FAKE_TYPING=nokeys: the 0.12.0 bug, typing with no keys; =notext: a letter typed does not show (the bug's second
half); =nostart: A on Room name does nothing; =stuck: B does not end the typing.
test_room_name_keys_on_the_minus_menu must FAIL in all four.
"""
import os

ROWS = ["Your name", "Players when you host", "Port when you host", "Relay", "Room name", "List my room",
        "Auto-rejoin", "Password on this network", "Game", "Approve joins", "Gold Skulltulas", "Race mode",
        "Shared floor switches", "PvP", "Down but not out", "Difficulty"]
# (the real Settings page's order up to Difficulty: menu.coop focused_name as seen on lane 1 module 182cd53b5,
# difficulty-182cd53b 08:56 summary.md; Difficulty after HostRuleLines, coop_pause_menu.cpp:808. Not shortened:
# a shortened list hid a 14-step budget that never reached the 16th row)
ROOM = ROWS.index("Room name")
NAME = "squad-1"   # (the fake's saved room name)


def _bug():
    return os.environ.get("BT_FAKE_TYPING", "")


def setup(game):
    game.mt_seen = None        # the mp_minus last seen (a new page puts the list's cursor on its first row)
    game.mt_focus = 0
    game.mt_typing = False
    game.mt_chars = 0


def _menu(game):
    """A page of the tree shows (not the buttons, "main"): co-op's own page, its list has the pad."""
    return bool(game.mp_minus) and game.mp_minus[1] != "main"


def _follow(game):
    if game.mp_minus != game.mt_seen:
        game.mt_focus, game.mt_typing = 0, False
        game.mt_seen = game.mp_minus


def press(game, buttons):
    _follow(game)
    if not _menu(game):
        return False
    if game.mt_typing:
        if "A" in buttons and _bug() != "notext":
            game.mt_chars += 1
        if "B" in buttons and _bug() != "stuck":
            game.mt_typing = False
        return True   # (every press is the keys')
    if game.mp_minus[1] != "settings":
        return False
    if "DOWN" in buttons:
        game.mt_focus = min(len(ROWS) - 1, game.mt_focus + 1)
    if "UP" in buttons:
        game.mt_focus = max(0, game.mt_focus - 1)
    if "A" in buttons and game.mt_focus == ROOM and _bug() != "nostart":
        game.mt_typing, game.mt_chars = True, len(NAME) + 1   # ("squad-1_": the name and the cursor's "_")
    return bool({"A", "UP", "DOWN"} & set(buttons))


def typing(game):
    """menu_pages.press asks it: while typing, B is the keys' Cancel, not a page back."""
    return bool(getattr(game, "mt_typing", False))


def state(game, st):
    _follow(game)
    menu = st.setdefault("menu", {})
    m = menu.get("minus")
    if m and m.get("open"):
        keys = _menu(game) and game.mt_typing and _bug() != "nokeys"
        m.update(keys=keys, typed_chars=game.mt_chars if keys else -1, row=0, list=_menu(game))
    if _menu(game) and game.mp_minus[1] == "settings":
        menu["coop"] = {"open": True, "tab": "multiplayer", "page": "settings",
                        "rows": [{"name": n, "kind": "action"} for n in ROWS], "focused": game.mt_focus,
                        "focused_name": ROWS[game.mt_focus], "typing": game.mt_typing}
