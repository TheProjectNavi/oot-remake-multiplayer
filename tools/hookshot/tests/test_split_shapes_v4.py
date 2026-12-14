"""Tests for hookshot/patches-v4 0029 (design-longshot4-p4 G3, from v3 0047): a local co-op window's own shape on Longshot v4.

The patch adds two helpers to host/hos_wide_size.h: hos_aspect_parse (HOS_ASPECT as a shape "960:1080", "1920x2100",
"8/9", or a number; atof read "8:9" as 8) and hos_output_size_valid_split (a split screen game's run output_res: 1:2
to 5:4, at least 320 x 360, at most 7680 x 2160's pixels; the shapes hos_output_size_valid takes stay taken). The test
takes them out of the patch and compiles them with hos_output_size_valid as v4.1.0 has it (host/hos_wide_size.h:17,
Longshot 73526462e; unchanged since v4.0.0 b518d140c). The picture itself (the widescreen mod's wide_clamp_split and Picture::for_screen's split) and
the run output_res's line (settings_now.rs) are tested by the patch's own Rust tests, in the squadala-builder job.

    python tools/hookshot/tests/test_split_shapes_v4.py
"""
import os
import re
import shutil
import subprocess
import tempfile
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES_V4 = os.path.join(REPO, "hookshot", "patches-v4")


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES_V4)) if n.startswith("0029-"))
    with open(os.path.join(PATCHES_V4, name), encoding="utf-8") as f:
        return f.read()


def added_lines(text, path):
    """The lines the patch adds to path"""
    part = text[text.index("diff --git a/%s b/%s" % (path, path)):]
    end = part.find("\ndiff --git", 1)
    part = part if end < 0 else part[:end]
    return "\n".join(line[1:] for line in part.split("\n") if line.startswith("+") and not line.startswith("+++"))


def helpers(text):
    """hos_output_size_valid_split and hos_aspect_parse, as the patch adds them"""
    added = added_lines(text, "host/hos_wide_size.h")
    start = added.index("static inline int hos_output_size_valid_split")
    m = re.search(r"static inline double hos_aspect_parse\(.*?\n}\n", added[start:], re.S)
    return added[start:start + m.end()]


# (v4.1.0's own, host/hos_wide_size.h:17 at Longshot 73526462e, as v4.0.0's)
BASE = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static inline int hos_output_size_valid(uint32_t w, uint32_t h) {
    return w >= 640 && h >= 360 && (uint64_t)w * h <= 7680ULL * 2160 &&
           (uint64_t)w * 4 >= (uint64_t)h * 5 && (uint64_t)w * 9 <= (uint64_t)h * 48;
}
"""

HARNESS = r"""
#include <math.h>
#include <stdio.h>
static int near(double a, double b) { return fabs(a - b) < 0.0001; }
#define CHECK(c) do { if (!(c)) { printf("FAIL %s\n", #c); return 1; } } while (0)
int main(void) {
    CHECK(near(hos_aspect_parse("8:9"), 8.0 / 9.0));
    CHECK(near(hos_aspect_parse("960:1080"), 960.0 / 1080.0));   /* (the kit's: the window's client w:h) */
    CHECK(near(hos_aspect_parse("1920x2100"), 1920.0 / 2100.0));
    CHECK(near(hos_aspect_parse("8/9"), 8.0 / 9.0));
    CHECK(near(hos_aspect_parse("0.8889"), 0.8889));
    CHECK(near(hos_aspect_parse("2.3889"), 2.3889));
    CHECK(hos_aspect_parse("") == 0.0 && hos_aspect_parse(NULL) == 0.0 && hos_aspect_parse("x") == 0.0);
    CHECK(hos_aspect_parse("0:9") == 0.0);
    CHECK(hos_output_size_valid_split(960, 1080));    /* (a half of 1920x1080) */
    CHECK(hos_output_size_valid_split(640, 1280));    /* (1:2) */
    CHECK(hos_output_size_valid_split(320, 360));
    CHECK(!hos_output_size_valid_split(600, 1280));   /* (narrower than 1:2) */
    CHECK(!hos_output_size_valid_split(312, 360));    /* (under 320 wide) */
    CHECK(hos_output_size_valid_split(2560, 1440) && hos_output_size_valid_split(1800, 1440));   /* (still taken) */
    CHECK(!hos_output_size_valid(960, 1080));         /* (the file's and the menu's rule: 5:4 at the narrowest) */
    printf("split_shapes_v4: ok\n");
    return 0;
}
"""


def compiler():   # (as test_pad_numbers.py's)
    for cc in ("cc", "gcc", "clang"):
        found = shutil.which(cc)
        if found:
            return found
    llvm = r"C:\Program Files\LLVM\bin\clang.exe"
    return llvm if os.path.exists(llvm) else None


class SplitShapesV4(unittest.TestCase):
    def test_patch_has_the_split_rules(self):
        text = patch_text()
        self.assertIn('hos_options_run_set("output_res") && getenv("HOS_ASPECT") != NULL', text)
        self.assertIn("(float)hos_aspect_parse(e)", text)
        self.assertIn("pub fn wide_clamp_split", text)
        self.assertIn('host_sys::paths::switch("HOS_ASPECT").is_some()', text)
        self.assertNotIn('getenv("HOS_OUTPUT_RES")', text)   # (GONE on v4: LONGSHOT_SET's output_res)

    def test_harness(self):
        cc = compiler()
        if not cc:
            self.skipTest("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            src = os.path.join(tmp, "t.c")
            with open(src, "w", encoding="utf-8") as f:
                f.write(BASE + helpers(patch_text()) + HARNESS)
            exe = os.path.join(tmp, "t.exe" if os.name == "nt" else "t")
            r = subprocess.run([cc, "-std=c11", "-Wall", "-Werror", src, "-o", exe, "-lm"] if os.name != "nt"
                               else [cc, "-std=c11", "-Wall", "-Werror", "-D_CRT_SECURE_NO_WARNINGS", src, "-o", exe],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            r = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn("split_shapes_v4: ok", r.stdout)


if __name__ == "__main__":
    unittest.main()
