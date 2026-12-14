"""Tests for hookshot/patches 0090 (nx2/coop_load_scene_no_map.py) and patches-v4 0051: the guard that sends the game's
SeqExecuteBancBasedResourceMgrRequestLoadCurrentScene (main+0x112b3b0) to its own exit main+0x112b830 when the Banc
module's map [Banc+0x38] is 0 (cleared by DeleteMap, no new map yet), instead of the read of [0+0x150] that closed the
game (rows 860 890).

The test takes the new files out of the patches and runs them alone (no Longshot source, no game): the install rules with
a made-up image and lifter, the checked words decoded (the thunk, the game's cbz to the exit, the two unchecked loads, the
exit), the v4 site's numbers against v3's, and, where a C compiler is found, the guard's C and host/coop_scene_guard.c in
a small harness: no map -> the exit, one count and one log line (at most 8 lines, every skip counted), a map -> on.

    python tools/hookshot/tests/test_load_scene_no_map.py
"""
import os
import re
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
PATCHES_V4 = os.path.join(REPO, "hookshot", "patches-v4")
FILE = "nx2/coop_load_scene_no_map.py"
HOST = "host/coop_scene_guard.c"


def patch_text(folder=PATCHES, prefix="0090-"):
    name = next(n for n in sorted(os.listdir(folder)) if n.startswith(prefix))
    with open(os.path.join(folder, name), encoding="utf-8") as f:
        return name, f.read()


def new_file(text, path):
    part = text[text.index("diff --git a/%s b/%s" % (path, path)):]
    end = part.find("\ndiff --git", 1)
    part = part if end < 0 else part[:end]
    body = part[part.index("\n@@ ") + 1:]
    lines = body.split("\n")[1:]
    return "\n".join(line[1:] for line in lines if line.startswith("+")) + "\n"


def load():
    name, text = patch_text()
    mod = types.ModuleType("coop_load_scene_no_map")
    exec(compile(new_file(text, FILE), name, "exec"), mod.__dict__)
    return mod


class Img:
    def __init__(self, words):
        self.words = dict(words)

    def word(self, pc):
        return self.words[pc]


class Lifter:
    def __init__(self):
        self.unless = {}


def image_of(g):
    return Img({g.MAIN + off: w for off, w in g.WORDS})


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()

    def test_goes_in_before_the_map_load(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 1)
        self.assertEqual(list(lifter.unless), [self.g.MAIN + 0x112b3e0])
        cond, text = lifter.unless[self.g.MAIN + 0x112b3e0]
        self.assertEqual(cond, "recomp_load64(c, c->x[19] + 0x38ULL) == 0")
        self.assertIn("goto L_8114b830;", text)
        self.assertIn("hos_coop_scene_guard_hit();", text)

    def test_another_guard_there_is_kept(self):
        lifter = Lifter()
        lifter.unless[self.g.MAIN + self.g.SITE] = ("0", "/* other */")
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 0)
        self.assertEqual(lifter.unless[self.g.MAIN + self.g.SITE], ("0", "/* other */"))

    def test_other_build_left_out(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), "0" * 40), 0)
        self.assertEqual(lifter.unless, {})

    def test_any_word_differing_leaves_it_out(self):
        for off, w in self.g.WORDS:
            img = image_of(self.g)
            img.words[self.g.MAIN + off] = w ^ 1
            lifter = Lifter()
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            self.assertEqual(lifter.unless, {})

    def test_unreadable_word_leaves_it_out(self):
        img = image_of(self.g)
        del img.words[self.g.MAIN + self.g.SITE]
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0)


def branch26(pc, w):
    imm = w & 0x3FFFFFF
    if imm & 0x2000000:
        imm -= 0x4000000
    return pc + imm * 4


def imm19_target(pc, w):
    imm = (w >> 5) & 0x7FFFF
    if imm & 0x40000:
        imm -= 0x80000
    return pc + imm * 4


def ldr_x(w):
    """(rt, rn, byte offset) of an ldr x, [xn, #imm]; None for another word."""
    if w & 0xFFC00000 != 0xF9400000:
        return None
    return w & 0x1F, (w >> 5) & 0x1F, ((w >> 10) & 0xFFF) * 8


class WordsTest(unittest.TestCase):
    """The checked words say what the docstring says (decoded here, not trusted)."""

    def setUp(self):
        self.g = load()
        self.w = dict(self.g.WORDS)

    def test_thunk_branches_into_the_step(self):
        self.assertEqual(self.w[0x112b3ac] >> 26, 0x05)                    # b
        self.assertEqual(branch26(0x112b3ac, self.w[0x112b3ac]), 0x112b3b0)
        self.assertEqual(ldr_x(self.w[0x112b3a8]), (0, 8, 0))

    def test_game_cbz_on_no_banc_goes_to_the_exit(self):
        cbz = self.w[0x112b3dc]
        self.assertEqual(cbz & 0xFF000000, 0xB4000000)                     # cbz x
        self.assertEqual(cbz & 0x1F, 19)
        self.assertEqual(imm19_target(0x112b3dc, cbz), self.g.EXIT)
        self.assertEqual(ldr_x(self.w[0x112b3d8]), (19, 8, 0))             # x19 = the Banc module

    def test_site_loads_the_map_and_then_reads_0x150_unchecked(self):
        self.assertEqual(ldr_x(self.w[self.g.SITE]), (8, 19, self.g.MAP))
        self.assertEqual(ldr_x(self.w[0x112b3f4]), (0, 8, 0x150))         # rows 860 890: guest 0x150

    def test_exit_restores_and_returns(self):
        self.assertEqual(self.w[self.g.EXIT], 0xA9454FF4)                  # ldp x20, x19, [sp, #0x50]
        self.assertEqual(self.w[0x112b848], 0xD65F0FFF)                    # retab


class HooksTest(unittest.TestCase):
    def test_coop_hooks_installs_it_after_the_save_picture_guard(self):
        _, text = patch_text()
        self.assertIn("     coop_save_picture_guard.install(lifter, img, build_id)\n"
                      "+    import coop_load_scene_no_map", text)
        self.assertIn("+    coop_load_scene_no_map.install(lifter, img, build_id)\n", text)

    def test_host_count_is_exported(self):
        _, text = patch_text()
        src = new_file(text, HOST)
        self.assertIn("void hos_coop_scene_guard_hit(void)", src)
        self.assertIn("HOS_COOP_SCENE_EXPORT int hos_coop_scene_guard_hits(void)", src)


class V4Test(unittest.TestCase):
    """patches-v4 0051's site is v3's guard: the same function, site, exit and words."""

    def setUp(self):
        self.g = load()
        _, self.text = patch_text(PATCHES_V4, "0051-")

    def num(self, key):
        m = re.search(r"^\+%s = (0x[0-9a-f]+)" % key, self.text, re.M)
        return int(m.group(1), 16)

    def test_site_numbers_match_v3(self):
        entry = 0x112b3b0
        self.assertIn('+builds.e0f3ccfa = { fn = "f_%08x" }' % (self.g.MAIN + entry), self.text)
        self.assertEqual(entry + self.num("offset"), self.g.SITE)
        self.assertEqual(entry + self.num("to"), self.g.EXIT)
        self.assertEqual(entry + self.num("signature_offset"), 0x112b3dc)
        self.assertIn('+at = "jump"', self.text)

    def test_signature_and_guards_are_v3_words(self):
        w = dict(self.g.WORDS)
        sig = re.search(r'^\+signature = "([0-9a-f ]+)"', self.text, re.M).group(1).split()
        self.assertEqual(int(sig[0], 16), w[0x112b3dc])
        self.assertEqual(int(sig[1], 16), w[0x112b3e0])
        guards = re.findall(r'offset = (0x[0-9a-f]+), signature = "([0-9a-f]+)"', self.text)
        for off, word in guards:
            self.assertEqual(int(word, 16), w[0x112b3b0 + int(off, 16)], off)

    def test_bridge_handler_and_host_sym_row(self):
        self.assertIn("+int hos_coop_site_load_scene_no_map(Ctx *c) {", self.text)
        self.assertIn("COOP_U64(banc + 0x38)", self.text)
        self.assertIn('+    {"hos_coop_scene_guard_hits", (void *)hos_coop_scene_guard_hits},', self.text)
        self.assertIn('+        EngineCallback { site: "coop.scene.loadNoMap"', self.text)
        self.assertIn("+coop.scene.loadNoMap\tcore", self.text)


HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
typedef struct { uint64_t x[32]; } Ctx;
static uint8_t mem[0x4000];
static uint64_t recomp_load64(Ctx *c, uint64_t a) { uint64_t v; (void)c; memcpy(&v, mem + (uint32_t)a, 8); return v; }
static int logged;
static unsigned long long seen;
void hos_log(const char *fmt, ...);
void hos_coop_scene_guard_hit(void);
int hos_coop_scene_guard_hits(void);
static int run(Ctx *c) {
    if (%s) { %s } else { c->x[8] = recomp_load64(c, c->x[19] + 0x38); }
    return 0;
L_8114b830:;
    return 1;
}
static void put(uint32_t a, uint64_t v) { memcpy(mem + a, &v, 8); }
void hos_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    seen = va_arg(ap, unsigned long long);
    va_end(ap); (void)fmt; logged++;
}
int main(void) {
    Ctx c; memset(&c, 0, sizeof c);
    c.x[19] = 0x1000; put(0x1038, 0);
    int none = run(&c);
    int s1 = logged, h1 = hos_coop_scene_guard_hits();
    c.x[19] = 0x2000; put(0x2038, 0x3000);
    int made = run(&c);
    int s2 = logged;
    for (int i = 0; i < 10; i++) { c.x[19] = 0x1000; run(&c); }
    printf("%%d %%d %%d %%d %%d %%d %%d %%llx %%llx\n", none, s1, h1, made, s2, logged, hos_coop_scene_guard_hits(), seen,
           (unsigned long long)c.x[8]);
    return 0;
}
"""


def compiler():
    for cc in (os.environ.get("CC"), "cc", "gcc", "clang"):
        if cc and shutil.which(cc):
            return shutil.which(cc)
    return None


@unittest.skipUnless(compiler(), "no C compiler")
class GuardCTest(unittest.TestCase):
    def test_no_map_takes_the_exit_and_counts(self):
        g = load()
        lifter = Lifter()
        g.install(lifter, image_of(g), g.BUILD_ID)
        cond, text = lifter.unless[g.MAIN + g.SITE]
        _, patch = patch_text()
        d = tempfile.mkdtemp(prefix="load_scene_no_map_")
        try:
            src = os.path.join(d, "t.c")
            host = os.path.join(d, "coop_scene_guard.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % (cond, text))
            with open(host, "w", encoding="utf-8") as f:
                f.write(new_file(patch, HOST))
            subprocess.run([compiler(), "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-o", exe, src, host], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # no map -> the exit, 1 line, 1 count; a map -> the load, no line; 10 more -> 8 lines in all, 11 counted
        self.assertEqual(out[:7], ["1", "1", "1", "0", "1", "8", "11"])
        self.assertEqual(out[7:], ["1000", "3000"])


if __name__ == "__main__":
    unittest.main()
