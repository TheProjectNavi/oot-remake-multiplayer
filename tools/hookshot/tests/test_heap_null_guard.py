"""Tests for hookshot/patches 0076 (nx2/coop_heap_null_guard.py): the guard that sends a pool heap the game could not
make (the heap create at main+0x9c0b40 returned 0) to the function's own null return main+0x9c0cd4, instead of the
write through guest 0xa8 at main+0x9c0b44 (rows 448 and 500).

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words decoded (the call, the write, the null return and the branch to it), and,
where a C compiler is found, the guard's C in a small harness: a null heap -> the null-return label and one log line
with the two callers, a real heap -> on to the game's own code.

    python tools/hookshot/tests/test_heap_null_guard.py
"""
import os
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
FILE = "nx2/coop_heap_null_guard.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0076-"))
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
    mod = types.ModuleType("coop_heap_null_guard")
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

    def test_goes_in_at_the_write(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 1)
        self.assertEqual(list(lifter.unless), [self.g.MAIN + 0x9c0b44])
        cond, text = lifter.unless[self.g.MAIN + 0x9c0b44]
        self.assertEqual(cond, "c->x[0] == 0")
        self.assertIn("goto L_809e0cd4;", text)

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


def bcond_target(pc, w):
    imm = (w >> 5) & 0x7FFFF
    if imm & 0x40000:
        imm -= 0x80000
    return pc + imm * 4


class WordsTest(unittest.TestCase):
    """The checked words say what the docstring says (decoded here, not trusted)."""

    def setUp(self):
        self.g = load()
        self.w = dict(self.g.WORDS)

    def test_the_heap_create_call_comes_just_before_the_site(self):
        w = self.w[0x9c0b40]
        self.assertEqual(w >> 26, 0x25)                       # bl
        self.assertEqual(branch26(0x9c0b40, w), 0x9c00b0)    # the heap create
        self.assertEqual(self.g.SITE, 0x9c0b44)

    def test_site_writes_through_x0(self):
        self.assertEqual(self.w[0x9c0b44], 0x9102A008)       # add x8, x0, #0xa8
        self.assertEqual(self.w[0x9c0b4c], 0xAA0003FB)       # mov x27, x0
        ldclr = self.w[0x9c0b50]
        self.assertEqual(ldclr & 0xFFE0FC00, 0xB8201000)     # ldclr w, w, [x]
        self.assertEqual((ldclr >> 5) & 0x1F, 8)             # through x8

    def test_null_return_is_the_kind_minus_one_way_out(self):
        self.assertEqual(self.w[0x9c0aa0], 0x3100047F)       # cmn w3, #1
        bcond = self.w[0x9c0aa4]
        self.assertEqual(bcond & 0xFF00001F, 0x54000000)     # b.eq
        self.assertEqual(bcond_target(0x9c0aa4, bcond), self.g.NULL_RETURN)
        self.assertEqual(self.w[self.g.NULL_RETURN], 0xAA1F03F5)   # mov x21, xzr
        b = self.w[0x9c0cd8]
        self.assertEqual(b >> 26, 0x05)                       # b
        self.assertEqual(branch26(0x9c0cd8, b), 0x9c0be4)    # the epilogue (x0 = x21)

    def test_logged_registers_hold_kind_and_parent(self):
        self.assertEqual(self.w[0x9c0ac0], 0x2A0303F4)       # mov w20, w3: the kind
        self.assertEqual(self.w[0x9c0ac8], 0xAA0103F6)       # mov x22, x1: the parent heap


class HooksTest(unittest.TestCase):
    def test_coop_hooks_installs_it_after_the_bow_guard(self):
        _, text = patch_text()
        self.assertIn("     coop_puppet_bow_guard.install(lifter, img, build_id)\n"
                      "+    import coop_heap_null_guard", text)
        self.assertIn("+    coop_heap_null_guard.install(lifter, img, build_id)\n", text)


HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[32]; } Ctx;
static uint8_t mem[0x4000];
#define A64_PTR(a) (mem + (uint32_t)(a))
static int logged;
static unsigned long long seen[4];
void hos_log(const char *fmt, ...);
static int run(Ctx *c) {
    if (%s) { %s } else { c->x[8] = c->x[0] + 0xa8; }
    return 0;
L_809e0cd4:;
    return 1;
}
static void put(uint32_t a, uint64_t v) { memcpy(A64_PTR(a), &v, 8); }
#include <stdarg.h>
void hos_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    unsigned kind = va_arg(ap, unsigned);
    seen[0] = kind; seen[1] = va_arg(ap, unsigned long long);
    seen[2] = va_arg(ap, unsigned long long); seen[3] = va_arg(ap, unsigned long long);
    va_end(ap); (void)fmt; logged++;
}
int main(void) {
    Ctx c; memset(&c, 0, sizeof c);
    c.x[20] = 0xffffffff0000003bull;       /* the kind (w20) */
    c.x[22] = 0x1234;                      /* the parent heap */
    c.x[29] = 0x100;                       /* this frame */
    put(0x100, 0x200); put(0x108, 0xa5000000809e1730ull);   /* saved x29, x30 (PAC bits on top) */
    put(0x200, 0); put(0x208, 0x82908afc);
    c.x[0] = 0;
    int null_heap = run(&c);
    int s1 = logged;
    c.x[0] = 0x3000;
    int made = run(&c);
    int s2 = logged;
    for (int i = 0; i < 10; i++) { c.x[0] = 0; run(&c); }
    printf("%%d %%d %%d %%d %%d %%llx %%llx %%llx %%llx %%llx\n", null_heap, s1, made, s2, logged,
           seen[0], seen[1], seen[2], seen[3], (unsigned long long)c.x[8]);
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
    def test_null_heap_takes_the_null_return(self):
        g = load()
        lifter = Lifter()
        g.install(lifter, image_of(g), g.BUILD_ID)
        cond, text = lifter.unless[g.MAIN + g.SITE]
        d = tempfile.mkdtemp(prefix="heap_guard_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % (cond, text))
            subprocess.run([compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # null -> label, 1 line; made -> game code, no line; 10 more nulls -> capped at 8 lines in all
        self.assertEqual(out[:5], ["1", "1", "0", "1", "8"])
        self.assertEqual(out[5:9], ["3b", "1234", "809e1730", "82908afc"])
        self.assertEqual(out[9], "30a8")


if __name__ == "__main__":
    unittest.main()
