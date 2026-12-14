"""Tests for hookshot/patches 0062 (row 312, the lifted player): patch 0060's guard on main+0x2e73d84
(nx2/coop_copy_prompt.py) also reads the module's lift word (host/coop_lift_prompt.c, hos_coop_lift_prompt): a
carried Link goes to the clear (no action prompt); otherwise the step runs as shipped.

The test takes 0060's new file out of its patch, applies 0062 on it with `git apply` (so 0062 is proven to apply on
0060), and runs the result alone (no Longshot source, no game): the install, the header against the module's copy
(hookshot/src/hos_coop_lift_prompt.h), the mode values against lichii/hook/coop_lift_prompt.h, and, where a C
compiler is found, the guard's C in a small harness frame by frame, and host/coop_lift_prompt.c built with -Werror.

    python tools/hookshot/tests/test_lift_prompt.py
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import types
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
PATCHES = os.path.join(REPO, "hookshot", "patches")
sys.path.insert(0, HERE)
import test_copy_prompt as t60  # noqa: E402  (0060's file out of its patch)


def patch_path():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0062-"))
    return os.path.join(PATCHES, name)


def applied():
    """{path: text} of 0060's nx2/coop_copy_prompt.py with 0062 applied, plus 0062's new files."""
    _, text60 = t60.patch_text()
    d = tempfile.mkdtemp(prefix="lift_prompt_")
    try:
        os.makedirs(os.path.join(d, "nx2"))
        with open(os.path.join(d, t60.FILE), "w", encoding="utf-8", newline="\n") as f:
            f.write(t60.new_file(text60, t60.FILE))
        subprocess.run(["git", "apply", "--whitespace=nowarn", patch_path()], cwd=d, check=True,
                       capture_output=True)
        out = {}
        for rel in (t60.FILE, "host/coop_lift_prompt.c", "host/hos_coop_lift_prompt.h"):
            with open(os.path.join(d, rel), encoding="utf-8") as f:
                out[rel] = f.read()
        return out
    finally:
        shutil.rmtree(d, ignore_errors=True)


def load(files):
    mod = types.ModuleType("coop_copy_prompt")
    exec(compile(files[t60.FILE], "coop_copy_prompt.py", "exec"), mod.__dict__)
    return mod


def read(rel):
    with open(os.path.join(REPO, rel), encoding="utf-8") as f:
        return f.read()


def cc():
    return shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


@unittest.skipUnless(shutil.which("git"), "no git")
class PatchTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.files = applied()
        cls.g = load(cls.files)

    def test_installs_as_0060_did(self):
        lifter = t60.Lifter()
        self.assertEqual(self.g.install(lifter, t60.image_of(self.g), self.g.BUILD_ID), 1)
        cond, instead = lifter.unless[self.g.MAIN + self.g.SITE]
        self.assertEqual(cond, "c->x[19] >= 0x100000ULL")
        self.assertIn("goto L_%08x;" % (self.g.MAIN + self.g.SKIP), instead)
        self.assertIn("hos_coop_lift_prompt()", instead)
        # the copy check stays first: a listed copy never reads the lift word
        self.assertLess(instead.index("hos_coop_native_copy(coop_t)"), instead.index("hos_coop_lift_prompt()"))

    def test_other_build_still_left_out(self):
        self.assertEqual(self.g.install(t60.Lifter(), t60.image_of(self.g), "0" * 40), 0)

    def test_header_is_the_modules_copy(self):
        self.assertEqual(self.files["host/hos_coop_lift_prompt.h"], read("hookshot/src/hos_coop_lift_prompt.h"))

    def test_mode_values_agree(self):
        h = self.files["host/hos_coop_lift_prompt.h"]
        defs = {k: int(v) for k, v in re.findall(r"#define HOS_COOP_LIFT_PROMPT_(\w+) (\d+)u", h)}
        self.assertEqual(defs, {"NONE": 0, "CARRIED": 1})
        self.assertEqual(self.g.CARRIED, defs["CARRIED"])
        cpp = read("lichii/hook/coop_lift_prompt.h")
        enum = dict(re.findall(r"^\s+(none|carried) = (\d+),", cpp, re.M))
        self.assertEqual({k: int(v) for k, v in enum.items()}, {"none": 0, "carried": 1})

    def test_the_export_names_agree(self):
        c = self.files["host/coop_lift_prompt.c"]
        self.assertIn('"hos_coop_lift_prompt_word"', c)
        self.assertIn("unsigned hos_coop_lift_prompt(void)", c)
        src = read("hookshot/src/coop_hookshot.cpp")
        self.assertIn("COOP_HOOKSHOT_EXPORT const uint32_t* hos_coop_lift_prompt_word(void)", src)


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
static unsigned mode;
unsigned hos_coop_lift_prompt(void) { return mode; }
static int run(Ctx *c) {
    if (%s) { %s } else { c->x[9] = 0xdead; }
    return 0;
L_%08x:
    return 1;
}
static void put64(uint32_t a, uint64_t v) { *(uint64_t *)A64_PTR(a) = v; }
static void put32(uint32_t a, uint32_t v) { *(uint32_t *)A64_PTR(a) = v; }
static uint32_t get32(uint32_t a) { return *(uint32_t *)A64_PTR(a); }
/* one step: mode m, the picker's action w8 (also in +0x1854 as the game stored it): prints skip/w8/+0x1854/w9 */
static void frame(Ctx *c, unsigned m, uint32_t w8) {
    mode = m;
    c->x[8] = w8; c->x[9] = 0x77;
    put32(0x200000 + 0x1854, w8);
    int skip = run(c);
    printf("%%d:%%llx:%%x:%%llx ", skip, (unsigned long long)c->x[8], get32(0x200000 + 0x1854),
           (unsigned long long)c->x[9]);
}
int main(void) {
    Ctx c = {{0}};
    put64(0x200000 + 0x18, 0x210000);     /* the component's actor */
    put64(0x210000 + 0x270, 0x220000);    /* the actor's component table */
    put32(0x200000 + 0x1c2c, 0x30);       /* the step's flags word */
    c.x[19] = 0x200000;
    frame(&c, 0, 0x18);   /* none: as shipped */
    frame(&c, 0, 0);
    frame(&c, 2, 7);      /* an unknown word: as shipped */
    frame(&c, 1, 0x18);   /* carried: the clear, flags not loaded */
    frame(&c, 1, 0);
    frame(&c, 0, 0x18);   /* carried no more: as shipped */
    listed = 0x220000;    /* a copy: the skip, whatever the mode */
    frame(&c, 1, 0x18);
    frame(&c, 0, 0);
    printf("%%d\n", logged);
    return 0;
}
"""

HOST_MAIN = r"""
#include <stdint.h>
#include <stdio.h>
unsigned hos_coop_lift_prompt(void);
int hos_coop_world_on(void) { return 0; }
int main(void) { printf("%u\n", hos_coop_lift_prompt()); return 0; }
"""


@unittest.skipUnless(shutil.which("git") and cc(), "no git or no C compiler")
class GuardCTest(unittest.TestCase):
    def build_run(self, sources, extra=()):
        d = tempfile.mkdtemp(prefix="lift_prompt_c_")
        try:
            paths = []
            for name, text in sources.items():
                p = os.path.join(d, name)
                with open(p, "w", encoding="utf-8", newline="\n") as f:
                    f.write(text)
                if name.endswith(".c"):
                    paths.append(p)
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            subprocess.run([cc(), "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", d, "-o", exe, *paths, *extra],
                           check=True)
            return subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)

    def test_frames(self):
        g = load(applied())
        cond, instead = g.text()
        out = self.build_run({"t.c": HARNESS % (cond, instead, g.MAIN + g.SKIP)})
        self.assertEqual(out, [
            "0:18:18:30", "0:0:0:30", "0:7:7:30",      # none (and an unknown word): the game's action, flags loaded
            "0:0:0:0", "0:0:0:0",                      # carried: w8, +0x1854 and w9 are 0 (the clear)
            "0:18:18:30",                              # carried no more: the game's
            "1:18:18:77", "1:0:0:77",                  # a copy: the skip (0060), the word not read
            "4",                                       # logs: 2 carried + 2 copy
        ])

    def test_host_lookup_builds_and_gives_none_without_the_module(self):
        files = applied()
        out = self.build_run({"coop_lift_prompt.c": files["host/coop_lift_prompt.c"],
                              "hos_coop_lift_prompt.h": files["host/hos_coop_lift_prompt.h"],
                              "main.c": HOST_MAIN},
                             () if os.name == "nt" else ("-ldl",))
        self.assertEqual(out, ["0"])


if __name__ == "__main__":
    unittest.main()
