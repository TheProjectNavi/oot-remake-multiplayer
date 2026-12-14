"""Tests for hookshot/patches 0077 (nx2/coop_cmdbuf_slot_guard.py): the guards that make a draw job (main+0x5b520)
end its own command buffer on the slot it started with (row 502: a crash putting on the Goron Tunic, the end recording
with a null buffer, lr main+0x5bc58).

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words decoded (the slot taken, the clamp to slot 0, the own object stored and
kept, the slot worked out again, the two loads of [x22+0x38], the end call, the exit's clear), and, where a C compiler
is found, the three guards' C in a small harness of the function's end: a normal end runs as shipped, the H2 case
(another slot at the end) goes back to the start slot, the H1 cases (the slot's object 0 or another job's) end the
job's own buffer, and the log line is capped at one every 10 s per guard.

    python tools/hookshot/tests/test_cmdbuf_slot_guard.py
"""
import os
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
FILE = "nx2/coop_cmdbuf_slot_guard.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0077-"))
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
    mod = types.ModuleType("coop_cmdbuf_slot_guard")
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


SITES = (0x5bbec, 0x5bc14, 0x5bc40)


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()

    def test_goes_in_at_the_three_sites(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 3)
        self.assertEqual(sorted(lifter.unless), [self.g.MAIN + s for s in SITES])
        cond_a, text_a = lifter.unless[self.g.MAIN + 0x5bbec]
        self.assertIn("A64_PTR(c->x[31] + 0x1e0)", cond_a)
        self.assertIn("!= c->x[22]", cond_a)
        self.assertIn("c->x[8] = *(uint8_t *)A64_PTR(c->x[26] + 0xe9);", text_a)
        for s in (0x5bc14, 0x5bc40):
            cond, text = lifter.unless[self.g.MAIN + s]
            self.assertEqual(cond, "c->x[8] != (c->x[31] + 0x70)")
            self.assertIn("c->x[8] = (c->x[31] + 0x70);", text)
        self.assertIn("c->x[9] = *(uint8_t *)A64_PTR(c->x[8] + 0x168);", lifter.unless[self.g.MAIN + 0x5bc14][1])
        self.assertIn("c->x[21] = *(uint64_t *)A64_PTR(c->x[8] + 0xd8);", lifter.unless[self.g.MAIN + 0x5bc40][1])

    def test_a_guard_at_any_site_keeps_all_out(self):
        for s in SITES:
            lifter = Lifter()
            lifter.unless[self.g.MAIN + s] = ("0", "/* other */")
            self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 0, hex(s))
            self.assertEqual(lifter.unless, {self.g.MAIN + s: ("0", "/* other */")})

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
        del img.words[self.g.MAIN + 0x5bc14]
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


def ldst_uimm(w):
    """(size, opc, rn, rt, byte offset) of an unsigned-offset load/store."""
    size = w >> 30
    return size, (w >> 22) & 3, (w >> 5) & 31, w & 31, ((w >> 10) & 0xFFF) << size


class WordsTest(unittest.TestCase):
    """The checked words say what the docstring says (decoded here, not trusted)."""

    def setUp(self):
        self.g = load()
        self.w = dict(self.g.WORDS)

    def test_start_takes_a_slot_and_clamps_to_slot_0(self):
        self.assertEqual(self.w[0x5b620], 0x9102E388)                 # add x8, x28, #0xb8
        self.assertEqual(self.w[0x5b624] & 0xFFE0FC00, 0xB8200000)    # ldadd w, w, [x]
        self.assertEqual(self.w[0x5b624] & 31, 22)                    # n into w22
        b = self.w[0x5b640]
        self.assertEqual(b & 0xFF00001F, 0x54000002)                  # b.hs
        self.assertEqual(bcond_target(0x5b640, b), 0x5c038)
        self.assertEqual(self.w[0x5c038], 0x2A1F03E9)                 # mov w9, wzr
        self.assertEqual(self.w[0x5b64c] & 31, 21)                    # smaddl x21: the start slot

    def test_own_object_stored_in_the_start_slot_and_kept(self):
        self.assertEqual(self.w[0x5b914], 0x9101C3E8)                 # add x8, sp, #0x70
        self.assertEqual(ldst_uimm(self.w[0x5b91c]), (3, 0, 21, 8, 0x38))   # str x8, [x21, #0x38]
        stp = self.w[0x5b924]
        self.assertEqual(stp & 0xFFC00000, 0xA9000000)                # stp x, x, [sp, #imm] (signed offset)
        self.assertEqual((stp >> 5) & 31, 31)
        self.assertEqual(stp & 31, 21)
        self.assertEqual((stp >> 10) & 31, 21)
        self.assertEqual(((stp >> 15) & 0x7F) * 8, 0x1E0)

    def test_end_works_the_slot_out_again(self):
        self.assertEqual(ldst_uimm(self.w[0x5bbc0]), (3, 1, 19, 26, 0x798))  # ldr x26, [x19, #0x798]: T
        self.assertEqual(ldst_uimm(self.w[0x5bbc4]), (2, 1, 31, 10, 0xC))    # ldr w10, [sp, #0xc]: n
        self.assertEqual(self.w[0x5bbe4], 0x1A9F3108)                 # csel w8, w8, wzr, lo
        self.assertEqual(self.w[0x5bbe8] & 31, 22)                    # smaddl x22

    def test_guarded_sites_read_the_slot_object(self):
        self.assertEqual(ldst_uimm(self.w[0x5bbec]), (0, 1, 26, 8, 0xE9))    # ldrb w8, [x26, #0xe9]
        for at in (0x5bc10, 0x5bc3c):
            self.assertEqual(ldst_uimm(self.w[at]), (3, 1, 22, 8, 0x38))     # ldr x8, [x22, #0x38]
        self.assertEqual(ldst_uimm(self.w[0x5bc14]), (0, 1, 8, 9, 0x168))    # ldrb w9, [x8, #0x168]
        self.assertEqual(ldst_uimm(self.w[0x5bc40]), (3, 1, 8, 21, 0xD8))    # ldr x21, [x8, #0xd8]
        self.assertEqual(self.w[0x5bc4c], 0xAA1503E0)                 # mov x0, x21
        self.assertEqual(self.w[0x5bc54], 0xD63F0100)                 # blr x8: the end recording
        self.assertEqual(self.w[0x5bc0c], 0xD63F0100)                 # blr x8 (x26 callee-saved over it)

    def test_exit_clears_the_start_slot(self):
        self.assertEqual(ldst_uimm(self.w[0x5bdb8]), (3, 1, 31, 8, 0x1E0))   # ldr x8, [sp, #0x1e0]
        self.assertEqual(ldst_uimm(self.w[0x5bdc0]), (3, 0, 8, 31, 0x38))    # str xzr, [x8, #0x38]


class HooksTest(unittest.TestCase):
    def test_coop_hooks_installs_it_after_the_heap_guard(self):
        _, text = patch_text()
        self.assertIn("     coop_heap_null_guard.install(lifter, img, build_id)\n"
                      "+    import coop_cmdbuf_slot_guard", text)
        self.assertIn("+    coop_cmdbuf_slot_guard.install(lifter, img, build_id)\n", text)


HARNESS = r"""
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[32]; } Ctx;
static uint8_t mem[0x10000];
#define A64_PTR(a) (mem + (uint32_t)(a))
static int lines;
static char last[512];
static int64_t now_ns;
int64_t hos_now_ns(void) { return now_ns; }
void hos_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(last, sizeof last, fmt, ap); va_end(ap);
    lines++; printf("LOG %%s\n", last);
}
static void put64(uint32_t a, uint64_t v) { memcpy(A64_PTR(a), &v, 8); }
static uint64_t get64(uint32_t a) { uint64_t v; memcpy(&v, A64_PTR(a), 8); return v; }
/* the function's end, main+0x5bbec..0x5bc40, with the three guards where the lifter puts them */
static void end(Ctx *c) {
    if (%s) { %s } else { c->x[8] = *(uint8_t *)A64_PTR(c->x[26] + 0xe9); }
    c->x[8] = get64((uint32_t)c->x[22] + 0x38);
    if (%s) { %s } else { c->x[9] = *(uint8_t *)A64_PTR(c->x[8] + 0x168); }
    c->x[8] = get64((uint32_t)c->x[22] + 0x38);
    if (%s) { %s } else { c->x[21] = *(uint64_t *)A64_PTR(c->x[8] + 0xd8); }
}
#define T 0x1000u
#define ARR 0x2000u
#define SP 0x8000u
#define OWN (SP + 0x70)
#define OTHER 0x9000u
#define SLOT(i) (ARR + (i) * 0x98u)
static void setup(Ctx *c, uint32_t start, uint32_t end_slot, uint64_t obj) {
    memset(mem, 0, sizeof mem); memset(c, 0, sizeof *c);
    put64(T + 0xd8, ARR); mem[T + 0xe9] = 4;
    memcpy(A64_PTR(T + 0xb8), &(uint32_t){403}, 4); memcpy(A64_PTR(T + 0xd0), &(uint32_t){400}, 4);
    memcpy(A64_PTR(T + 0xea), &(uint16_t){200}, 2); memcpy(A64_PTR(T + 0xec), &(uint16_t){410}, 2);
    mem[T + 0xe1] = 1; mem[T + 0xe0] = 2;
    put64(OWN + 0xd8, 0xb0b0); mem[OWN + 0x168] = 0x5a;
    put64(OTHER + 0xd8, 0xdead); mem[OTHER + 0x168] = 0x11;
    put64(SP + 0x1e0, start); put64(start + 0x38, OWN);
    put64(end_slot + 0x38, obj);
    c->x[31] = SP; c->x[26] = T; c->x[22] = end_slot;
}
static void show(const char *name, Ctx *c) {
    printf("%%s x22=%%llx x21=%%llx x9=%%llx x8=%%llx lines=%%d\n", name, (unsigned long long)c->x[22],
           (unsigned long long)c->x[21], (unsigned long long)c->x[9], (unsigned long long)c->x[8], lines);
}
int main(void) {
    Ctx c;
    setup(&c, SLOT(5), SLOT(5), OWN); end(&c); show("normal", &c);
    setup(&c, SLOT(5), SLOT(205), OTHER); end(&c); show("h2", &c);
    now_ns += 20000000000LL;
    setup(&c, SLOT(0), SLOT(0), 0); end(&c); show("h1null", &c);
    now_ns += 20000000000LL;
    setup(&c, SLOT(0), SLOT(0), OTHER); end(&c); show("h1other", &c);
    for (int i = 0; i < 10; i++) { setup(&c, SLOT(0), SLOT(0), 0); end(&c); }
    show("capped", &c);
    now_ns += 10000000000LL;
    setup(&c, SLOT(0), SLOT(0), 0); end(&c); show("after10s", &c);
    setup(&c, 0, SLOT(7), OWN); put64(SLOT(7) + 0x38, OWN); end(&c); show("nostart", &c);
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
    @classmethod
    def setUpClass(cls):
        g = load()
        lifter = Lifter()
        g.install(lifter, image_of(g), g.BUILD_ID)
        parts = []
        for s in SITES:
            parts += list(lifter.unless[g.MAIN + s])
        d = tempfile.mkdtemp(prefix="slot_guard_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % tuple(parts))
            subprocess.run([compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror", "-o", exe, src], check=True)
            cls.out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.splitlines()
        finally:
            shutil.rmtree(d, ignore_errors=True)

    def row(self, name):
        return next(line for line in self.out if line.startswith(name + " "))

    def logs_before(self, name):
        i = self.out.index(self.row(name))
        j = max([k for k, line in enumerate(self.out[:i]) if not line.startswith("LOG ")] + [-1])
        return [line for line in self.out[j + 1:i] if line.startswith("LOG ")]

    def test_normal_end_runs_as_shipped(self):
        self.assertEqual(self.row("normal"), "normal x22=22f8 x21=b0b0 x9=5a x8=8070 lines=0")

    def test_h2_goes_back_to_the_start_slot(self):
        self.assertEqual(self.row("h2"), "h2 x22=22f8 x21=b0b0 x9=5a x8=8070 lines=1")
        logs = self.logs_before("h2")
        self.assertEqual(len(logs), 1)
        self.assertIn("guard A (the end's slot is not the start slot): taken 403 of 200 a frame set, total 400, "
                      "most 410, frame set 1 of 2, slot index 205, start slot index 5, fired 1", logs[0])

    def test_h1_null_ends_the_own_buffer(self):
        self.assertEqual(self.row("h1null"), "h1null x22=2000 x21=b0b0 x9=5a x8=8070 lines=3")
        logs = self.logs_before("h1null")
        self.assertEqual(len(logs), 2)   # B at 0x5bc14 and B at 0x5bc40: one line each
        for line in logs:
            self.assertIn("guard B (the slot's buffer was 0): taken 403 of 200", line)
            self.assertIn("slot index 0, start slot index 0, fired 1", line)

    def test_h1_other_job_buffer_is_not_ended(self):
        self.assertEqual(self.row("h1other"), "h1other x22=2000 x21=b0b0 x9=5a x8=8070 lines=5")
        for line in self.logs_before("h1other"):
            self.assertIn("guard B (the slot held another job's buffer)", line)
            self.assertIn("fired 2", line)

    def test_log_capped_then_again_after_10_s(self):
        self.assertIn(" lines=5", self.row("capped"))
        self.assertEqual(self.row("capped"), "capped x22=2000 x21=b0b0 x9=5a x8=8070 lines=5")
        self.assertIn(" lines=7", self.row("after10s"))
        for line in self.logs_before("after10s"):
            self.assertIn("fired 13", line)

    def test_no_start_slot_keeps_the_game_slot(self):
        self.assertEqual(self.row("nostart"), "nostart x22=2428 x21=b0b0 x9=5a x8=8070 lines=7")


if __name__ == "__main__":
    unittest.main()
