"""Every function our Longshot patches' lift-time hook texts call must exist in the lifted C they are spliced into.

The C text a patch's nx2/*.py puts into lifter.after (or any other hook of the lift) lands inside a lifted guest function
in gen/code_NNN.c, whose only include is a64.h (Longshot's runtime header, nx2/rtgen.py): it gives A64_PTR / A64_MARK
for guest memory and nothing else of ours. Those files are compiled with -Wno-everything, so a call to a name the TU
does not have (an implicit declaration) compiles and only the game's link fails, long after CI: release-0133's first
text of patch 0074 called rd32()/wr32() (file-static helpers of host/prompts.c, zs.c, restbl.c, oot_sprint.c, not
visible there): "ld.lld: error: undefined symbol: rd32 / wr32" in the kit's game build (2026-12-05). CI has no game, so
it never lifts or links it; this test reads the patches alone.

The rule: a name called in a hook text (a string literal of an added nx2/*.py line holding C) is either declared
`extern` in the same patch's C texts, or one a64.h gives (ALLOWED), or a C keyword / compiler builtin.

    python tools/hookshot/tests/test_lift_hook_names.py
"""
import ast
import io
import os
import re
import tokenize
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
PATCHES = os.path.join(REPO, "hookshot", "patches")

# What the lifted TU has besides externs the text declares: a64.h's guest memory macros (nx2/rtgen.py defines
# A64_PTR and A64_MARK in it; the lifted loads and stores of nx2/insn.py use exactly these), and the functions the same
# a64.h gives every lifted function: nx2/rtgen.py writes it from a64-kit rt/a64.h, which defines recomp_load8/16/32/64
# (A64_INLINE, over A64_PTR) and declares a64_icall (BLR, the indirect call). Longshot's own hook texts call them too
# (nx2/oot_patches.py: recomp_load32), and patch 0087 (Character Select's screens freed) calls a64_icall + recomp_load*.
ALLOWED = {"A64_PTR", "A64_MARK", "recomp_load8", "recomp_load16", "recomp_load32", "recomp_load64", "a64_icall"}
KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "defined", "_Static_assert"}
BUILTIN = re.compile(r"__(atomic|builtin|sync)_\w+$")
CALL = re.compile(r"(?<![\w.>])([A-Za-z_]\w*)\(")
EXTERN = re.compile(r"\bextern\b[^;{}]*?\b([A-Za-z_]\w*)\s*\(")
C_TEXT = re.compile(r"c->|\bextern\b|A64_|;")


def added_strings(patch):
    """{nx2 file: [string literals of its added lines]} of one patch's text."""
    out, cur = {}, None
    for line in patch.splitlines():
        if line.startswith("+++ "):
            path = line[4:].strip()
            path = path[2:] if path.startswith("b/") else path
            cur = path if path.startswith("nx2/") and path.endswith(".py") else None
            continue
        if cur is None or not line.startswith("+"):
            continue
        try:
            for t in tokenize.generate_tokens(io.StringIO(line[1:]).readline):
                if t.type == tokenize.STRING:
                    try:
                        s = ast.literal_eval(t.string)
                    except (ValueError, SyntaxError):
                        continue
                    if isinstance(s, str):
                        out.setdefault(cur, []).append(s)
        except (tokenize.TokenError, IndentationError, SyntaxError):
            continue   # a docstring or comment line (not code): its words are not hook text
    return out


def unknown_calls(patch):
    """Names a patch's hook texts call that the lifted TU does not have: {name: [nx2 files]}."""
    files = added_strings(patch)
    texts = {f: "\n".join(s for s in strs if C_TEXT.search(s)) for f, strs in files.items()}
    declared = set()
    for t in texts.values():
        declared |= set(EXTERN.findall(t))
    bad = {}
    for f, t in texts.items():
        for name in CALL.findall(t):
            if name in declared or name in ALLOWED or name in KEYWORDS or BUILTIN.match(name):
                continue
            bad.setdefault(name, [])
            if f not in bad[name]:
                bad[name].append(f)
    return bad


class LiftHookNamesTest(unittest.TestCase):
    def test_every_patch_calls_only_what_the_lifted_c_has(self):
        names = sorted(n for n in os.listdir(PATCHES) if n.endswith(".patch"))
        self.assertTrue(names)
        bad = {}
        for n in names:
            with open(os.path.join(PATCHES, n), encoding="utf-8") as f:
                u = unknown_calls(f.read())
            if u:
                bad[n] = u
        self.assertEqual(bad, {}, "hook text calls a name the lifted C (a64.h + its own externs) does not have")

    def test_the_hooks_are_seen(self):
        # the scan finds the hook texts at all: patch 0038's bow guard reads guest memory with A64_PTR and declares hos_log
        name = next(n for n in sorted(os.listdir(PATCHES)) if n.startswith("0038-"))
        with open(os.path.join(PATCHES, name), encoding="utf-8") as f:
            strs = [s for v in added_strings(f.read()).values() for s in v]
        text = "\n".join(strs)
        self.assertIn("A64_PTR(", text)
        self.assertIn("hos_log", EXTERN.findall(text))

    def test_release_0133_first_0074_text_is_caught(self):
        # the text that broke the kit's link (2026-12-05): rd32/wr32 are not in the lifted C
        old = ('+++ b/nx2/coop_gauge_lift.py\n'
               '+EVENT = "extern void hos_coop_world_event(uint32_t event, uint64_t a, uint64_t b); "\n'
               '+ON_STACK = ("{ int32_t coop_life = (int32_t)rd32(c->x[29] + 28ULL); " +\n'
               '+            EVENT + "hos_coop_world_event(18u, 0, 0); wr32(c->x[29] + 28ULL, (uint32_t)coop_life); }")\n')
        self.assertEqual(sorted(unknown_calls(old)), ["rd32", "wr32"])

    def test_prose_is_not_hook_text(self):
        p = ('+++ b/nx2/x.py\n'
             '+    print("co-op thing: %d hooks (world hook, events 17 and 18)" % n)\n'
             '+"""A docstring line that mentions rd32(c->x[29]) in words, it\'s prose\n')
        self.assertEqual(unknown_calls(p), {})


if __name__ == "__main__":
    unittest.main()
