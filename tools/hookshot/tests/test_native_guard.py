"""Tests for hookshot/patches 0053 (nx2/coop_native_guard.py): the guard that keeps another player's real Player (a
native copy, row 11) from counting as the player in the game's five Player-component contact and step-switch queries.

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words decoded (each a `ldr x<rt>, [x8, #0x358]`), and, where a C compiler is
found, the guard's C in a small harness: a listed copy's table -> 0, any other table -> the game's word.

    python tools/hookshot/tests/test_native_guard.py
"""
import os
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
FILE = "nx2/coop_native_guard.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0053-"))
    with open(os.path.join(PATCHES, name), encoding="utf-8") as f:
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
    mod = types.ModuleType("coop_native_guard")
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
    words = {}
    for off, want, _, before, _ in g.SITES:
        words[g.MAIN + off] = want
        words[g.MAIN + off - 4] = before
    return Img(words)


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()

    def test_all_five_go_in(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 5)
        self.assertEqual(sorted(lifter.unless), sorted(self.g.MAIN + s[0] for s in self.g.SITES))
        for cond, _ in lifter.unless.values():
            self.assertEqual(cond, "c->x[8] >= 0x100000ULL")

    def test_other_build_left_out(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), "0" * 40), 0)
        self.assertEqual(lifter.unless, {})

    def test_a_differing_word_leaves_that_site_out(self):
        img = image_of(self.g)
        off = self.g.SITES[2][0]
        img.words[self.g.MAIN + off - 4] ^= 1
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 4)
        self.assertNotIn(self.g.MAIN + off, lifter.unless)

    def test_an_unreadable_word_leaves_that_site_out(self):
        img = image_of(self.g)
        del img.words[self.g.MAIN + self.g.SITES[0][0]]
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 4)

    def test_never_over_another_guard(self):
        lifter = Lifter()
        pc = self.g.MAIN + self.g.SITES[0][0]
        lifter.unless[pc] = ("x", "y")
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 4)
        self.assertEqual(lifter.unless[pc], ("x", "y"))


class WordsTest(unittest.TestCase):
    def test_each_load_is_ldr_rt_x8_0x358(self):
        g = load()
        for off, want, rt, before, _ in g.SITES:
            self.assertEqual(want >> 22, 0x3e5, hex(off))           # ldr (64-bit, unsigned offset)
            self.assertEqual((want >> 5) & 31, 8, hex(off))          # base x8: the touching actor's table
            self.assertEqual(((want >> 10) & 0xfff) * 8, 0x358, hex(off))
            self.assertEqual(want & 31, rt, hex(off))
            self.assertEqual(g.load_word(rt), want)
            # the word before: cbz x8 (the table's check) or ldr x8, [x8, #0x270] (the table itself)
            self.assertTrue(before & 0xff00001f == 0xb4000008 or before == 0xf9413908, hex(off))

    def test_coop_hooks_installs_it(self):
        _, text = patch_text()
        self.assertIn("+    import coop_native_guard", text)
        self.assertIn("+    coop_native_guard.install(lifter, img, build_id)", text)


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
static void run(Ctx *c) {
    if (%s) { %s } else { c->x[%d] = 0xdead; }
}
static void put(uint32_t a, uint64_t v) { *(uint64_t *)A64_PTR(a) = v; }
int main(void) {
    Ctx c = {{0}};
    put(0x200000 + 0x358, 0x300000);      /* a table with a Player component */
    c.x[8] = 0x200000;
    run(&c);
    unsigned long long player = c.x[%d];
    listed = 0x200000;                    /* now it is a copy's */
    c.x[8] = 0x200000;                    /* (the load may have written x8) */
    run(&c);
    unsigned long long copy = c.x[%d];
    c.x[8] = 0x10;                        /* a null base: the game's own load */
    run(&c);
    unsigned long long null_base = c.x[%d];
    printf("%%llx %%llx %%llx %%d\n", player, copy, null_base, logged);
    return 0;
}
"""


@unittest.skipUnless(shutil.which("cc") or shutil.which("gcc") or shutil.which("clang"), "no C compiler")
class GuardCTest(unittest.TestCase):
    def test_a_copy_reads_0_the_rest_the_game_word(self):
        g = load()
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        for off, _, rt, _, query in g.SITES:
            cond, instead = g.text(off, rt, query)
            d = tempfile.mkdtemp(prefix="native_guard_")
            try:
                src = os.path.join(d, "t.c")
                exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
                with open(src, "w", encoding="utf-8") as f:
                    f.write(HARNESS % (cond, instead, rt, rt, rt, rt))
                subprocess.run([cc, "-std=c11", "-Wall", "-Werror", "-o", exe, src], check=True)
                out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
            finally:
                shutil.rmtree(d, ignore_errors=True)
            self.assertEqual(out, ["300000", "0", "dead", "1"], hex(off))


if __name__ == "__main__":
    unittest.main()
