"""Tests for hookshot/patches 0078 (nx2/coop_player_pos.py, row 509 "Cannot exit right now." loop): only our Link writes
the game's PlayerStatus.CurrentPos; for another player's Player (named Coop..., or a listed copy or seat Link) the
member hash of the setter call at main+0x608224 is 0, which the setter writes nothing for.

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words decoded (the site is the movk of the hash, the bl is the struct setter
with the actor's place in x1, the setter's and its tail call's `cbz w3` go to their returns), the host side's new
export lookup, and, where a C compiler is found, the guard's C in a small harness: our Link -> w3 = 0xbf031fb5, a
Coop... actor / a listed copy / a listed seat -> w3 = 0.

    python tools/hookshot/tests/test_player_pos.py
"""
import os
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
FILE = "nx2/coop_player_pos.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0078-"))
    with open(os.path.join(PATCHES, name), encoding="utf-8") as f:
        return name, f.read()


def file_part(text, path):
    part = text[text.index("diff --git a/%s b/%s" % (path, path)):]
    end = part.find("\ndiff --git", 1)
    return part if end < 0 else part[:end]


def new_file(text, path):
    body = file_part(text, path)
    body = body[body.index("\n@@ ") + 1:]
    lines = body.split("\n")[1:]
    return "\n".join(line[1:] for line in lines if line.startswith("+")) + "\n"


def added_lines(text, path):
    return "\n".join(line[1:] for line in file_part(text, path).split("\n")
                     if line.startswith("+") and not line.startswith("+++"))


def load():
    name, text = patch_text()
    mod = types.ModuleType("coop_player_pos")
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


def branch_target(pc, w, bits=26):
    imm = w & ((1 << bits) - 1)
    if imm & (1 << (bits - 1)):
        imm -= 1 << bits
    return pc + imm * 4


def cbz_target(pc, w):
    return branch_target(pc, w >> 5, 19)


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()

    def test_goes_in(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 1)
        self.assertEqual(list(lifter.unless), [self.g.MAIN + self.g.SITE])
        cond, instead = lifter.unless[self.g.MAIN + self.g.SITE]
        self.assertEqual(cond, "c->x[21] >= 0x100000ULL")
        self.assertIn("c->x[3] = 0;", instead)
        self.assertIn("0xbf030000u", instead)       # else: the movk as shipped
        self.assertNotIn("goto", instead)           # (the bl after it runs; no label is needed)

    def test_other_build_left_out(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), "0" * 40), 0)
        self.assertEqual(self.g.install(lifter, image_of(self.g), None), 0)
        self.assertEqual(lifter.unless, {})

    def test_a_differing_or_unreadable_word_leaves_it_out(self):
        for off, _ in self.g.WORDS:
            img = image_of(self.g)
            img.words[self.g.MAIN + off] ^= 1
            lifter = Lifter()
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            self.assertEqual(lifter.unless, {})
            del img.words[self.g.MAIN + off]
            self.assertEqual(self.g.install(Lifter(), img, self.g.BUILD_ID), 0, hex(off))

    def test_never_over_another_guard(self):
        lifter = Lifter()
        pc = self.g.MAIN + self.g.SITE
        lifter.unless[pc] = ("x", "y")
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 0)
        self.assertEqual(lifter.unless[pc], ("x", "y"))


class WordsTest(unittest.TestCase):
    def setUp(self):
        self.g = load()
        self.w = dict(self.g.WORDS)

    def test_the_site_is_the_movk_of_currentpos_hash(self):
        g, w = self.g, self.w
        # movz w3, #0x1fb5 then movk w3, #0xbf03, lsl #16: w3 = 0xbf031fb5 (Murmur3 "CurrentPos")
        self.assertEqual(w[0x608210], 0x52800000 | (0x1fb5 << 5) | 3)
        self.assertEqual(w[g.SITE], 0x72a00000 | (0xbf03 << 5) | 3)
        self.assertEqual(g.HASH, 0xbf031fb5)
        self.assertEqual(g.SITE + 4, 0x608224)

    def test_the_bl_is_the_struct_setter_with_the_actors_place(self):
        w = self.w
        self.assertEqual(w[0x608224] >> 26, 0x25)                                   # bl
        self.assertEqual(branch_target(0x608224, w[0x608224]), 0x608850)           # the setter
        self.assertEqual(w[0x608214], 0x91000000 | ((0x31c) << 10) | (21 << 5) | 1)  # add x1, x21, #0x31c
        self.assertEqual(w[0x6080e8], 0xf9400000 | ((0x18 // 8) << 10) | (0 << 5) | 21)  # ldr x21, [x0, #0x18]
        self.assertEqual(w[0x6080f4], 0xf9400000 | ((0x270 // 8) << 10) | (21 << 5) | 8)  # ldr x8, [x21, #0x270]
        self.assertEqual(w[0x6080f8] & 0xff00001f, 0xb4000008)                      # cbz x8 (no table: out)

    def test_hash_0_reaches_only_returns(self):
        w = self.w
        # the setter: cbz w3 -> main+0x6089c8 (add x0, x0, #0x428), then b main+0x37527d0 (the tail call)
        self.assertEqual(w[0x608870] & 0xff00001f, 0x34000003)
        self.assertEqual(cbz_target(0x608870, w[0x608870]), 0x6089c8)
        self.assertEqual(w[0x6089dc] >> 26, 0x05)
        self.assertEqual(branch_target(0x6089dc, w[0x6089dc]), 0x37527d0)
        # both callees' cbz w3 go to their `mov w0, w8; ret` (w8 = 0 just before)
        self.assertEqual(w[0x37527dc] & 0xff00001f, 0x34000003)
        self.assertEqual(cbz_target(0x37527dc, w[0x37527dc]), 0x3752858)
        self.assertEqual(w[0x3752a7c] & 0xff00001f, 0x34000003)
        self.assertEqual(cbz_target(0x3752a7c, w[0x3752a7c]), 0x3752af8)

    def test_nothing_after_the_bl_reads_its_registers(self):
        self.assertEqual(self.w[0x608228], 0xf9400e68)   # ldr x8, [x19, #0x18]


class HooksTest(unittest.TestCase):
    def test_coop_hooks_installs_it_after_0063(self):
        _, text = patch_text()
        self.assertIn("     coop_copy_guide.install(lifter, img, build_id)\n+    import coop_player_pos", text)
        self.assertIn("+    coop_player_pos.install(lifter, img, build_id)", text)

    def test_host_looks_up_the_seat_export(self):
        _, text = patch_text()
        host = added_lines(text, "host/coop_native_guard.c")
        self.assertIn('#include "hos_coop_seat_links.h"', host)
        self.assertIn('GetProcAddress(m, "hos_coop_seat_links")', host)
        self.assertIn('dlsym(m, "hos_coop_seat_links")', host)
        self.assertIn("int hos_coop_seat_link(uint64_t table) {", host)
        self.assertIn("HOS_COOP_SEAT_SLOTS", host)
        header = new_file(text, "host/hos_coop_seat_links.h")
        self.assertIn("#define HOS_COOP_SEAT_SLOTS 4", header)


HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[32]; } Ctx;
static uint8_t mem[0x400000];
#define A64_PTR(a) (mem + (uint32_t)(a))
static int logged;
void hos_log(const char *fmt, ...) { (void)fmt; logged++; }
static uint64_t listed, seat;
int hos_coop_native_copy(uint64_t table) { return table != 0 && table == listed; }
int hos_coop_seat_link(uint64_t table) { return table != 0 && table == seat; }
static uint32_t run(Ctx *c) {
    c->x[3] = 0x1fb5;   /* the movz before */
    if (%s) { %s } else { c->x[3] = (uint64_t)(((uint32_t)c->x[3] & 0xffffu) | 0xbf030000u); }
    return (uint32_t)c->x[3];
}
static void put64(uint32_t a, uint64_t v) { memcpy(A64_PTR(a), &v, 8); }
int main(void) {
    Ctx c = {{0}};
    strcpy((char *)A64_PTR(0x230000), "Player_Child");
    strcpy((char *)A64_PTR(0x231001), "CoopNative_Adult_Pvp");   /* (not 8-aligned) */
    strcpy((char *)A64_PTR(0x232000), "Coo");
    put64(0x210000 + 0x260, 0x230000);    /* our Link's name */
    put64(0x210000 + 0x270, 0x220000);    /* its component table */
    c.x[21] = 0x210000;
    uint32_t ours = run(&c);
    listed = 0x220000;                    /* a listed copy named Player_ (as the list says) */
    uint32_t copy = run(&c);
    listed = 0;
    seat = 0x220000;                      /* a seat's Link */
    uint32_t seat_w3 = run(&c);
    seat = 0;
    put64(0x210000 + 0x260, 0x231001);    /* a pack's real Player, in no list yet */
    uint32_t named = run(&c);
    put64(0x210000 + 0x260, 0x232000);    /* a shorter name */
    uint32_t short_name = run(&c);
    put64(0x210000 + 0x260, 0);           /* no name: the list only */
    uint32_t no_name = run(&c);
    c.x[21] = 0x10;                       /* a null actor: the game's own movk */
    uint32_t null_actor = run(&c);
    printf("%%x %%x %%x %%x %%x %%x %%x %%d\n", ours, copy, seat_w3, named, short_name, no_name, null_actor, logged);
    return 0;
}
"""


def find_cc():
    for name in ("cc", "gcc", "clang"):
        p = shutil.which(name)
        if p:
            return p
    return None


@unittest.skipUnless(find_cc(), "no C compiler")
class GuardCTest(unittest.TestCase):
    def test_only_our_link_keeps_the_hash(self):
        g = load()
        cc = find_cc()
        cond, instead = g.text()
        d = tempfile.mkdtemp(prefix="player_pos_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % (cond, instead))
            subprocess.run([cc, "-std=c11", "-Wall", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # ours: the hash; listed copy, seat, Coop... name: 0; "Coo": the hash; no name: the hash; null actor: the hash;
        # logged at most 4 times (3 skips here)
        self.assertEqual(out, ["bf031fb5", "0", "0", "0", "bf031fb5", "bf031fb5", "bf031fb5", "3"])


if __name__ == "__main__":
    unittest.main()
