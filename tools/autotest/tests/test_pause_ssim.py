"""test_smoke.py::test_pause's shot compare (PAUSE_PAGE_BOX): a different world BEHIND the translucent pause page must
pass, a wrong ammo number must fail. Uses the stored refs; no game (smoke-pause-ssim; rc17h 0.8839 FLAKY)."""
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ING = os.path.join(HERE, "..", "ingame")
sys.path.insert(0, ING)
import imagecheck  # noqa: E402

OLD_BOX = [(0.0, 0.0, 0.56, 1.0), (0.0, 0.0, 1.0, 0.10)]


def _box():
    with open(os.path.join(ING, "test_smoke.py"), encoding="utf-8") as f:
        src = f.read()
    line = [l for l in src.splitlines() if l.startswith("PAUSE_PAGE_BOX = ")][0]
    return eval(line.split("=", 1)[1])


class PausePageShot(unittest.TestCase):
    def setUp(self):
        from PIL import Image
        self.Image = Image
        self.tmp = tempfile.mkdtemp()
        self.ref = os.path.join(ING, "refs", "smoke-pause-A.png")

    def _save(self, im, name):
        p = os.path.join(self.tmp, name)
        im.save(p)
        return p

    def _other_world(self):
        """The ref with another backdrop: the right half below the bar, the panel's right rim and the bar's lower edge
        (y 9-10 %) redrawn (a different camera facing). The panel's right edge is at x 56.6 % (725 of 1280 px)."""
        from PIL import ImageOps
        im = self.Image.open(self.ref).convert("RGB")
        w, h = im.size
        for box in ((int(.566 * w), int(.085 * h), w, int(.10 * h)),           # bar's lower edge, right part
                    (int(.566 * w), int(.10 * h), w, h)):                   # right of the panel
            part = im.crop(box)
            im.paste(ImageOps.mirror(ImageOps.invert(part)).point(lambda v: v // 2 + 40), box)
        return im

    def test_other_backdrop_passes_and_old_box_did_not_see_it(self):
        im = self._other_world()
        p = self._save(im, "world.png")
        r = imagecheck.compare(p, self.ref, 0.90, box=_box())
        self.assertTrue(r["ok"], r["why"])
        self.assertGreaterEqual(r["score"], 0.95)
        # (the old box's 8-10 % strip and x 53-56 % rim saw the backdrop)
        self.assertLess(imagecheck.compare(p, self.ref, 0.90, box=OLD_BOX)["score"], r["score"])

    def test_wrong_ammo_fails(self):
        from PIL import ImageDraw
        for name, pos in (("slingshot 43", (237, 208)), ("bombs 20", (128, 478))):
            im = self._other_world()
            d = ImageDraw.Draw(im)
            d.rectangle([pos[0] - 2, pos[1], pos[0] + 14, pos[1] + 22], fill=(30, 25, 20))
            d.text((pos[0], pos[1] + 4), "7", fill=(255, 255, 255))
            r = imagecheck.compare(self._save(im, "ammo.png"), self.ref, 0.90, box=_box())
            self.assertFalse(r["ok"], "%s changed but passed: %s" % (name, r["why"]))

    def test_unchanged_passes(self):
        r = imagecheck.compare(self.ref, self.ref, 0.90, box=_box())
        self.assertTrue(r["ok"])

    def test_rc17h_shots_when_present(self):
        d = os.path.join(HERE, "..", "..", "..", "..", "coord-multiplayer", "offline", "rc0121-38f7030bd-smoke",
                         "lane1", "shots")
        for x in "AB":
            p = os.path.join(d, "smoke-pause-%s.png" % x)
            if not os.path.exists(p):
                self.skipTest("rc17h shot not on this machine")
            r = imagecheck.compare(p, os.path.join(ING, "refs", "smoke-pause-%s.png" % x), 0.90, box=_box())
            self.assertTrue(r["ok"], r["why"])


if __name__ == "__main__":
    unittest.main()
