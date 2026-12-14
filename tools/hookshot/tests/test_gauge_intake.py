"""Tests for hookshot/patches 0074 (nx2/coop_gauge_lift.py, row 496, reports/design-fix-496.md G1): the HUD's heart gauge
hands Link's Life and MaxLife, just read, to the module (world event 17) at three sites, so an enemy form's pair can go
in instead.

As test_copy_guide.py: the new file out of the patch, alone (no Longshot source, no game): the install rules (all
three or none), the checked words decoded (the registers and stack slots the hook text uses), and, where a C compiler
is found, both hook texts in a small harness.

    python tools/hookshot/tests/test_gauge_intake.py
"""
import os
import shutil
import subprocess
import sys
import tempfile
import types
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_copy_prompt as t60  # noqa: E402  (its helpers: the patch's new file, a made-up image)

FILE = "nx2/coop_gauge_lift.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(t60.PATCHES)) if n.startswith("0074-"))
    with open(os.path.join(t60.PATCHES, name), encoding="utf-8") as f:
        return name, f.read()


def load():
    name, text = patch_text()
    mod = types.ModuleType("coop_gauge_lift")
    exec(compile(t60.new_file(text, FILE), name, "exec"), mod.__dict__)
    return mod


class Lifter:
    def __init__(self):
        self.after = {}


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()
        self.sites = {self.g.MAIN + s for s, _ in self.g.HOOKS}

    def test_all_three_go_in(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, t60.image_of(self.g), self.g.BUILD_ID), 3)
        self.assertEqual(set(lifter.after), self.sites)
        for site, text in lifter.after.items():
            # site 1 (the update) sends 17 (it alone turns the module's form gauge on); the refresh sites send 18
            want = 17 if site == self.g.MAIN + self.g.UPDATE else 18
            self.assertIn("hos_coop_world_event(%du," % want, text)
            self.assertNotIn("goto", text)

    def test_other_build_left_out(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, t60.image_of(self.g), "0" * 40), 0)
        self.assertEqual(lifter.after, {})

    def test_a_differing_or_unreadable_word_leaves_all_three_out(self):
        for off, _ in self.g.WORDS:
            img, lifter = t60.image_of(self.g), Lifter()
            img.words[self.g.MAIN + off] ^= 1
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            del img.words[self.g.MAIN + off]
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            self.assertEqual(lifter.after, {})

    def test_added_to_another_hook_at_the_same_site(self):
        pc = self.g.MAIN + self.g.UPDATE
        lifter = Lifter()
        lifter.after[pc] = "prior();"
        self.assertEqual(self.g.install(lifter, t60.image_of(self.g), self.g.BUILD_ID), 3)
        self.assertTrue(lifter.after[pc].startswith("prior();\n"))


def ldr_imm(size_bits, rt, rn, off):
    """ldr/str (unsigned offset) words for checking: 32-bit int load = 0xb9400000, store = 0xb9000000."""
    return size_bits | ((off // 4) << 10) | (rn << 5) | rt


class WordsTest(unittest.TestCase):
    def test_the_registers_and_slots_the_texts_use(self):
        g = load()
        w = dict(g.WORDS)
        # update: the gauge compares w8 with its life (+0x754) and w9 with its old max, and stores w8 / w9 there
        self.assertEqual(w[0x17dfe4], ldr_imm(0xb9400000, 11, 19, 0x754))
        self.assertEqual(w[0x17dfe8], 0x6b08017f)                          # cmp w11, w8
        self.assertEqual(w[0x17dff0], 0x6b0902df)                          # cmp w22, w9
        self.assertEqual(w[0x17e37c], ldr_imm(0xb9000000, 8, 19, 0x754))   # str w8, [x19, #0x754]
        self.assertEqual(w[0x17e380], ldr_imm(0xb9000000, 9, 19, 0x75c))   # str w9, [x19, #0x75c]
        self.assertEqual(w[g.UPDATE], 0x794f026a)                          # ldrh w10, [x19, #0x780]: no w8/w9
        # the hashes: Life 0x31ab5580, MaxLife 0xfbe01da1 (movz + movk)
        for lo, hi, want in ((0x17de68, 0x17de70, 0x31ab5580), (0x17df48, 0x17df4c, 0xfbe01da1),
                             (0x33bc124, 0x33bc12c, 0x31ab5580), (0x33bc150, 0x33bc158, 0xfbe01da1),
                             (0x33bc18c, 0x33bc194, 0xfbe01da1)):
            self.assertEqual(((w[hi] >> 5) & 0xffff) << 16 | ((w[lo] >> 5) & 0xffff), want, hex(lo))
        # refresh: the reads' result slots, [x29+28] (Life) and [x29+24] (MaxLife)
        self.assertEqual(w[0x33bc128], 0x91000000 | (28 << 10) | (29 << 5) | 1)   # add x1, x29, #28
        self.assertEqual(w[0x33bc154], 0x91000000 | (24 << 10) | (29 << 5) | 1)   # add x1, x29, #24
        self.assertEqual(w[0x33bc190], 0x91000000 | (24 << 10) | (29 << 5) | 1)
        self.assertEqual(w[0x33bc1ac], ldr_imm(0xb9400000, 8, 29, 24))            # ldr w8, [x29, #0x18]
        self.assertEqual(w[0x33bc1d8], ldr_imm(0xb9400000, 10, 29, 28))           # ldr w10, [x29, #0x1c]
        for site, to in ((0x33bc144, 0x837070), (0x33bc15c, 0x837070), (0x33bc198, 0x163d20)):
            self.assertEqual(t60.bl_target(site, w[site]), to, hex(site))
        # the hook in the refresh comes after both `tbz w0, #0` (reads that failed skip it; w0 kept)
        for tbz in (0x33bc148, 0x33bc160):
            self.assertEqual(w[tbz] & 0xff00001f, 0x36000000)
            self.assertEqual(tbz + ((w[tbz] >> 5) & 0x3fff) * 4, 0x33bc1c4)
        self.assertTrue(0x33bc160 < g.REFRESH < 0x33bc1c4)
        self.assertTrue(0x33bc198 < g.REFILL < 0x33bc1ac)

    def test_coop_hooks_installs_it_after_0063(self):
        _, text = patch_text()
        self.assertIn("     coop_copy_guide.install(lifter, img, build_id)\n+    import coop_gauge_lift", text)
        self.assertIn("+    coop_gauge_lift.install(lifter, img, build_id)", text)


HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
typedef struct { uint64_t x[32]; } Ctx;
static uint8_t mem[0x1000], marked[0x1000];
/* only what the lifted C's a64.h gives a hook (nx2/rtgen.py: A64_PTR, A64_MARK); a64.h has no rd32/wr32 (patch 0074's
   first text called them: the game's link failed, 2 undefined symbols) */
#define A64_PTR(a) (mem + (uint32_t)(a))
#define A64_MARK(a, n) (marked[(uint32_t)(a)] = (uint8_t)(n))
static uint32_t get32(uint64_t a) { return *(uint32_t *)(mem + (uint32_t)a); }
static void put32(uint64_t a, uint32_t v) { *(uint32_t *)(mem + (uint32_t)a) = v; }
static int form = 0, calls = 0, last = 0;
void hos_coop_world_event(uint32_t event, uint64_t a, uint64_t b) {
    calls++;
    last = (int)event;
    if ((event != 17u && event != 18u) || !form) return;
    *(int32_t *)(uintptr_t)a = 9;
    *(int32_t *)(uintptr_t)b = 9;
}
static void update(Ctx *c) { %(update)s }
static void refresh(Ctx *c) { %(refresh)s }
int main(void) {
    Ctx c = {{0}};
    c.x[8] = 12; c.x[9] = 16; c.x[10] = 0x1234;
    update(&c);
    if (c.x[8] != 12 || c.x[9] != 16 || c.x[10] != 0x1234) { printf("link changed\n"); return 1; }
    form = 1;
    update(&c);
    if (c.x[8] != 9 || c.x[9] != 9 || c.x[10] != 0x1234 || last != 17) { printf("form not in regs\n"); return 1; }
    c.x[29] = 0x100; c.x[0] = 1;
    put32(0x100 + 28, 12); put32(0x100 + 24, 16); put32(0x100 + 20, 77); put32(0x100 + 32, 88);
    refresh(&c);
    if (get32(0x100 + 28) != 9 || get32(0x100 + 24) != 9 || last != 18) { printf("form not on stack\n"); return 1; }
    if (marked[0x100 + 28] != 4 || marked[0x100 + 24] != 4) { printf("stores not marked\n"); return 1; }
    if (get32(0x100 + 20) != 77 || get32(0x100 + 32) != 88 || c.x[0] != 1) { printf("neighbours changed\n"); return 1; }
    printf("ok %%d\n", calls);
    return 0;
}
"""


class HookCTest(unittest.TestCase):
    def test_the_texts_hand_in_and_take_back_the_pair(self):
        cc = shutil.which("gcc") or shutil.which("cc") or shutil.which("clang")
        if not cc:
            self.skipTest("no C compiler")
        g = load()
        src = HARNESS % {"update": g.IN_REGS, "refresh": g.ON_STACK}
        with tempfile.TemporaryDirectory() as d:
            c_file, exe = os.path.join(d, "h.c"), os.path.join(d, "h.exe")
            with open(c_file, "w") as f:
                f.write(src)
            r = subprocess.run([cc, "-std=c11", "-Wall", "-Werror", "-o", exe, c_file], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            out = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stdout)
            self.assertEqual(out.stdout.strip(), "ok 3")


if __name__ == "__main__":
    unittest.main()
