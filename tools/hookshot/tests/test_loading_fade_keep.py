"""Tests for hookshot/patches 0079 (nx2/coop_loading_fade_keep.py): the guard that keeps the loading screen
LoadingFade_00 made, so a loading zone never needs a fresh 1.5 MB block of StaticScreenHeap again (rows 516 to 518, the
endless black screen at loading zones). At main+0xe44764 in the screens' unload main+0xe44720, an unload of
LoadingFade_00's name hash goes to main+0xe447cc, the function's own unlock-and-return for a name not in the table.

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words decoded (the hash kept in x21, the lock and the unlock on the same maker,
the branch to the way out), the name hash against the game's documented ones, and, where a C compiler is found, the
guard's C in a small harness: LoadingFade_00's hash -> the way out and a log line at the first and each 64th time,
another screen's -> on to the game's own unload.

With COOP_GAME_MAIN set to a decompressed main of build e0f3ccfa (the kit's hookshot/game/.longshot_exefs/main, an
NSO0 with plain segments), the words are also read from it.

    python tools/hookshot/tests/test_loading_fade_keep.py
"""
import os
import shutil
import struct
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
FILE = "nx2/coop_loading_fade_keep.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0079-"))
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
    mod = types.ModuleType("coop_loading_fade_keep")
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

    def test_goes_in_at_the_index_test(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 1)
        self.assertEqual(list(lifter.unless), [self.g.MAIN + 0xe44764])
        cond, text = lifter.unless[self.g.MAIN + 0xe44764]
        self.assertEqual(cond, "(uint32_t)c->x[21] == 0x012ea343u")
        self.assertIn("goto L_80e647cc;", text)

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


class HashTest(unittest.TestCase):
    """The game's screen name hash (main+0x1739e0, MurmurHash3 x86_32, seed 0), as docs/game-ui.md gives it."""

    def setUp(self):
        self.g = load()

    def test_documented_hashes(self):
        h = self.g.murmur3_32
        self.assertEqual(h(b"SystemWindow_00"), 0x6D47DEAB)
        self.assertEqual(h(b"TitleSystemWindow_00"), 0xE1932D84)
        self.assertEqual(h(b"SimpleInfo_00"), 0x42A6F5FE)
        self.assertEqual(h(b"ShortCutBG_00"), 0xC5A49707)

    def test_every_tail_length(self):   # (names of 4n, 4n+1, 4n+2, 4n+3 bytes: the tail's three cases and none)
        h = self.g.murmur3_32
        self.assertEqual(h(b""), 0)
        self.assertEqual([h(s) for s in (b"a", b"ab", b"abc", b"abcd")],
                         [0x3C2569B2, 0x9BBFD75F, 0xB3DD93FA, 0x43ED676A])

    def test_loading_fade(self):
        self.assertEqual(self.g.murmur3_32(self.g.LOADING_FADE.encode()), self.g.LOADING_FADE_HASH)
        self.assertEqual(self.g.LOADING_FADE_HASH, 0x012EA343)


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

    def test_the_hash_is_kept_in_x21(self):
        self.assertEqual(self.w[0xe44740], 0xAA0103F5)       # mov x21, x1 (orr x21, xzr, x1)

    def test_lock_and_unlock_on_the_same_maker(self):
        self.assertEqual(self.w[0xe44734], 0xAA0003F3)       # mov x19, x0: the maker
        self.assertEqual(self.w[0xe44738], 0x91008000)       # add x0, x0, #0x20
        bl = self.w[0xe44744]
        self.assertEqual(bl >> 26, 0x25)                      # bl
        self.assertEqual(branch26(0xe44744, bl), 0x3C42460)  # lock
        self.assertEqual(self.w[self.g.KEEP], 0x91008260)    # add x0, x19, #0x20
        b = self.w[0xe447e0]
        self.assertEqual(b >> 26, 0x05)                       # b
        self.assertEqual(branch26(0xe447e0, b), 0x3C42470)   # unlock (tail call)

    def test_site_is_the_not_found_test_and_keep_its_way_out(self):
        self.assertEqual(self.w[self.g.SITE], 0x3100041F)    # cmn w0, #1
        bcond = self.w[0xe44768]
        self.assertEqual(bcond & 0xFF00001F, 0x54000000)     # b.eq
        self.assertEqual(bcond_target(0xe44768, bcond), self.g.KEEP)

    def test_the_slot_clear_is_past_the_site(self):
        self.assertEqual(self.w[0xe447b0] & 0xFFE0FC1F, 0xF820D81F)   # str xzr, [x, w, sxtw #3]
        self.assertTrue(self.g.SITE < 0xe447b0 < self.g.KEEP)


class HooksTest(unittest.TestCase):
    def test_coop_hooks_installs_it_after_the_pool_heap_guard(self):
        _, text = patch_text()
        self.assertIn("     coop_heap_null_guard.install(lifter, img, build_id)\n"
                      "+    import coop_loading_fade_keep", text)
        self.assertIn("+    coop_loading_fade_keep.install(lifter, img, build_id)\n", text)


def nso_words(path, offs):
    """The words at main+off of a plain (not compressed) NSO0, or None for one this cannot read."""
    with open(path, "rb") as f:
        raw = f.read()
    if raw[:4] != b"NSO0" or struct.unpack_from("<I", raw, 0xC)[0] & 7:
        return None
    fo, mo, size, _ = struct.unpack_from("<4I", raw, 0x10)   # the text segment
    return {off: struct.unpack_from("<I", raw, fo + off - mo)[0] for off in offs if mo <= off < mo + size}


@unittest.skipUnless(os.environ.get("COOP_GAME_MAIN"), "COOP_GAME_MAIN not set (a decompressed main of e0f3ccfa)")
class GameImageTest(unittest.TestCase):
    def test_words_are_the_games(self):
        g = load()
        words = nso_words(os.environ["COOP_GAME_MAIN"], [off for off, _ in g.WORDS])
        self.assertIsNotNone(words, "not a plain NSO0")
        self.assertEqual(words, dict(g.WORDS))


HARNESS = r"""
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[32]; } Ctx;
static int logged;
static long last;
void hos_log(const char *fmt, ...);
static int run(Ctx *c) {
    if (%s) { %s }
    return 0;   /* the game's own unload */
L_80e647cc:;
    return 1;   /* unlock and return */
}
void hos_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); last = va_arg(ap, long); va_end(ap);
    if (strstr(fmt, "LoadingFade_00") != NULL) logged++;
}
int main(void) {
    Ctx c; memset(&c, 0, sizeof c);
    c.x[21] = 0xabcd0000012ea343ull;   /* LoadingFade_00's hash, top bits not the name's */
    int kept = run(&c);
    int s1 = logged;
    for (int i = 0; i < 63; i++) run(&c);
    int s64 = logged;
    run(&c);
    int s65 = logged;
    c.x[21] = 0x6d47deabull;           /* SystemWindow_00 */
    int other = run(&c);
    printf("%%d %%d %%d %%d %%d %%ld\n", kept, s1, s64, s65, other, last);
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
    def test_loading_fade_takes_the_way_out(self):
        g = load()
        lifter = Lifter()
        g.install(lifter, image_of(g), g.BUILD_ID)
        cond, text = lifter.unless[g.MAIN + g.SITE]
        d = tempfile.mkdtemp(prefix="fade_keep_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % (cond, text))
            subprocess.run([compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # kept -> the way out, a line at the 1st; none through the 64th; the 65th logs again (65 so far);
        # another screen -> the game's own unload
        self.assertEqual(out, ["1", "1", "1", "2", "0", "65"])


if __name__ == "__main__":
    unittest.main()
