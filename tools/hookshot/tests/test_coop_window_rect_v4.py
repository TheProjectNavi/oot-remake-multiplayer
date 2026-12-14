"""Tests for hookshot/patches-v4 0032 (fix-v4-restart-runset): HOS_COOP_WINDOW_RECT's reader, host/hos_coop_rect.h.

The local co-op kit gives each v4 game its slot's outer rect (x,y,w,h, physical pixels; local-coop.ps1
Get-KitLocalPlayerShape) as an environment switch, which Longshot's own restart keeps; host/display.c makes the window
there and sets it to the rect after its DPI step. The test takes hos_coop_window_rect out of the patch and compiles it
with a harness (cc, gcc or clang; skipped where there is none). The patch's Rust part (LONGSHOT_KEEP, run_set.rs) has its
own tests in the patch; the kit part is tools/release/tests/kit_v4_keep_test.ps1.

    python tools/hookshot/tests/test_coop_window_rect_v4.py
"""
import os
import shutil
import subprocess
import tempfile
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES_V4 = os.path.join(REPO, "hookshot", "patches-v4")


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES_V4)) if n.startswith("0032-"))
    with open(os.path.join(PATCHES_V4, name), encoding="utf-8") as f:
        return f.read()


def added_file(text, path):
    """The whole of a file the patch adds"""
    part = text[text.index("diff --git a/%s b/%s" % (path, path)):]
    end = part.find("\ndiff --git", 1)
    part = part if end < 0 else part[:end]
    return "\n".join(line[1:] for line in part.split("\n") if line.startswith("+") and not line.startswith("+++")) + "\n"


HARNESS = r"""
#include <stdio.h>
#include "hos_coop_rect.h"
#define CHECK(c) do { if (!(c)) { printf("FAIL %s\n", #c); return 1; } } while (0)
int main(void) {
    int x = 7, y = 7, w = 7, h = 7;
    CHECK(hos_coop_window_rect("960,0,960,1040", &x, &y, &w, &h) && x == 960 && y == 0 && w == 960 && h == 1040);
    CHECK(hos_coop_window_rect(" -1920 , 8 ,1920, 1032 ", &x, &y, &w, &h) && x == -1920 && y == 8 && w == 1920 && h == 1032);
    x = y = w = h = 7;
    CHECK(!hos_coop_window_rect(NULL, &x, &y, &w, &h));
    CHECK(!hos_coop_window_rect("", &x, &y, &w, &h));
    CHECK(!hos_coop_window_rect("960x1040", &x, &y, &w, &h));
    CHECK(!hos_coop_window_rect("0,0,960", &x, &y, &w, &h));
    CHECK(!hos_coop_window_rect("0,0,960,1040,5", &x, &y, &w, &h));
    CHECK(!hos_coop_window_rect("0,0,960,1040x", &x, &y, &w, &h));
    CHECK(!hos_coop_window_rect("0,0,63,1040", &x, &y, &w, &h));
    CHECK(!hos_coop_window_rect("0,0,960,40000", &x, &y, &w, &h));
    CHECK(x == 7 && y == 7 && w == 7 && h == 7);
    printf("ok\n");
    return 0;
}
"""


def compiler():
    for cc in ("cc", "gcc", "clang"):
        if shutil.which(cc):
            return cc
    return None


class CoopWindowRect(unittest.TestCase):
    def test_the_patch_adds_the_reader_and_display_c_uses_it(self):
        text = patch_text()
        header = added_file(text, "host/hos_coop_rect.h")
        self.assertIn("static inline int hos_coop_window_rect(", header)
        self.assertIn('hos_coop_window_rect(getenv("HOS_COOP_WINDOW_RECT")', text)
        self.assertIn("SW(HOS_COOP_WINDOW_RECT,", text)
        for name in ("SW(LONGSHOT_KEEP,", "SW(LONGSHOT_KEEP_BASE,", 'pub const KEEP: &str = "LONGSHOT_KEEP";'):
            self.assertIn(name, text)

    @unittest.skipUnless(compiler(), "no C compiler")
    def test_a_rect_is_four_whole_numbers_and_a_size_in_range(self):
        header = added_file(patch_text(), "host/hos_coop_rect.h")
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "hos_coop_rect.h"), "w", encoding="utf-8") as f:
                f.write(header)
            with open(os.path.join(d, "t.c"), "w", encoding="utf-8") as f:
                f.write(HARNESS)
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            subprocess.run([compiler(), "-std=c11", "-Wall", "-Werror", "-I", d, "-o", exe, os.path.join(d, "t.c")], check=True)
            out = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stdout + out.stderr)


if __name__ == "__main__":
    unittest.main()
