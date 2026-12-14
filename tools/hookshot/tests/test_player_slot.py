"""Tests for hookshot/patches 0080 (nx2/coop_player_slot.py, row 521: with two players the map jittered): only our Link
writes the game's PlayerStatus.CurrentDir and the place and facing the game keeps in its system 12 (which it writes into
PlayerStatus.SavePos); for another player's Player (named Coop..., or a listed copy or seat Link, patch 0078's test) the
member hash of the setter call at main+0x608288 is 0, which the setter writes nothing for, and the load at main+0x6082c4
gives 0, so the block main+0x6082cc-0x608358 is passed over.

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words decoded (CurrentDir's movk before the struct setter, the block's one way in
and its way out), and, where a C compiler is found, both guards' C in a small harness: our Link -> the hash and the
load as shipped, a Coop... actor / a listed copy / a listed seat -> 0.

    python tools/hookshot/tests/test_player_slot.py
"""
import os
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
FILE = "nx2/coop_player_slot.py"


def patch_text(prefix="0080-"):
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith(prefix))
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


def load(prefix="0080-", path=FILE, name="coop_player_slot"):
    pname, text = patch_text(prefix)
    mod = types.ModuleType(name)
    exec(compile(new_file(text, path), pname, "exec"), mod.__dict__)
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

    def sites(self):
        return [self.g.MAIN + self.g.DIR_SITE, self.g.MAIN + self.g.SLOT_SITE]

    def test_both_go_in(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 2)
        self.assertEqual(sorted(lifter.unless), self.sites())
        cond, instead = lifter.unless[self.g.MAIN + self.g.DIR_SITE]
        self.assertEqual(cond, "c->x[21] >= 0x100000ULL")
        self.assertIn("c->x[3] = 0;", instead)
        self.assertIn("0xadf50000u", instead)       # else: the movk as shipped
        cond, instead = lifter.unless[self.g.MAIN + self.g.SLOT_SITE]
        self.assertEqual(cond, "c->x[21] >= 0x100000ULL")
        self.assertIn("c->x[8] = 0;", instead)
        self.assertIn("c->x[8] = *(uint64_t *)A64_PTR(c->x[24] + 0x1f0);", instead)   # else: the load as shipped
        for _, instead in lifter.unless.values():
            self.assertNotIn("goto", instead)       # (the next word runs; no label is needed)

    def test_same_build_and_test_as_0078(self):
        pos = load("0078-", "nx2/coop_player_pos.py", "coop_player_pos")
        self.assertEqual(self.g.BUILD_ID, pos.BUILD_ID)
        self.assertEqual(self.g.MAIN, pos.MAIN)
        self.assertEqual(self.g.NULL_BELOW, pos.NULL_BELOW)
        test = self.g.other_test()
        _, pos_c = pos.text()
        for part in ("A64_PTR(c->x[21] + 0x260)", "A64_PTR(c->x[21] + 0x270)", "coop_s[3] == 'p'",
                     "hos_coop_native_copy(coop_t) || hos_coop_seat_link(coop_t)"):
            self.assertIn(part, test)
            self.assertIn(part, pos_c)
        # 0078's site is not one of ours (both can go in together)
        self.assertNotIn(pos.SITE, (self.g.DIR_SITE, self.g.SLOT_SITE))

    def test_other_build_left_out(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), "0" * 40), 0)
        self.assertEqual(self.g.install(lifter, image_of(self.g), None), 0)
        self.assertEqual(lifter.unless, {})

    def test_a_differing_or_unreadable_word_leaves_both_out(self):
        for off, _ in self.g.WORDS:
            img = image_of(self.g)
            img.words[self.g.MAIN + off] ^= 1
            lifter = Lifter()
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            self.assertEqual(lifter.unless, {})
            del img.words[self.g.MAIN + off]
            self.assertEqual(self.g.install(Lifter(), img, self.g.BUILD_ID), 0, hex(off))

    def test_never_over_another_guard(self):
        for pc in self.sites():
            lifter = Lifter()
            lifter.unless[pc] = ("x", "y")
            self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 0)
            self.assertEqual(lifter.unless, {pc: ("x", "y")})


class WordsTest(unittest.TestCase):
    def setUp(self):
        self.g = load()
        self.w = dict(self.g.WORDS)

    def test_the_dir_site_is_the_movk_of_currentdir_hash(self):
        g, w = self.g, self.w
        # movz w3, #0x650 then movk w3, #0xadf5, lsl #16: w3 = 0xadf50650 (Murmur3 "CurrentDir")
        self.assertEqual(w[0x60826c], 0x52800000 | (0x0650 << 5) | 3)
        self.assertEqual(w[g.DIR_SITE], 0x72a00000 | (0xadf5 << 5) | 3)
        self.assertEqual(g.DIR_HASH, 0xadf50650)
        self.assertEqual(w[0x608278], 0xaa1403e0)                                    # mov x0, x20 (GameData)
        self.assertEqual(w[0x608274], 0x91000000 | (8 << 10) | (31 << 5) | 2)       # add x2, sp, #8 (the struct)

    def test_the_dir_bl_is_the_same_struct_setter_as_0078s(self):
        w = self.w
        self.assertEqual(w[0x608288] >> 26, 0x25)                                   # bl
        self.assertEqual(branch_target(0x608288, w[0x608288]), 0x608850)
        self.assertEqual(branch_target(0x608224, w[0x608224]), 0x608850)           # 0078's CurrentPos call
        self.assertEqual(self.g.DIR_SITE + 12, 0x608288)                            # (two stores between, no x3 use)
        self.assertEqual(w[0x608280] & 0xffc00000, 0x2d000000)                      # stp s0, s1 (not x0-x3)
        self.assertEqual(w[0x608284] & 0xffc00000, 0xbd000000)                      # str s2

    def test_hash_0_reaches_only_returns(self):
        w = self.w
        self.assertEqual(w[0x608870] & 0xff00001f, 0x34000003)
        self.assertEqual(cbz_target(0x608870, w[0x608870]), 0x6089c8)
        self.assertEqual(branch_target(0x6089dc, w[0x6089dc]), 0x37527d0)
        self.assertEqual(cbz_target(0x37527dc, w[0x37527dc]), 0x3752858)
        self.assertEqual(cbz_target(0x3752a7c, w[0x3752a7c]), 0x3752af8)

    def test_the_slot_site_is_the_one_way_into_the_block(self):
        g, w = self.g, self.w
        # ldr x8, [x24, #0x1f0]
        self.assertEqual(w[g.SLOT_SITE], 0xf9400000 | ((0x1f0 // 8) << 10) | (24 << 5) | 8)
        # cbz x8 right after it goes past the block's last word (str w8, [x19, #0x30] at main+0x608358)
        self.assertEqual(w[0x6082c8] & 0xff00001f, 0xb4000008)
        self.assertEqual(cbz_target(0x6082c8, w[0x6082c8]), 0x60835c)
        self.assertEqual(w[0x608358], 0xb9003268)
        # the way to it: b.eq main+0x6082c4, then tbnz past the block, then the site (fall-through)
        self.assertEqual(w[0x6082b8] & 0xff00001f, 0x54000000)                      # b.eq
        self.assertEqual(cbz_target(0x6082b8, w[0x6082b8]), g.SLOT_SITE)
        self.assertEqual(w[0x6082c0] & 0x7f000000, 0x37000000)                      # tbnz
        self.assertEqual(branch_target(0x6082c0, w[0x6082c0] >> 5, 14), 0x60835c)
        # the type's first-use path (main+0x6086dc) goes back into the block, after the site
        self.assertEqual(branch_target(0x608724, w[0x608724]), 0x6082f4)
        self.assertGreater(0x6082f4, g.SLOT_SITE)

    def test_the_actor_is_x21_from_the_start(self):
        w = self.w
        self.assertEqual(w[0x6080e8], 0xf9400000 | ((0x18 // 8) << 10) | (0 << 5) | 21)   # ldr x21, [x0, #0x18]
        self.assertEqual(w[0x6080f4], 0xf9400000 | ((0x270 // 8) << 10) | (21 << 5) | 8)  # ldr x8, [x21, #0x270]


class HooksTest(unittest.TestCase):
    def test_coop_hooks_installs_it_after_0078(self):
        _, text = patch_text()
        self.assertIn("     coop_player_pos.install(lifter, img, build_id)\n+    import coop_player_slot", text)
        self.assertIn("+    coop_player_slot.install(lifter, img, build_id)", text)

    def test_only_nx2_files(self):
        _, text = patch_text()
        files = [line.split(" b/")[-1] for line in text.splitlines() if line.startswith("diff --git ")]
        self.assertEqual(files, ["nx2/coop_hooks.py", "nx2/coop_player_slot.py"])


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
static uint32_t run_dir(Ctx *c) {
    c->x[3] = 0x0650;   /* the movz before */
    if (%s) { %s } else { c->x[3] = (uint64_t)(((uint32_t)c->x[3] & 0xffffu) | 0xadf50000u); }
    return (uint32_t)c->x[3];
}
static uint64_t run_slot(Ctx *c) {
    c->x[8] = 0x5a5a;   /* whatever was in x8 */
    if (%s) { %s } else { c->x[8] = *(uint64_t *)A64_PTR(c->x[24] + 0x1f0); }
    return c->x[8];
}
static void put64(uint32_t a, uint64_t v) { memcpy(A64_PTR(a), &v, 8); }
int main(void) {
    Ctx c = {{0}};
    uint32_t d[7]; uint64_t s[7];
    strcpy((char *)A64_PTR(0x230000), "Player_Child");
    strcpy((char *)A64_PTR(0x231001), "CoopNative_Adult_Pvp");   /* (not 8-aligned) */
    strcpy((char *)A64_PTR(0x232000), "Coo");
    put64(0x240000 + 0x1f0, 0x250000);    /* the game's system list */
    c.x[24] = 0x240000;
    put64(0x210000 + 0x260, 0x230000);    /* our Link's name */
    put64(0x210000 + 0x270, 0x220000);    /* its component table */
    c.x[21] = 0x210000;
    d[0] = run_dir(&c); s[0] = run_slot(&c);
    listed = 0x220000;                    /* a listed copy named Player_ (as the list says) */
    d[1] = run_dir(&c); s[1] = run_slot(&c);
    listed = 0;
    seat = 0x220000;                      /* a seat's Link */
    d[2] = run_dir(&c); s[2] = run_slot(&c);
    seat = 0;
    put64(0x210000 + 0x260, 0x231001);    /* a pack's real Player, in no list yet */
    d[3] = run_dir(&c); s[3] = run_slot(&c);
    put64(0x210000 + 0x260, 0x232000);    /* a shorter name */
    d[4] = run_dir(&c); s[4] = run_slot(&c);
    put64(0x210000 + 0x260, 0);           /* no name: the list only */
    d[5] = run_dir(&c); s[5] = run_slot(&c);
    c.x[21] = 0x10;                       /* a null actor: as shipped */
    d[6] = run_dir(&c); s[6] = run_slot(&c);
    for (int i = 0; i < 7; i++) printf("%%x/%%llx ", d[i], (unsigned long long)s[i]);
    printf("%%d\n", logged);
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
    def test_only_our_link_writes(self):
        g = load()
        cc = find_cc()
        dcond, dinstead = g.dir_text()
        scond, sinstead = g.slot_text()
        d = tempfile.mkdtemp(prefix="player_slot_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % (dcond, dinstead, scond, sinstead))
            subprocess.run([cc, "-std=c11", "-Wall", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # ours: the hash and the list; listed copy, seat, Coop... name: 0 and 0; "Coo", no name, null actor: as shipped;
        # each site logged 3 times here (at most 4)
        shipped, skipped = "adf50650/250000", "0/0"
        self.assertEqual(out, [shipped, skipped, skipped, skipped, shipped, shipped, shipped, "6"])


if __name__ == "__main__":
    unittest.main()
