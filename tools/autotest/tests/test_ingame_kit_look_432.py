"""Row 432: the kit look shot's wait (ingame/test_kit.py wait_look_ready / look_quiet) on a stub pair, no game.
The shot waits for both puppets and 5 s of game with no menu; any menu, load, pause (no fresh Link sample) or a
missing puppet starts the 5 s again; past the bound it fails naming the last reason. The look compare: HARD only on
the item box and the minimap of the stored refs at 0.75 (painted over, one ammo digit changed or the icon mirrored:
fails), SOFT on the rest."""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "ingame"))
import test_kit as K  # noqa: E402
from pair import CHUNK, FPS  # noqa: E402


class Client:
    def __init__(self, game):
        self.game = game

    def world(self):
        return {"world": {"actors": [{"name": "Player_Child"}] + ([{"name": "CoopPuppet_Child"}] if self.game.puppet() else [])}}


class Game:
    """Plays a script: frame -> overrides of a quiet in-play state, from that frame on (last match wins)."""
    def __init__(self, script=(), puppet_from=0):
        self.frame, self.script, self.puppet_from = 0, list(script), puppet_from

    def puppet(self):
        return self.frame >= self.puppet_from

    def state(self):
        st = {"pos": [0.0, 0.0, 0.0], "loading": False, "event": False, "coop_menu": "closed",
              "menu": {"minus": {"open": False}, "coop": {"open": False}}, "not_ready": None}
        for (a, b), over in self.script:
            if a <= self.frame < b:
                st.update(over)
        return st


class StubPair:
    def __init__(self, a, b):
        self.g = {"A": a, "B": b}
        self.c = {x: Client(g) for x, g in self.g.items()}
        self.notes = []

    def state(self, x):
        return self.g[x].state()

    def step_both(self, frames):
        for g in self.g.values():
            g.frame += frames


class LookWait432(unittest.TestCase):
    def test_quiet_from_the_start_waits_5_s(self):
        self.assertEqual(K.LOOK_QUIET_FRAMES, 5 * FPS)
        p = StubPair(Game(), Game())
        self.assertEqual(K.wait_look_ready(p), K.LOOK_QUIET_FRAMES)

    def test_waits_for_the_puppet_on_each_game(self):
        p = StubPair(Game(), Game(puppet_from=300))
        self.assertEqual(K.wait_look_ready(p), 300 + K.LOOK_QUIET_FRAMES)

    def test_a_menu_or_pause_restarts_the_quiet(self):
        minus = ((0, 100), {"menu": {"minus": {"open": True}}})
        pause = ((200, 260), {"pos": None, "not_ready": "old snapshot"})   # the game's own pause: no Link update
        p = StubPair(Game([minus]), Game([pause]))
        self.assertEqual(K.wait_look_ready(p), 260 + K.LOOK_QUIET_FRAMES)

    def test_coop_menu_load_and_event_are_not_quiet(self):
        for over in ({"coop_menu": "customize"}, {"menu": {"coop": {"open": True}}}, {"loading": True}, {"event": True}):
            g = Game([((0, 10 ** 6), over)])
            self.assertTrue(K.look_quiet(StubPair(g, Game()), "A"), over)

    def test_never_quiet_fails_naming_why(self):
        p = StubPair(Game(), Game(puppet_from=10 ** 6))
        with self.assertRaises(AssertionError) as c:
            K.wait_look_ready(p, max_frames=10 * CHUNK)
        self.assertIn("B: no CoopPuppet_/CoopNative_", str(c.exception))



class LookBoxes432(unittest.TestCase):
    """The HARD boxes on the stored refs (refs/kit-in-play-A/-B.png, pre-gate run 1 of 0.13.1)."""
    def setUp(self):
        import tempfile
        self.tmp = tempfile.mkdtemp()
        self.refs = os.path.join(os.path.dirname(HERE), "ingame", "refs")

    def tearDown(self):
        import shutil
        shutil.rmtree(self.tmp, ignore_errors=True)

    def painted(self, x, box_px):
        """refs/kit-in-play-<x>.png with box_px (l, t, r, b pixels) painted over by the picture 200 px below it."""
        import numpy as np
        from PIL import Image
        a = np.asarray(Image.open(os.path.join(self.refs, "kit-in-play-%s.png" % x)).convert("RGB")).copy()
        l, t, r, b = box_px
        a[t:b, l:r] = a[t + 200:b + 200, l:r] if b + 200 <= a.shape[0] else a[t - 200:b - 200, l:r]
        out = os.path.join(self.tmp, "painted-%s-%d.png" % (x, l))
        Image.fromarray(a).save(out)
        return out

    def test_boxes_are_hud_corners(self):
        for left, top, right, bottom in K.LOOK_HARD_BOX:
            self.assertTrue(0.85 <= left < right <= 1 and 0 <= top < bottom <= 1, (left, right))
        self.assertIn(("whole frame", None), K.LOOK_SOFT)
        self.assertEqual([k for k, _ in K.LOOK_HARD], ["item box", "minimap"])
        self.assertNotIn("minimap", [k for k, _ in K.LOOK_SOFT])
        self.assertEqual(K.LOOK_TOLERANCE, 0.75)

    def test_each_ref_passes_itself(self):
        import imagecheck
        for x in ("A", "B"):
            ref = os.path.join(self.refs, "kit-in-play-%s.png" % x)
            r = imagecheck.compare(ref, ref, K.LOOK_TOLERANCE, box=K.LOOK_HARD_BOX)
            self.assertTrue(r["ok"], (x, r["why"]))

    def changed(self, x, name, fn):
        import numpy as np
        from PIL import Image
        a = np.asarray(Image.open(os.path.join(self.refs, "kit-in-play-%s.png" % x)).convert("RGB")).copy()
        fn(a)
        out = os.path.join(self.tmp, "changed-%s-%s.png" % (x, name))
        Image.fromarray(a).save(out)
        return out

    def test_each_hard_box_painted_over_fails(self):
        import imagecheck
        for x in ("A", "B"):
            ref = os.path.join(self.refs, "kit-in-play-%s.png" % x)
            for px in ((1140, 40, 1225, 130), (1100, 500, 1250, 690)):    # the item box, the minimap (1280x720)
                r = imagecheck.compare(self.painted(x, px), ref, K.LOOK_TOLERANCE, box=K.LOOK_HARD_BOX)
                self.assertFalse(r["ok"], (x, px, r["why"]))

    def test_small_item_box_faults_fail(self):
        import numpy as np
        import imagecheck

        def digit(a):   # the ammo '43' -> '44': the 3 replaced by the 4 left of it
            a[97:123, 1201:1220] = a[97:123, 1182:1201]

        def icon(a):    # the item icon mirrored
            a[52:100, 1150:1195] = np.ascontiguousarray(a[52:100, 1150:1195][:, ::-1])
        for x in ("A", "B"):
            ref = os.path.join(self.refs, "kit-in-play-%s.png" % x)
            for name, fn in (("digit", digit), ("icon", icon)):
                r = imagecheck.compare(self.changed(x, name, fn), ref, K.LOOK_TOLERANCE, box=K.LOOK_HARD_BOX)
                self.assertFalse(r["ok"], (x, name, r["why"]))


class KeepTry432(unittest.TestCase):
    """Each attempt's look shot is kept as -tryN (a FLAKY rerun must not overwrite the shot that failed)."""

    def test_attempts_get_try1_then_try2(self):
        import tempfile
        import shutil
        d = tempfile.mkdtemp()
        try:
            shot = os.path.join(d, "kit-in-play-B.png")
            with open(shot, "wb") as f:
                f.write(b"first")
            self.assertEqual(K.keep_try(shot), os.path.join(d, "kit-in-play-B-try1.png"))
            with open(shot, "wb") as f:
                f.write(b"second")
            self.assertEqual(K.keep_try(shot), os.path.join(d, "kit-in-play-B-try2.png"))
            with open(os.path.join(d, "kit-in-play-B-try1.png"), "rb") as f:
                self.assertEqual(f.read(), b"first")
            self.assertIsNone(K.keep_try(os.path.join(d, "missing.png")))
            self.assertIsNone(K.keep_try(None))
        finally:
            shutil.rmtree(d, ignore_errors=True)

if __name__ == "__main__":
    unittest.main()
