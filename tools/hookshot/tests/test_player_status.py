"""Tests for hookshot/patches 0085 (nx2/coop_player_status.py) and patches-v4 0040 (coop.status.* sites, the root of
fix-owner6-nayru-4): another player's Player never writes (or takes) our GameData PlayerStatus. At 11 movk words that make
a PlayerStatus member hash right before its accessor call (NayruTime 0xd59b0d24, 0x56390f26, 0xf1b4a5cc, the request
0x53ce72f8, 0x239a10a3), a Player whose actor ([part + 0x18]) is another player's (named Coop..., or a listed copy or
seat Link: patch 0078's test) gets hash 0, which every accessor does nothing for; our Link gets the movk as shipped.

The test takes the new files out of the patches and runs them alone (no Longshot source, no game): the v3 install rules
with a made-up image and lifter, the checked words decoded (each site is the movk of its member's high half into its
register, the bl after it reaches its accessor, the hash-0 paths return), the v4 sites against the v3 sites (the same
place, the same words, each wired: site_owners, engine.rs, ffi.rs, sites.rs, game_host.h), and, where a C compiler is
found, both trees' C in a small harness: our Link -> the full hash in its register (the other one untouched), a Coop...
actor / a listed copy / a listed seat -> 0, "Coo" / no name / a null part / a null actor -> as shipped.

    python tools/hookshot/tests/test_player_status.py
"""
import os
import re
import shutil
import subprocess
import tempfile
import types
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")
PATCHES_V4 = os.path.join(REPO, "hookshot", "patches-v4")
FILE = "nx2/coop_player_status.py"


def patch_text(folder, prefix):
    name = next(n for n in sorted(os.listdir(folder)) if n.startswith(prefix))
    with open(os.path.join(folder, name), encoding="utf-8") as f:
        return name, f.read()


def file_part(text, path):
    part = text[text.index("diff --git a/%s b/%s" % (path, path)):]
    end = part.find("\ndiff --git", 1)
    return part if end < 0 else part[:end]


def new_file(text, path):
    body = file_part(text, path)
    body = body[body.index("\n@@ ") + 1:]
    return "\n".join(line[1:] for line in body.split("\n")[1:] if line.startswith("+")) + "\n"


def added(text, path):
    return "\n".join(line[1:] for line in file_part(text, path).split("\n")[1:]
                     if line.startswith("+") and not line.startswith("+++"))


def load():
    pname, text = patch_text(PATCHES, "0085-")
    mod = types.ModuleType("coop_player_status")
    exec(compile(new_file(text, FILE), pname, "exec"), mod.__dict__)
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


def movk_lsl16(reg, high):
    return 0x72a00000 | (high << 5) | reg


# accessor wrapper -> (the hash register its cbz tests, its cbz, its tail call, the core, the core's cbz, the core's return,
# the flag path's core, its cbz, its return)
ACCESSORS = {0x44c5d0: (2, 0x44c5f0, 0x44c72c, 0x374a750, 0x374a75c, 0x374a7e0, 0x374a9c0, 0x374a9cc, 0x374aa50),
             0x608a10: (3, 0x608a30, 0x608b70, 0x3744f00, 0x3744f0c, 0x3744f88, 0x3745190, 0x374519c, 0x3745218),
             0x179f70: (3, 0x179f90, 0x17a080, 0x37438c0, 0x37438cc, 0x3743940, 0x3743b30, 0x3743b3c, 0x3743bb0),
             0x607f70: (3, 0x607f90, 0x60809c, 0x37496e0, 0x37496ec, 0x3749760, 0x37499b0, 0x37499bc, 0x3749a30)}
# site -> (its bl, the accessor)
CALLS = {"S1": (0x2e767fc, 0x44c5d0), "S2": (0x2e78010, 0x44c5d0), "S3": (0x2e780bc, 0x44c5d0),
         "S4": (0x2e7203c, 0x607f70), "S5": (0x6083b4, 0x608a10), "S6": (0x608560, 0x44c5d0),
         "S7": (0x60876c, 0x44c5d0), "S8": (0x2e739e4, 0x179f70), "S9": (0x2e76a08, 0x608a10),
         "S10": (0x2e7229c, 0x44c5d0), "S11": (0x2e6fa50, 0x608a10)}
# v4: site name -> v3 site, function (main offset)
V4 = {"coop.status.tickNayru": ("S1", 0x2e73160), "coop.status.startNayru": ("S2", 0x2e77f90),
      "coop.status.stopNayru": ("S3", 0x2e78050), "coop.status.makeNayru": ("S4", 0x2e70950),
      "coop.status.stepFlag": ("S5", 0x6080c0), "coop.status.stepDecay": ("S6", 0x6080c0),
      "coop.status.stepWater": ("S7", 0x6080c0), "coop.status.tickReq": ("S8", 0x2e73160),
      "coop.status.tickReqClear": ("S9", 0x2e73160), "coop.status.makeZero": ("S10", 0x2e70950),
      "coop.status.partFlag": ("S11", 0x2e6f890)}


class InstallTest(unittest.TestCase):
    def setUp(self):
        self.g = load()

    def sites(self):
        return sorted(self.g.MAIN + s[1] for s in self.g.SITES)

    def test_all_go_in(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 11)
        self.assertEqual(sorted(lifter.unless), self.sites())
        for name, site, hash_, h, p, member in self.g.SITES:
            cond, instead = lifter.unless[self.g.MAIN + site]
            self.assertEqual(cond, "c->x[%d] >= 0x100000ULL" % p, name)
            self.assertIn("A64_PTR(c->x[%d] + 0x18)" % p, instead, name)
            self.assertIn("c->x[%d] = 0;" % h, instead, name)
            self.assertIn("0x%08xu" % (hash_ & 0xffff0000), instead, name)   # else: the movk as shipped
            self.assertIn("PlayerStatus.%s " % member, instead, name)
            self.assertNotIn("goto", instead)
            self.assertNotIn("c->x[21]", instead, name)   # (x21 is reloaded in the Player update: never the actor here)

    def test_same_build_and_test_as_0078(self):
        _, text = patch_text(PATCHES, "0078-")
        pos = types.ModuleType("coop_player_pos")
        exec(compile(new_file(text, "nx2/coop_player_pos.py"), "0078", "exec"), pos.__dict__)
        self.assertEqual((self.g.BUILD_ID, self.g.MAIN, self.g.NULL_BELOW), (pos.BUILD_ID, pos.MAIN, pos.NULL_BELOW))
        _, ours = self.g.text(*self.g.SITES[0][2:])
        _, theirs = pos.text()
        for part in ("+ 0x260)", "+ 0x270)", "coop_s[3] == 'p'", "hos_coop_native_copy(coop_t) || hos_coop_seat_link(coop_t)"):
            self.assertIn(part, ours)
            self.assertIn(part, theirs)

    def test_no_site_of_0078_or_0080(self):
        taken = {0x608220, 0x60827c, 0x6082c4}
        self.assertFalse(taken & {s[1] for s in self.g.SITES})

    def test_other_build_left_out(self):
        lifter = Lifter()
        self.assertEqual(self.g.install(lifter, image_of(self.g), "0" * 40), 0)
        self.assertEqual(self.g.install(lifter, image_of(self.g), None), 0)
        self.assertEqual(lifter.unless, {})

    def test_a_differing_or_unreadable_word_leaves_all_out(self):
        for off, _ in self.g.WORDS:
            img = image_of(self.g)
            img.words[self.g.MAIN + off] ^= 1
            lifter = Lifter()
            self.assertEqual(self.g.install(lifter, img, self.g.BUILD_ID), 0, hex(off))
            self.assertEqual(lifter.unless, {})
            del img.words[self.g.MAIN + off]
            self.assertEqual(self.g.install(Lifter(), img, self.g.BUILD_ID), 0, hex(off))

    def test_a_guarded_site_is_left_out_alone(self):
        for pc in self.sites():
            lifter = Lifter()
            lifter.unless[pc] = ("x", "y")
            self.assertEqual(self.g.install(lifter, image_of(self.g), self.g.BUILD_ID), 10)
            self.assertEqual(lifter.unless[pc], ("x", "y"))
            self.assertEqual(len(lifter.unless), 11)


class WordsTest(unittest.TestCase):
    def setUp(self):
        self.g = load()
        self.w = dict(self.g.WORDS)

    def test_eleven_sites_with_their_words(self):
        self.assertEqual([s[0] for s in self.g.SITES], ["S%d" % i for i in range(1, 12)])
        self.assertEqual(len(self.w), len(self.g.WORDS))   # (no offset twice)
        for name, site, hash_, h, p, _ in self.g.SITES:
            self.assertIn(h, (2, 3), name)
            self.assertIn(p, (19, 20), name)
            self.assertEqual(self.w[site], movk_lsl16(h, hash_ >> 16), name)
            self.assertIn(site - 4, self.w, name)

    def test_each_bl_reaches_its_accessor_with_nothing_on_the_hash_between(self):
        for name, site, hash_, h, p, _ in self.g.SITES:
            bl, acc = CALLS[name]
            self.assertEqual(self.w[bl] >> 26, 0x25, name)
            self.assertEqual(branch_target(bl, self.w[bl]), acc, name)
            self.assertEqual(ACCESSORS[acc][0], h, name)   # the accessor's cbz tests this site's register
            for pc in range(site + 4, bl, 4):
                if pc in self.w:
                    self.assertNotEqual(self.w[pc] & 0x1f, h, "%s: main+%#x may write w%d" % (name, pc, h))

    def test_hash_0_reaches_only_returns(self):
        for acc, (h, cbz, tail, core, ccbz, ret, flag, fcbz, fret) in ACCESSORS.items():
            w = self.w
            self.assertEqual(w[cbz] & 0xff00001f, 0x34000000 | h, hex(acc))
            self.assertEqual(w[tail] >> 26, 0x05, hex(acc))                              # b (a tail call)
            self.assertEqual(branch_target(tail, w[tail]), core, hex(acc))
            self.assertEqual(w[ccbz] & 0xff00001f, 0x34000000 | h, hex(acc))
            self.assertEqual(cbz_target(ccbz, w[ccbz]), ret, hex(acc))
            self.assertEqual(w[ccbz - 4], 0x2a1f03e8, hex(acc))                         # mov w8, wzr
            self.assertEqual(w[ret], 0x2a0803e0, hex(acc))                              # mov w0, w8: returns 0
            self.assertEqual(w[fcbz] & 0xff00001f, 0x34000000 | h, hex(acc))
            self.assertEqual(cbz_target(fcbz, w[fcbz]), fret, hex(acc))
            self.assertEqual(w[fcbz - 4], 0x2a1f03e8, hex(acc))
            self.assertEqual(w[fret], 0x2a0803e0, hex(acc))
            self.assertEqual(fcbz - flag, ccbz - core)

    def test_the_part_registers(self):
        w = self.w
        for off, reg in ((0x2e73194, 19), (0x2e77fac, 19), (0x2e78070, 19), (0x2e7098c, 20), (0x6080f0, 19),
                         (0x2e6f8b4, 19)):
            self.assertEqual(w[off], 0xaa0003e0 | reg, hex(off))                        # mov x<reg>, x0

    def test_the_getters_out_values_are_0_first(self):
        w = self.w
        self.assertEqual(w[0x2e71f90], 0xb81fc3bf)                                      # stur wzr, [x29, #-4] (S4)
        self.assertEqual(w[0x2e72034], 0x910103e2)                                      # add x2, sp, #0x40
        self.assertEqual(w[0x2e739d8], 0x390053ff)                                      # strb wzr, [sp, #0x14] (S8)
        self.assertEqual(w[0x2e739e8] & 0x7f00001f, 0x36000000)                         # tbz w0: false skips
        self.assertEqual(branch_target(0x2e739e8, w[0x2e739e8] >> 5, 14), 0x2e739f4)


class HooksTest(unittest.TestCase):
    def test_coop_hooks_installs_it_after_0080(self):
        _, text = patch_text(PATCHES, "0085-")
        self.assertIn("     coop_player_slot.install(lifter, img, build_id)\n+    import coop_player_status", text)
        self.assertIn("+    coop_player_status.install(lifter, img, build_id)", text)

    def test_only_nx2_files(self):
        _, text = patch_text(PATCHES, "0085-")
        files = [line.split(" b/")[-1] for line in text.splitlines() if line.startswith("diff --git ")]
        self.assertEqual(files, ["nx2/coop_hooks.py", FILE])


def v4_sites():
    _, text = patch_text(PATCHES_V4, "0040-")
    toml = added(text, "game/sites/sites.toml")
    out = {}
    for block in toml.split("[[site]]")[1:]:
        kv = dict(re.findall(r'^(\w+) = "?([^"\n#]*?)"?\s*(?:#.*)?$', block, re.M))
        fn = re.search(r'fn = "f_([0-9a-f]+)"', block).group(1)
        kv["args"] = re.search(r'^args = \[(.*)\]', block, re.M).group(1)
        out[kv["name"]] = dict(kv, fn=int(fn, 16))
    return text, out


class V4Test(unittest.TestCase):
    def setUp(self):
        self.g = load()
        self.text, self.sites = v4_sites()
        self.by = {s[0]: s for s in self.g.SITES}
        self.w = dict(self.g.WORDS)

    def test_the_same_places_and_words_as_v3(self):
        self.assertEqual(sorted(self.sites), sorted(V4))
        for name, s in self.sites.items():
            v3, fn = V4[name]
            _, site, hash_, h, p, _ = self.by[v3]
            self.assertEqual(s["fn"], self.g.MAIN + fn, name)
            off, soff = int(s["offset"], 16), int(s["signature_offset"], 16)
            self.assertEqual(fn + off, site, name)
            self.assertEqual((s["shape"], s["at"], s["thread"]), ("data", "replace", "worker"), name)
            self.assertEqual(s["args"].strip("[]\""), "x%d:ptr:part" % p, name)
            sig = [int(x, 16) for x in s["signature"].split()]
            self.assertEqual(soff % 4, 0, name)
            at = (off - soff) // 4
            self.assertEqual(sig[at], movk_lsl16(h, hash_ >> 16), name)       # the site's own word
            self.assertEqual(sig[at - 1], self.w[site - 4], name)             # the word before: v3 checks it too
            for i, word in enumerate(sig):
                pc = fn + soff + 4 * i
                if pc in self.w:
                    self.assertEqual(word, self.w[pc], "%s main+%#x" % (name, pc))

    def test_no_clash_with_other_v4_sites_in_those_functions(self):
        mine = {(s["fn"], int(s["offset"], 16)) for s in self.sites.values()}
        self.assertEqual(len(mine), 11)
        for n in sorted(os.listdir(PATCHES_V4)):
            if n.startswith("0040-") or not n.endswith(".patch"):
                continue
            with open(os.path.join(PATCHES_V4, n), encoding="utf-8") as f:
                t = f.read()
            for fn, off in re.findall(r'offset = (0x[0-9a-f]+)\s*\nat = "[a-z]+"\s*\nbuilds\.e0f3ccfa = \{ fn = "f_([0-9a-f]+)"', t):
                self.assertNotIn((int(off, 16), int(fn, 16)), {(o, f) for f, o in mine}, n)

    def test_wired(self):
        t = self.text
        owners = added(t, "builder/crates/sites/tests/site_owners.txt")
        engine = added(t, "game/crates/game-core/src/engine.rs")
        ffi = added(t, "game/crates/host-sys/src/ffi.rs")
        rs = added(t, "game/crates/host-sys/src/sites.rs")
        header = added(t, "host/game_host.h")
        c = added(t, "host/coop_bridge.c")
        for name, s in self.sites.items():
            eng = s["engine"]
            short = eng[len("hos_coop_site_status_"):]
            self.assertIn("%s\tcore" % name, owners)
            self.assertIn('site: "%s"' % name, engine)
            self.assertIn("host_sys::sites::coop_status_%s()" % short, engine)
            self.assertIn("pub fn %s(c: *mut Ctx) -> c_int;" % eng, ffi)
            self.assertIn("coop_status_%s => %s;" % (short, eng), rs)
            self.assertIn("int %s(Ctx *c);" % eng, header)
            self.assertIn("int %s(Ctx *c) {" % eng, c)
        for f in (engine, ffi, rs, header, c):
            for line in f.split("\n"):
                self.assertLessEqual(len(line), 120, line)

    def test_0006s_handlers_unchanged(self):
        self.assertNotIn("\n-", "\n" + file_part(self.text, "host/coop_bridge.c").split("\n@@", 1)[1])


HARNESS_HEAD = r"""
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
static void put64(uint32_t a, uint64_t v) { memcpy(A64_PTR(a), &v, 8); }
"""

OTHER_PLAYER = r"""
static int other_player(uint64_t a, int *named) {
    *named = 0;
    if (a < 0x100000) return 0;
    uint64_t n, t;
    memcpy(&n, A64_PTR(a + 0x260), sizeof n);
    memcpy(&t, A64_PTR(a + 0x270), sizeof t);
    const unsigned char *s = n >= 0x100000 ? (const unsigned char *)A64_PTR(n) : NULL;
    *named = s && s[0] == 'C' && s[1] == 'o' && s[2] == 'o' && s[3] == 'p';
    return *named || (t >= 0x100000 && (hos_coop_native_copy(t) || hos_coop_seat_link(t)));
}
"""

HARNESS_MAIN = r"""
int main(void) {
    strcpy((char *)A64_PTR(0x230000), "Player_Child");
    strcpy((char *)A64_PTR(0x231001), "CoopNative_Adult_Pvp");   /* (not 8-aligned) */
    strcpy((char *)A64_PTR(0x232000), "Coo");
    put64(0x200000 + 0x18, 0x210000);     /* the part's actor */
    put64(0x210000 + 0x260, 0x230000);    /* our Link's name */
    put64(0x210000 + 0x270, 0x220000);    /* its component table */
    for (int s = 0; s < NSITES; s++) {
        for (int k = 0; k < 8; k++) {
            Ctx c; memset(&c, 0, sizeof c);
            listed = seat = 0;
            put64(0x200000 + 0x18, 0x210000);
            put64(0x210000 + 0x260, 0x230000);
            c.x[PART[s]] = 0x200000;
            if (k == 1) listed = 0x220000;                          /* a listed copy */
            if (k == 2) seat = 0x220000;                            /* a seat's Link */
            if (k == 3) put64(0x210000 + 0x260, 0x231001);          /* a pack's real Player, in no list yet */
            if (k == 4) put64(0x210000 + 0x260, 0x232000);          /* a shorter name */
            if (k == 5) put64(0x210000 + 0x260, 0);                 /* no name, no list */
            if (k == 6) c.x[PART[s]] = 0x10;                        /* a null part */
            if (k == 7) put64(0x200000 + 0x18, 0x10);               /* a null actor */
            c.x[HREG[s]] = 0xdead0000u | LOW[s];                    /* the movz before (junk above it) */
            c.x[5 - HREG[s]] = 0x5a5a5a5a5a5aULL;                   /* the other hash register: untouched */
            RUN(s, &c);
            printf("%llx/%llx ", (unsigned long long)c.x[HREG[s]], (unsigned long long)c.x[5 - HREG[s]]);
        }
        printf("\n");
    }
    printf("%d\n", logged);
    return 0;
}
"""


def find_cc():
    for name in ("cc", "gcc", "clang"):
        p = shutil.which(name)
        if p:
            return p
    return None


def compile_run(src_text, prefix):
    cc = find_cc()
    d = tempfile.mkdtemp(prefix=prefix)
    try:
        src = os.path.join(d, "t.c")
        exe = os.path.join(d, "t.exe" if os.name == "nt" else "t")
        with open(src, "w", encoding="utf-8") as f:
            f.write(src_text)
        subprocess.run([cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-o", exe, src], check=True)
        return subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split("\n")
    finally:
        shutil.rmtree(d, ignore_errors=True)


def tables(g):
    return ("#define NSITES %d\nstatic const int HREG[] = {%s};\nstatic const int PART[] = {%s};\n"
            "static const unsigned LOW[] = {%s};\n" % (
                len(g.SITES), ", ".join(str(s[3]) for s in g.SITES), ", ".join(str(s[4]) for s in g.SITES),
                ", ".join("0x%xu" % (s[2] & 0xffff) for s in g.SITES)))


@unittest.skipUnless(find_cc(), "no C compiler")
class GuardCTest(unittest.TestCase):
    def check(self, out, g):
        lines = [line.split() for line in out if line.strip()]
        self.assertEqual(len(lines), len(g.SITES) + 1)
        for (name, _, hash_, _, _, _), got in zip(g.SITES, lines):
            full, zero, other = "%x" % hash_, "0", "5a5a5a5a5a5a"
            ship = "%s/%s" % (full, other)
            skip = "%s/%s" % (zero, other)
            # ours, listed copy, seat, Coop... name, "Coo", no name, null part, null actor
            self.assertEqual(got, [ship, skip, skip, skip, ship, ship, ship, ship], name)
        self.assertEqual(lines[-1], [str(min(3, 4) * len(g.SITES))])   # each site logged 3 times here (at most 4)

    def test_v3_texts(self):
        g = load()
        fns = []
        for i, (name, site, hash_, h, p, member) in enumerate(g.SITES):
            cond, instead = g.text(hash_, h, p, member)
            fns.append("static void run%d(Ctx *c) { if (%s) { %s } else { c->x[%d] = (uint64_t)(((uint32_t)c->x[%d] "
                       "& 0xffffu) | 0x%08xu); } }\n" % (i, cond, instead, h, h, hash_ & 0xffff0000))
        run = "static void RUN(int s, Ctx *c) { switch (s) { %s } }\n" % " ".join(
            "case %d: run%d(c); break;" % (i, i) for i in range(len(g.SITES)))
        self.check(compile_run(HARNESS_HEAD + tables(g) + "".join(fns) + run + HARNESS_MAIN, "player_status_"), g)

    def test_v4_handlers(self):
        g = load()
        _, sites = v4_sites()
        by_v3 = {V4[n][0]: s["engine"] for n, s in sites.items()}
        _, t16 = patch_text(PATCHES_V4, "0016-")
        _, t06 = patch_text(PATCHES_V4, "0006-")
        c16 = added(t16, "host/coop_bridge.c") + "\n" + added(t06, "host/coop_bridge.c")
        for line in OTHER_PLAYER.strip().split("\n"):
            self.assertIn(line, c16)   # (the harness's copy is patches-v4 0006's other_player as 0016 left it)
        other = OTHER_PLAYER
        _, t40 = patch_text(PATCHES_V4, "0040-")
        ours = added(t40, "host/coop_bridge.c")
        run = "static void RUN(int s, Ctx *c) { switch (s) { %s } }\n" % " ".join(
            "case %d: %s(c); break;" % (i, by_v3[s[0]]) for i, s in enumerate(g.SITES))
        src = (HARNESS_HEAD + "int hos_coop_seat_link(uint64_t table);\n" + other + ours + "\n" + tables(g)
               + "".join("int %s(Ctx *c);\n" % e for e in by_v3.values()) + run + HARNESS_MAIN)
        self.check(compile_run(src, "player_status_v4_"), g)


if __name__ == "__main__":
    unittest.main()
