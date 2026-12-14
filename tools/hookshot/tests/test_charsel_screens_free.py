"""Tests for hookshot/patches 0087 (nx2/coop_charsel_screens_free.py) and patches-v4 0043 (coop.screens.charselFree): the guard that frees Character Select's closed
menu screens (CharacterMenu_00, CharacterCustomize_00) before the game makes another screen, so a screen made on demand
(the in-game Load's SystemLoadList_00, Save, Options, the map) finds StaticScreenHeap's room again (crash-0140-13: the
in-game Load made SystemLoadList_00 in a 10.7 KB block and wrote to guest 0x98).

The test takes the new file out of the patch and runs it alone (no Longshot source, no game): the install rules with a
made-up image and lifter, the checked words, the name hashes, and, where a C compiler is found, the guard's C in a
small harness with a fake screens table: his closed screens unloaded through the game's unload (w2 0), none while
either is up, another screen's make only, the registers put back and the replaced mov done. The v4 site against the v3
words (signature, guards, function, offset), its wiring, and its handler's C in the same kind of harness.

    python tools/hookshot/tests/test_charsel_screens_free.py
"""
import os
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
PATCHES_V4 = os.path.join(REPO, "hookshot", "patches-v4")
FILE = "nx2/coop_charsel_screens_free.py"


def patch_text():
    name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0087-"))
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
    mod = types.ModuleType("coop_charsel_screens_free")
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

    def test_goes_in_after_the_prologue(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 1)
        self.assertEqual(list(lifter.unless), [self.g.MAIN + 0x9c1688])
        cond, text = lifter.unless[self.g.MAIN + 0x9c1688]
        self.assertEqual(cond, "(uint32_t)c->x[1] != 0x0b98b9e5u && (uint32_t)c->x[1] != 0xccdebfeau")
        self.assertIn("a64_icall(c, 0x80e64720ULL);", text)          # the game's own unload
        self.assertTrue(text.rstrip().endswith("c->x[19] = c->x[0]; }   /* mov x19, x0 (nx2/coop_charsel_screens_free.py) */"))

    def test_the_replaced_word_is_the_mov(self):
        self.assertIn((0x9c1688, 0xAA0003F3), self.g.WORDS)   # mov x19, x0
        self.assertIn((0x9c1698, 0x94CA0372), self.g.WORDS)   # bl lock: after the site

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
        self.assertEqual(self.g.install(Lifter(), img, self.g.BUILD_ID), 0)

    def test_hashes(self):
        h = self.g.murmur3_32
        self.assertEqual(h(b"LoadingFade_00"), 0x012EA343)   # (0079's, the game's)
        self.assertEqual(h(b"SystemWindow_00"), 0x6D47DEAB)  # (docs/game-ui.md)
        self.assertEqual([h(n.encode()) for n in self.g.SCREENS], list(self.g.SCREEN_HASHES))


HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[32]; } Ctx;
static uint8_t mem[0x2000];
static uint64_t recomp_load8(Ctx *c, uint64_t a) { (void)c; return mem[a]; }
static uint64_t recomp_load32(Ctx *c, uint64_t a) { uint32_t v; (void)c; memcpy(&v, mem + a, 4); return v; }
static uint64_t recomp_load64(Ctx *c, uint64_t a) { uint64_t v; (void)c; memcpy(&v, mem + a, 8); return v; }
static void put64(uint64_t a, uint64_t v) { memcpy(mem + a, &v, 8); }
static void put32(uint64_t a, uint32_t v) { memcpy(mem + a, &v, 4); }
static int unloads, logs, bad;
static uint32_t unloaded[8];
void hos_log(const char *fmt, ...) { (void)fmt; logs++; }
#define MAKER 0x100
#define TABLE 0x200
#define ARRAY 0x300
#define LOOK 0x400
#define VT 0x480
#define LOOKUP_FN 0x9000
#define MENU 0x600
#define CUST 0x900
static void a64_icall(Ctx *c, uint64_t t) {
    uint32_t h = (uint32_t)c->x[1];
    for (int i = 3; i < 19; i++) c->x[i] = 0xdead;   /* a call may change any caller-saved register */
    if (t == LOOKUP_FN) {
        if (c->x[0] != LOOK) bad++;
        c->x[0] = h == 0x0b98b9e5u ? 1 : h == 0xccdebfeau ? 2 : h == 0x11111111u ? 3 : 0xffffffffu;
    } else if (t == 0x80e64720ULL) {
        if (c->x[0] != MAKER || c->x[2] != 0) bad++;
        unloaded[unloads++ & 7] = h;
        put64(ARRAY + 8 * (h == 0x0b98b9e5u ? 1 : 2), 0);
        c->x[0] = 0;
    } else bad++;
    c->x[1] = c->x[2] = 0xbeef;
    c->x[30] = 0xdead;
}
static void run(Ctx *c) {
    if (%s) { %s } else { c->x[19] = c->x[0]; }
}
static void world(int menu, int menu_state, int menu_pending, int cust, int cust_state) {
    memset(mem, 0, sizeof mem);
    put64(MAKER + 8, TABLE); put32(TABLE + 8, 4); put64(TABLE + 0x10, ARRAY); put64(TABLE + 0x48, LOOK);
    put64(LOOK, VT); put64(VT + 0x50, LOOKUP_FN);
    put64(ARRAY + 8, menu ? MENU : 0); put64(ARRAY + 16, cust ? CUST : 0); put64(ARRAY + 24, 0x700);
    mem[MENU + 0x1a6] = (uint8_t)menu_state; mem[MENU + 0x1a5] = (uint8_t)(int8_t)menu_pending;
    mem[CUST + 0x1a6] = (uint8_t)cust_state;
    unloads = 0;
}
static int make(uint32_t hash) {   /* the registers back as given, x19 = the maker: 1 */
    Ctx c; memset(&c, 0, sizeof c);
    for (int i = 0; i < 19; i++) c.x[i] = 0x5000 + i;
    c.x[0] = MAKER; c.x[1] = hash; c.x[2] = 0; c.x[30] = 0x809e16a0ULL; c.x[31] = 0x7000;
    run(&c);
    int ok = c.x[0] == MAKER && c.x[1] == hash && c.x[2] == 0 && c.x[30] == 0x809e16a0ULL && c.x[19] == MAKER
             && c.x[31] == 0x7000;
    for (int i = 3; i < 19; i++) ok = ok && c.x[i] == 0x5000ULL + (uint64_t)i;
    return ok;
}
int main(void) {
    int r[16], n = 0;
    world(1, 0, 0, 0, 0); r[n++] = make(0x6d47deabu); r[n++] = unloads; r[n++] = unloaded[0] == 0x0b98b9e5u;
    world(1, 0, 0, 1, 0); r[n++] = make(0x6d47deabu); r[n++] = unloads;                 /* both closed: both */
    world(1, 2, 0, 0, 0); make(0x6d47deabu); r[n++] = unloads;                         /* menu opened: none */
    world(1, 0, 1, 0, 0); make(0x6d47deabu); r[n++] = unloads;                         /* menu pending open: none */
    world(1, 0, 0, 1, 3); make(0x6d47deabu); r[n++] = unloads;                         /* customize closing: none */
    world(1, 0, 0, 0, 0); make(0x0b98b9e5u); r[n++] = unloads;                         /* his own make: none */
    world(0, 0, 0, 0, 0); r[n++] = make(0x11111111u); r[n++] = unloads;               /* none made: none */
    for (int i = 0; i < n; i++) printf("%%d ", r[i]);
    printf("%%d %%d\n", logs, bad);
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
    def test_frees_his_closed_screens_only(self):
        g = load()
        lifter = Lifter()
        g.install(lifter, image_of(g), g.BUILD_ID)
        cond, text = lifter.unless[g.MAIN + g.SITE]
        d = tempfile.mkdtemp(prefix="charsel_free_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS % (cond, text))
            subprocess.run([compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # menu closed -> unloaded (registers back); both closed -> both; opened, pending, closing, his own make, none
        # made -> nothing; 3 screens freed -> 1 log line (the first); no wrong call
        self.assertEqual(out, ["1", "1", "1", "1", "2", "0", "0", "0", "0", "1", "0", "1", "0"])


# ---- patches-v4 0043: the same guard as a Longshot v4 `replace` site (host/coop_bridge.c hos_coop_site_charsel_free) ----

def v4_text():
    name = next(n for n in sorted(os.listdir(PATCHES_V4)) if n.startswith("0043-"))
    with open(os.path.join(PATCHES_V4, name), encoding="utf-8") as f:
        return f.read()


def added(text, path):
    """The lines the patch adds to path (all its hunks), as text."""
    out, on = [], False
    for line in text.split("\n"):
        if line.startswith("diff --git "):
            on = line.endswith(" b/" + path)
            continue
        if on and line.startswith("+") and not line.startswith("+++"):
            out.append(line[1:])
    return "\n".join(out) + "\n"


def v4_site(text):
    rows = added(text, "game/sites/sites.toml")
    block = rows[rows.index("[[site]]"):]
    site = {}
    for line in block.split("\n")[1:]:
        if "=" not in line:
            continue
        key, value = line.split("=", 1)
        site[key.strip()] = value.split("   #")[0].strip()
    return site


def words_of(sig):
    return [int(w, 16) for w in sig.strip('"').split()]


class V4Test(unittest.TestCase):
    def setUp(self):
        self.g = load()
        self.text = v4_text()
        self.site = v4_site(self.text)
        self.v3 = dict(self.g.WORDS)

    def test_site_is_the_v3_site(self):
        s = self.site
        self.assertEqual(s["name"], '"coop.screens.charselFree"')
        self.assertEqual(s["at"], '"replace"')
        self.assertEqual(s["builds.e0f3ccfa"], '{ fn = "f_%08x" }' % (self.g.MAIN + self.g.MAKE))
        self.assertEqual(int(s["offset"], 16), self.g.SITE - self.g.MAKE)
        start = self.g.MAKE + int(s["signature_offset"], 16)
        for i, w in enumerate(words_of(s["signature"])):
            self.assertEqual(self.v3[start + 4 * i], w, hex(start + 4 * i))
        self.assertIn(self.g.SITE, [start + 4 * i for i in range(len(words_of(s["signature"])))])

    def test_guards_are_v3_words(self):
        guards = self.site["guards"]
        for off, sig in [(int(o, 16), g) for o, g in
                         __import__("re").findall(r'offset = (0x[0-9a-f]+), signature = ("[0-9a-f ]+")', guards)]:
            for i, w in enumerate(words_of(sig)):
                self.assertEqual(self.v3[self.g.MAKE + off + 4 * i], w, hex(off))

    def test_handler_names_v3_values(self):
        c = added(self.text, "host/coop_bridge.c")
        for h in self.g.SCREEN_HASHES:
            self.assertIn("0x%08xu" % h, c)
        self.assertIn("game_call(c, 0x%xull, 0, 3, args, NULL)" % (self.g.MAIN + self.g.UNLOAD), c)
        self.assertIn('strncmp(hos_main_build_id, "%s", 8)' % self.g.BUILD_ID[:8], c)
        self.assertIn("c->x[19] = c->x[0];   /* the replaced mov x19, x0 */", c)

    def test_wired(self):
        t = self.text
        self.assertIn("coop.screens.charselFree\tcore", added(t, "builder/crates/sites/tests/site_owners.txt"))
        self.assertIn('site: "coop.screens.charselFree", handler: Handler::C(host_sys::sites::coop_charsel_free())',
                      added(t, "game/crates/game-core/src/engine.rs"))
        self.assertIn("pub fn hos_coop_site_charsel_free(c: *mut Ctx) -> c_int;", added(t, "game/crates/host-sys/src/ffi.rs"))
        self.assertIn("coop_charsel_free => hos_coop_site_charsel_free;", added(t, "game/crates/host-sys/src/sites.rs"))
        self.assertIn("int hos_coop_site_charsel_free(Ctx *c);", added(t, "host/game_host.h"))
        self.assertIn('engine = "hos_coop_site_charsel_free"', added(t, "game/sites/sites.toml"))


HARNESS_V4 = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint64_t x[32]; } Ctx;
#ifdef _MSC_VER   /* (a hand run with MSVC: no GCC atomics there) */
#define __ATOMIC_RELAXED 0
#define __atomic_fetch_add(p, v, o) ((*(p) += (v)) - (v))
#endif
static uint8_t mem[0x2000];
#define A64_PTR(a) ((void *)(mem + ((a) - 0x100000ull)))
#define COOP_U32(a) (*(uint32_t *)A64_PTR(a))
#define COOP_U64(a) (*(uint64_t *)A64_PTR(a))
static char hos_main_build_id[64] = "%s";
static int unloads, logs, bad, calls;
static uint32_t unloaded[8];
static void hos_log(const char *fmt, ...) { (void)fmt; logs++; }
#define MAKER 0x100100ull
#define TABLE 0x100200ull
#define ARRAY 0x100300ull
#define LOOK 0x100400ull
#define VT 0x100480ull
#define LOOKUP_FN 0x9000ull
#define MENU 0x100600ull
#define CUST 0x100900ull
static void put64(uint64_t a, uint64_t v) { memcpy(A64_PTR(a), &v, 8); }
static void put32(uint64_t a, uint32_t v) { memcpy(A64_PTR(a), &v, 4); }
/* (host/game_call.c's contract: the context's registers all put back, x0 in *ret) */
static int game_call(Ctx *c, uint64_t fn, uint64_t sp, int nargs, const uint64_t *args, uint64_t *ret) {
    (void)c; calls++;
    if (sp) bad++;
    if (fn == LOOKUP_FN) {
        if (nargs != 2 || args[0] != LOOK) bad++;
        const uint32_t h = (uint32_t)args[1];
        if (ret) *ret = h == 0x0b98b9e5u ? 1 : h == 0xccdebfeau ? 2 : h == 0x11111111u ? 3 : 0xffffffffu;
    } else if (fn == 0x80e64720ull) {
        if (nargs != 3 || args[0] != MAKER || args[2] != 0) bad++;
        const uint32_t h = (uint32_t)args[1];
        unloaded[unloads++ & 7] = h;
        put64(ARRAY + 8 * (h == 0x0b98b9e5u ? 1 : 2), 0);
    } else bad++;
    return 1;
}
%s
static void world(int menu, int menu_state, int menu_pending, int cust, int cust_state) {
    memset(mem, 0, sizeof mem);
    put64(MAKER + 8, TABLE); put32(TABLE + 8, 4); put64(TABLE + 0x10, ARRAY); put64(TABLE + 0x48, LOOK);
    put64(LOOK, VT); put64(VT + 0x50, LOOKUP_FN);
    put64(ARRAY + 8, menu ? MENU : 0); put64(ARRAY + 16, cust ? CUST : 0); put64(ARRAY + 24, 0x100700ull);
    *(uint8_t *)A64_PTR(MENU + 0x1a6) = (uint8_t)menu_state; *(int8_t *)A64_PTR(MENU + 0x1a5) = (int8_t)menu_pending;
    *(uint8_t *)A64_PTR(CUST + 0x1a6) = (uint8_t)cust_state;
    unloads = 0;
}
static int make(uint32_t hash) {   /* the registers as given but x19 = the maker, 0 returned: 1 */
    Ctx c; memset(&c, 0, sizeof c);
    for (int i = 0; i < 31; i++) c.x[i] = 0x5000 + i;
    c.x[0] = MAKER; c.x[1] = hash; c.x[2] = 0; c.x[31] = 0x7000;
    int ok = hos_coop_site_charsel_free(&c) == 0 && c.x[0] == MAKER && c.x[1] == hash && c.x[2] == 0 && c.x[19] == MAKER
             && c.x[31] == 0x7000;
    for (int i = 3; i < 31; i++) ok = ok && (i == 19 || c.x[i] == 0x5000ULL + (uint64_t)i);
    return ok;
}
int main(void) {
    int r[16], n = 0;
    world(1, 0, 0, 0, 0); r[n++] = make(0x6d47deabu); r[n++] = unloads; r[n++] = unloaded[0] == 0x0b98b9e5u;
    world(1, 0, 0, 1, 0); r[n++] = make(0x6d47deabu); r[n++] = unloads;                 /* both closed: both */
    world(1, 2, 0, 0, 0); make(0x6d47deabu); r[n++] = unloads;                         /* menu opened: none */
    world(1, 0, 1, 0, 0); make(0x6d47deabu); r[n++] = unloads;                         /* menu pending open: none */
    world(1, 0, 0, 1, 3); make(0x6d47deabu); r[n++] = unloads;                         /* customize closing: none */
    world(1, 0, 0, 0, 0); make(0x0b98b9e5u); r[n++] = unloads;                         /* his own make: none */
    world(0, 0, 0, 0, 0); r[n++] = make(0x11111111u); r[n++] = unloads;               /* none made: none */
    for (int i = 0; i < n; i++) printf("%%d ", r[i]);
    printf("%%d %%d\n", logs, bad);
    hos_main_build_id[0] = '0'; calls = 0;                                             /* another build: no call */
    world(1, 0, 0, 0, 0); printf("%%d %%d %%d\n", make(0x6d47deabu), unloads, calls);
    return 0;
}
"""


@unittest.skipUnless(compiler(), "no C compiler")
class V4GuardCTest(unittest.TestCase):
    def test_frees_his_closed_screens_only(self):
        g = load()
        c = added(v4_text(), "host/coop_bridge.c")
        d = tempfile.mkdtemp(prefix="charsel_free_v4_")
        try:
            src = os.path.join(d, "t.c")
            exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
            with open(src, "w", encoding="utf-8") as f:
                f.write(HARNESS_V4 % (g.BUILD_ID, c))
            subprocess.run([compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror", "-o", exe, src], check=True)
            out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split()
        finally:
            shutil.rmtree(d, ignore_errors=True)
        # as v3's harness: closed -> freed, both -> both, opened/pending/closing/his own/none -> nothing; 1 log; no wrong
        # call. Another build: registers as given, no unload, no game call.
        self.assertEqual(out, ["1", "1", "1", "1", "2", "0", "0", "0", "0", "1", "0", "1", "0", "1", "0", "0"])


if __name__ == "__main__":
    unittest.main()
