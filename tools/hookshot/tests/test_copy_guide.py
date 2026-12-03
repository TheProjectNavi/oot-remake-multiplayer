"""Tests for hookshot/patches 0063 (nx2/coop_copy_guide.py, row 312): another player's real Player (a native copy)
never shows or clears the viewer's control guide (the bottom 'Throw / Set Down' text flashed while carrying a player).

As test_copy_prompt.py: the new file out of the patch, alone (no Longshot source, no game): the install rules, the
checked words decoded (the calls they name, the mask test), and, where a C compiler is found, both guards' C in a
small harness that runs the game's choice and removal as the words say.

    python tools/hookshot/tests/test_copy_guide.py
"""
import os
import shutil
import subprocess
import sys
import tempfile
import types
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_copy_prompt as t60  # noqa: E402  (its helpers: the patch's new file, a made-up image and lifter)

FILE = "nx2/coop_copy_guide.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(t60.PATCHES)) if n.startswith("0063-"))
    with open(os.path.join(t60.PATCHES, name), encoding="utf-8") as f:
        return name, f.read()


def load():
    name, text = patch_text()
    mod = types.ModuleType("coop_copy_guide")
    exec(compile(t60.new_file(text, FILE), name, "exec"), mod.__dict__)
    return mod


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()
        self.sites = {self.g.MAIN + self.g.CHOICE, self.g.MAIN + self.g.REMOVE}

    def test_goes_in(self):
        lifter = t60.Lifter()
        self.assertEqual(self.g.install(lifter, t60.image_of(self.g), self.g.BUILD_ID), 2)
        self.assertEqual(set(lifter.unless), self.sites)
        for cond, instead in lifter.unless.values():
            self.assertEqual(cond, "c->x[19] >= 0x100000ULL")
            self.assertNotIn("goto", instead)   # the game's own branches only

    def test_other_build_left_out(self):
        lifter = t60.Lifter()
        self.assertEqual(self.g.install(lifter, t60.image_of(self.g), "0" * 40), 0)
        self.assertEqual(lifter.unless, {})

    def test_a_differing_or_unreadable_word_leaves_it_out(self):
        for off, _ in self.g.WORDS:
            img, lifter = t60.image_of(self.g), t60.Lifter()
            img.words[self.g.MAIN + off] ^= 1
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            del img.words[self.g.MAIN + off]
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            self.assertEqual(lifter.unless, {})

    def test_never_over_another_guard_and_never_half(self):
        for pc in self.sites:
            lifter = t60.Lifter()
            lifter.unless[pc] = ("x", "y")
            self.assertEqual(self.g.install(lifter, t60.image_of(self.g), self.g.BUILD_ID), 0)
            self.assertEqual(lifter.unless, {pc: ("x", "y")})


class WordsTest(unittest.TestCase):
    def test_the_calls_and_the_mask_test(self):
        g = load()
        w = dict(g.WORDS)
        for site, to in ((0x4ad94c, 0x4b4bd0), (0x4ae904, 0x4b4bd0), (0x4ae97c, 0x4b4590), (0x4b4be0, 0x4b4d20),
                         (0x4b4d10, 0x4b4d20)):
            self.assertEqual(t60.bl_target(site, w[site]), to, hex(site))
        self.assertEqual(w[g.CHOICE], 0xf9400000 | ((0x68 // 8) << 10) | (8 << 5) | 8)     # ldr x8, [x8, #0x68]
        self.assertEqual(w[g.REMOVE], 0xf9400000 | ((0x98 // 8) << 10) | (8 << 5) | 8)     # ldr x8, [x8, #0x98]
        self.assertEqual((w[0x4ad92c] >> 24, w[0x4ad92c] & 0x1f), (0xb5, 8))               # cbnz x8
        self.assertEqual(0x4ad92c + ((w[0x4ad92c] >> 5) & 0x7ffff) * 4, 0x4ad94c)          # ... to the clear
        self.assertEqual(w[0x4b4e0c], 0x9ac02108)                                          # lsl x8, x8, x0: the type
        self.assertTrue(46 <= g.NO_TYPE < 64)

    def test_coop_hooks_installs_it_after_0060(self):
        _, text = patch_text()
        self.assertIn("     coop_copy_prompt.install(lifter, img, build_id)\n+    import coop_copy_guide", text)
        self.assertIn("+    coop_copy_guide.install(lifter, img, build_id)", text)


# The choice and the removal as the checked words run them, with the two guards in their places.
HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
typedef struct { uint64_t x[32]; } Ctx;
static uint8_t mem[0x400000];
#define A64_PTR(a) (mem + (uint32_t)(a))
static int logged;
void hos_log(const char *fmt, ...) { (void)fmt; logged++; }
static uint64_t listed;
int hos_coop_native_copy(uint64_t table) { return table != 0 && table == listed; }
static uint64_t mask;
static int opened, closed;
static void removal(Ctx *c, unsigned type) {
    const uint64_t player = c->x[19];
    c->x[0] = type;
    c->x[8] = 0x300000;
    if (%(remove_cond)s) { %(remove)s } else { c->x[8] = *(uint64_t *)A64_PTR(c->x[8] + 0x98); }
    if (c->x[8] != 0x1234) printf("bad ");            /* the game's own load, always */
    const uint64_t bit = 1ULL << (c->x[0] & 63);
    if (mask & bit) { mask &= ~bit; if (!mask) closed++; }
    c->x[19] = player;
}
static void choice(Ctx *c, unsigned type) {
    c->x[8] = 0x310000;
    if (%(choice_cond)s) { %(choice)s } else { c->x[8] = *(uint64_t *)A64_PTR(c->x[8] + 0x68); }
    if (c->x[8] || !type) { for (unsigned t = 1; t < 46; t++) removal(c, t); return; }
    if (!(mask & (1ULL << type))) { mask |= 1ULL << type; opened++; }
}
static void put64(uint32_t a, uint64_t v) { *(uint64_t *)A64_PTR(a) = v; }
int main(void) {
    Ctx ours = {{0}}, copy = {{0}}, none = {{0}};
    put64(0x300000 + 0x98, 0x1234);
    put64(0x200000 + 0x18, 0x210000); put64(0x210000 + 0x270, 0x220000);   /* our Link: component, actor, table */
    put64(0x201000 + 0x18, 0x211000); put64(0x211000 + 0x270, 0x221000);   /* the copy */
    ours.x[19] = 0x200000; copy.x[19] = 0x201000; none.x[19] = 0x10;
    for (int i = 0; i < 10; i++) { choice(&ours, 43); choice(&copy, 0); }  /* as shipped: not listed */
    printf("%%d %%d ", opened, closed);
    listed = 0x221000; opened = closed = 0; mask = 0;
    for (int i = 0; i < 10; i++) { choice(&ours, 43); choice(&copy, 0); }
    printf("%%d %%d ", opened, closed);
    for (int i = 0; i < 10; i++) { choice(&copy, 24); choice(&ours, 43); } /* the copy's own guide: never asked for */
    printf("%%d %%d %%llx ", opened, closed, (unsigned long long)mask);
    choice(&ours, 0);                                                      /* our Link's put-down: its own clear */
    printf("%%d %%d %%llx ", opened, closed, (unsigned long long)mask);
    put64(0x310000 + 0x68, 5); choice(&none, 43);                          /* a null component: the game's load */
    printf("%%llx %%d\n", (unsigned long long)mask, logged > 0);
    return 0;
}
"""


def cc():
    return shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


@unittest.skipUnless(cc(), "no C compiler")
class GuardCTest(unittest.TestCase):
    def test_our_guide_stays_up_beside_a_copy(self):
        g = load()
        t = g.texts()
        d = tempfile.mkdtemp(prefix="copy_guide_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % {"choice_cond": t[g.CHOICE][0], "choice": t[g.CHOICE][1],
                                   "remove_cond": t[g.REMOVE][0], "remove": t[g.REMOVE][1]})
            subprocess.run([cc(), "-std=c11", "-Wall", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # as shipped: opened and closed on each of the 10 frames (the flash); listed: opened once, never closed, the
        # copy's own guide never asked for; our put-down clears it; a null component runs the game's own loads
        self.assertEqual(out, ["10", "10", "1", "0", "1", "0", "80000000000", "1", "1", "0", "0", "1"])


if __name__ == "__main__":
    unittest.main()
