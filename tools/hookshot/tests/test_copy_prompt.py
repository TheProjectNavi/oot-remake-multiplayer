"""Tests for hookshot/patches 0060 (nx2/coop_copy_prompt.py, row 362): another player's real Player (a native copy)
never sets or clears the viewer's action-button prompt; its Player step skips from main+0x2e73d84 to main+0x2e73d9c.

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words decoded (the skipped block's two calls are the set and the clear, and
every branch in it stays between the site and the skip or goes to the set), and, where a C compiler is found, the
guard's C in a small harness: a listed copy -> the skip label, our Link -> the game's load of +0x1c2c.

    python tools/hookshot/tests/test_copy_prompt.py
"""
import os
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
FILE = "nx2/coop_copy_prompt.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0060-"))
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
    mod = types.ModuleType("coop_copy_prompt")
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


def bl_target(pc, w):
    imm = w & 0x3ffffff
    if imm & 0x2000000:
        imm -= 0x4000000
    return pc + imm * 4


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()

    def test_goes_in(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 1)
        self.assertEqual(list(lifter.unless), [self.g.MAIN + self.g.SITE])
        cond, instead = lifter.unless[self.g.MAIN + self.g.SITE]
        self.assertEqual(cond, "c->x[19] >= 0x100000ULL")
        self.assertIn("goto L_%08x;" % (self.g.MAIN + self.g.SKIP), instead)

    def test_other_build_left_out(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), "0" * 40), 0)
        self.assertEqual(lifter.unless, {})

    def test_a_differing_or_unreadable_word_leaves_it_out(self):
        for off, _ in self.g.WORDS:
            img = image_of(self.g)
            img.words[self.g.MAIN + off] ^= 1
            self.assertEqual(self.g.install(Lifter(), img, self.g.BUILD_ID), 0, hex(off))
            del img.words[self.g.MAIN + off]
            self.assertEqual(self.g.install(Lifter(), img, self.g.BUILD_ID), 0, hex(off))

    def test_never_over_another_guard(self):
        lifter = Lifter()
        pc = self.g.MAIN + self.g.SITE
        lifter.unless[pc] = ("x", "y")
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 0)
        self.assertEqual(lifter.unless[pc], ("x", "y"))


class WordsTest(unittest.TestCase):
    def test_the_block_is_the_set_and_the_clear(self):
        g = load()
        w = dict(g.WORDS)
        self.assertEqual(w[g.SITE], 0xb9400000 | ((0x1c2c // 4) << 10) | (19 << 5) | 9)   # ldr w9, [x19, #0x1c2c]
        self.assertEqual(w[0x2e73d94], 0xaa1f03e0)                                         # mov x0, xzr
        self.assertEqual(bl_target(0x2e73d98, w[0x2e73d98]), 0x444a90)                     # the clear
        self.assertEqual(bl_target(0x2e73f78, w[0x2e73f78]), 0x340bdf0)                    # the set
        self.assertEqual(w[0x2e73f7c] >> 26, 0x05)                                         # b
        self.assertEqual(bl_target(0x2e73f7c, w[0x2e73f7c]), g.SKIP)                       # ... to the skip
        self.assertEqual(w[g.SKIP], 0xf9400e75)                                            # ldr x21, [x19, #0x18]

    def test_coop_hooks_installs_it_after_0053(self):
        _, text = patch_text()
        self.assertIn("     coop_native_guard.install(lifter, img, build_id)\n+    import coop_copy_prompt", text)
        self.assertIn("+    coop_copy_prompt.install(lifter, img, build_id)", text)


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
static int run(Ctx *c) {
    c->x[9] = 0;
    if (%s) { %s } else { c->x[9] = 0xdead; }
    return 0;
L_%08x:
    return 1;
}
static void put64(uint32_t a, uint64_t v) { *(uint64_t *)A64_PTR(a) = v; }
static void put32(uint32_t a, uint32_t v) { *(uint32_t *)A64_PTR(a) = v; }
int main(void) {
    Ctx c = {{0}};
    put64(0x200000 + 0x18, 0x210000);     /* the component's actor */
    put64(0x210000 + 0x270, 0x220000);    /* the actor's component table */
    put32(0x200000 + 0x1c2c, 0x30);       /* the step's flags word */
    c.x[19] = 0x200000;
    int ours = run(&c);
    unsigned long long ours_w9 = c.x[9];
    listed = 0x220000;                    /* now it is a copy's */
    int copy = run(&c);
    put64(0x210000 + 0x270, 0);           /* an actor with no table: the game's load */
    int no_table = run(&c);
    unsigned long long no_table_w9 = c.x[9];
    c.x[19] = 0x10;                       /* a null component: the game's own load */
    int null_base = run(&c);
    unsigned long long null_w9 = c.x[9];
    printf("%%d %%llx %%d %%d %%llx %%d %%llx %%d\n", ours, ours_w9, copy, no_table, no_table_w9, null_base, null_w9,
           logged);
    return 0;
}
"""


@unittest.skipUnless(shutil.which("cc") or shutil.which("gcc") or shutil.which("clang"), "no C compiler")
class GuardCTest(unittest.TestCase):
    def test_a_copy_skips_our_link_loads(self):
        g = load()
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        cond, instead = g.text()
        d = tempfile.mkdtemp(prefix="copy_prompt_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % (cond, instead, g.MAIN + g.SKIP))
            subprocess.run([cc, "-std=c11", "-Wall", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # our Link: the load (0x30); the copy: the skip label, logged once; no table: the load; null base: game's load
        self.assertEqual(out, ["0", "30", "1", "0", "30", "0", "dead", "1"])


if __name__ == "__main__":
    unittest.main()
