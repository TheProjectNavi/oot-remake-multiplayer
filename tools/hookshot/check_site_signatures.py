"""Check the hook site table's signatures against a real game's main, before a kit is built (fix-title-step-sig).

Longshot's builder stops when a site's signature is not found exactly once in main's code (sites/src/resolve.rs). A
signature that is unique in our heads but not in the player's game (coop.title.step, 2 words, in 4 functions) is only
seen when a player builds. This runs the same search locally on the code a builder already read:

  python tools/hookshot/check_site_signatures.py [--work DIR] [--patches DIR] [--sites sites.toml ...] [--ips FILE ...]

--work: a Longshot builder work dir (image/image.bin + image.json); default the newest under
  %LOCALAPPDATA%/Longshot/cache/longshot-builder/work (any build of the game, even a failed one, leaves it).
--patches: the [[site]] blocks our patches add to game/sites/sites.toml (default hookshot/patches-v4).
--sites: a whole sites.toml too (e.g. a Longshot tree with the patches applied: checks Longshot's own sites as well).
--ips: an ExeFS IPS/IPS32 mod (e.g. the profile's coop-puppet one); every site is checked without it and with each.
Each signature: found exactly once, its function (entry = hit - signature_offset) the table's builds.<id>.fn when
given, its guards matching. Sites without a signature (found with the lift) are counted, not checked.
Game bytes are read where they are and never copied; this is a local check, not a CI one. Exit 1 on any problem.
"""

import argparse
import glob
import json
import os
import struct
import sys

try:
    import tomllib
except ImportError:  # Python < 3.11
    tomllib = None

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))


def parse_sig(text):
    """[(value, mask)] for Longshot's signature syntax: 8 hex digits a word, ? a masked nibble, or value/mask."""
    out = []
    for w in text.split():
        if "/" in w:
            v, m = w.split("/")
            out.append((int(v, 16), int(m, 16)))
            continue
        if len(w) != 8:
            raise ValueError(f"{w!r} is not a word")
        v = m = 0
        for c in w:
            v, m = v << 4, m << 4
            if c != "?":
                v, m = v | int(c, 16), m | 0xF
        out.append((v, m))
    if not any(m == 0xFFFFFFFF for _, m in out):
        raise ValueError(f"{text!r}: no word is unmasked")
    return out


def matches_at(code, i, sig):
    return 0 <= i and i + len(sig) <= len(code) and all(code[i + t] & m == v for t, (v, m) in enumerate(sig))


def find(code, sig):
    """Word indexes where sig matches (on the 4-byte grid, as Longshot's search)."""
    k = next(i for i, (_, m) in enumerate(sig) if m == 0xFFFFFFFF)
    anchor, hits, start = sig[k][0], [], 0
    while True:
        try:
            i = code.index(anchor, start)
        except ValueError:
            return hits
        start = i + 1
        if matches_at(code, i - k, sig):
            hits.append(i - k)


def load_ips(path):
    """[(file offset, bytes)] of an IPS or IPS32 patch."""
    data = open(path, "rb").read()
    if data[:5] == b"IPS32":
        width, end = 4, b"EEOF"
    elif data[:5] == b"PATCH":
        width, end = 3, b"EOF"
    else:
        raise ValueError(f"{path}: not an IPS patch")
    p, recs = 5, []
    while data[p:p + width] != end:
        off = int.from_bytes(data[p:p + width], "big")
        size = int.from_bytes(data[p + width:p + width + 2], "big")
        p += width + 2
        if size == 0:
            n = int.from_bytes(data[p:p + 2], "big")
            recs.append((off, data[p + 2:p + 3] * n))
            p += 3
        else:
            recs.append((off, data[p:p + size]))
            p += size
    return recs


def sites_from_patches(patch_dir):
    """The [[site]] blocks the patches add to game/sites/sites.toml, as TOML text."""
    chunks = []
    for path in sorted(glob.glob(os.path.join(patch_dir, "*.patch"))):
        in_sites, run = False, []
        for line in open(path, encoding="utf-8").read().splitlines():
            if line.startswith("diff --git "):
                in_sites = line.endswith("game/sites/sites.toml")
                continue
            if not in_sites or line.startswith("+++"):
                continue
            if line.startswith("+"):
                run.append(line[1:])
            else:
                chunks.append(run)
                run = []
        chunks.append(run)
    text = []
    for run in chunks:
        keep = False
        for line in run:
            if line.strip() == "[[site]]":
                keep = True
            elif line.startswith("[") and not line.startswith("[[site]]"):
                keep = False
            if keep:
                text.append(line)
    return "\n".join(text) + "\n"


def load_main(work):
    """(main's .text as words, its address, the image bytes, main's image offset, the build key) from a work dir."""
    info = json.load(open(os.path.join(work, "image", "image.json"), encoding="utf-8"))
    main = next(m for m in info["modules"] if m["name"] == "main")
    text = next(s for s in main["segments"] if s["name"] == ".text")
    image = open(os.path.join(work, "image", "image.bin"), "rb").read()
    return image, info["base"], main["base"], text["addr"], text["size"], main["build_id"][:8]


def words(image, start, size):
    return list(struct.unpack_from("<%dI" % (size // 4), image, start))


def check(sites, code, text_addr, build):
    """Problems of each signed site in this code, and how many sites have no signature."""
    bad, unsigned = [], 0
    for s in sites:
        if "signature" not in s:
            unsigned += 1
            continue
        name = s.get("name", "?")
        hits = find(code, parse_sig(s["signature"]))
        if len(hits) != 1:
            where = ", ".join(hex(text_addr + 4 * h) for h in hits[:8])
            bad.append(f"{name}: found {len(hits)} times" + (f" ({where})" if hits else ""))
            continue
        entry = text_addr + 4 * hits[0] - s.get("signature_offset", 0)
        fn = (s.get("builds", {}).get(build) or {}).get("fn")
        if fn and int(fn[2:], 16) != entry:
            bad.append(f"{name}: found in f_{entry:08x}, the table says {fn}")
        for g in s.get("guards", []):
            if not matches_at(code, (entry + g["offset"] - text_addr) // 4, parse_sig(g["signature"])):
                bad.append(f"{name}: its guard at +{g['offset']:#x} differs")
    return bad, unsigned


def newest_work():
    root = os.path.join(os.environ.get("LOCALAPPDATA", ""), "Longshot", "cache", "longshot-builder", "work")
    dirs = [d for d in glob.glob(os.path.join(root, "*")) if os.path.isfile(os.path.join(d, "image", "image.bin"))]
    return max(dirs, key=os.path.getmtime) if dirs else None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--work", default=None)
    ap.add_argument("--patches", default=os.path.join(REPO, "hookshot", "patches-v4"))
    ap.add_argument("--sites", action="append", default=[])
    ap.add_argument("--ips", action="append", default=[])
    a = ap.parse_args(argv)
    if tomllib is None:
        print("needs Python 3.11+ (tomllib)")
        return 2
    work = a.work or newest_work()
    if not work:
        print("no builder work dir: build the game once with Longshot, or pass --work")
        return 2
    sites = tomllib.loads(sites_from_patches(a.patches)).get("site", []) if a.patches else []
    for path in a.sites:
        sites += tomllib.load(open(path, "rb")).get("site", [])
    image, base, main_base, text_addr, text_size, build = load_main(work)
    variants = [("no ExeFS mod", image)]
    for path in a.ips:
        patched = bytearray(image)
        for off, data in load_ips(path):
            at = main_base - base + off - 0x100  # (an ExeFS IPS counts from the NSO header, 0x100 bytes)
            patched[at:at + len(data)] = data
        variants.append((os.path.basename(path), bytes(patched)))
    failed = False
    for label, img in variants:
        bad, unsigned = check(sites, words(img, text_addr - base, text_size), text_addr, build)
        print(f"{label}: {len(sites) - unsigned} signed sites, {len(bad)} problems ({unsigned} found with the lift, not checked)")
        for line in bad:
            print("  " + line)
        failed |= bool(bad)
    print(f"build {build}, work {work}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
