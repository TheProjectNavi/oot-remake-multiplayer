"""Tests for tools/hookshot/check_site_signatures.py, on made-up code (no game bytes).
Run: python tools/hookshot/tests/test_check_site_signatures.py -v"""

import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import check_site_signatures as css  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
TEXT = 0x80020000


class SignatureTest(unittest.TestCase):
    def test_parse_nibbles_and_masks(self):
        self.assertEqual(css.parse_sig("3946a008 54000001/ff00001f f940??68"),
                         [(0x3946A008, 0xFFFFFFFF), (0x54000001, 0xFF00001F), (0xF9400068, 0xFFFF00FF)])
        with self.assertRaises(ValueError):
            css.parse_sig("????????")

    def test_two_words_in_four_functions_is_reported(self):
        # coop.title.step's old signature: the same two words open 4 functions; the b.ne after them differs.
        code = []
        # (as in the game: only the title screen's step goes on into its prologue: pacibsp; stp x29, x30)
        for bne, after in ((0x5400A921, 0xF9415814), (0x54000381, 0x3946A408), (0x54000B01, 0xD503237F),
                           (0x54000421, 0x3946A408)):
            code += [0xD503201F, 0x3946A008, 0x7100051F, bne, after, 0xA9017BFD]
        old = {"name": "coop.title.step", "signature": "3946a008 7100051f"}
        new = {"name": "coop.title.step", "builds": {"e0f3ccfa": {"fn": "f_%08x" % (TEXT + 4 * 13)}},
               "signature": "3946a008 7100051f 54000001/ff00001f d503237f a9017bfd"}
        bad, _ = css.check([old], code, TEXT, "e0f3ccfa")
        self.assertEqual(len(bad), 1)
        self.assertIn("found 4 times", bad[0])
        self.assertEqual(css.check([new], code, TEXT, "e0f3ccfa"), ([], 0))

    def test_wrong_function_and_guard(self):
        code = [0x11111111, 0x22222222, 0x33333333, 0x44444444]
        s = {"name": "x", "signature": "33333333", "signature_offset": 8,
             "builds": {"e0f3ccfa": {"fn": "f_%08x" % (TEXT + 4)}},
             "guards": [{"offset": 4, "signature": "55555555"}]}
        bad, _ = css.check([s], code, TEXT, "e0f3ccfa")
        self.assertEqual(len(bad), 2)
        self.assertIn("the table says", bad[0])
        self.assertIn("guard at +0x4", bad[1])

    def test_ips32_records(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "m.ips")
            with open(p, "wb") as f:
                f.write(b"IPS32" + (0x110).to_bytes(4, "big") + (4).to_bytes(2, "big") + b"\x01\x02\x03\x04")
                f.write((0x200).to_bytes(4, "big") + (0).to_bytes(2, "big") + (3).to_bytes(2, "big") + b"\xff")
                f.write(b"EEOF")
            self.assertEqual(css.load_ips(p), [(0x110, b"\x01\x02\x03\x04"), (0x200, b"\xff\xff\xff")])

    @unittest.skipIf(css.tomllib is None, "needs Python 3.11+ (tomllib)")
    def test_patches_v4_sites_parse(self):
        # Every [[site]] our patches add reads as TOML and its signature parses (the local check can run on them).
        sites = css.tomllib.loads(css.sites_from_patches(os.path.join(REPO, "hookshot", "patches-v4")))["site"]
        self.assertGreater(len(sites), 100)
        names = [s["name"] for s in sites]
        self.assertEqual(len(names), len(set(names)))
        for s in sites:
            if "signature" in s:
                css.parse_sig(s["signature"])
                self.assertGreaterEqual(len(s["signature"].split()), 2, s["name"])


if __name__ == "__main__":
    unittest.main()
