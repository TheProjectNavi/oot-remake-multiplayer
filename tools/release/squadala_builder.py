"""The Squadala builder's release files (design-longshot4-install, phase I2): what CI's squadala-builder workflow runs
around Longshot's own packaging, and the rules the kit's installer (scripts/longshot-delta.ps1) keeps the same way.

The Squadala builder is Longshot's own release program (longshot-builder) made from hookshot/PIN-v4's commit with
hookshot/patches-v4 applied, packaged as Longshot's release job packages it (longshot-packager release sources
--reuse, then attach: Longshot's docs/dev/reference/releases.md), so every pack member our patches do not change is
the stock release's bytes. A player who has the stock program gets only a zstd delta from it.

    python -I tools/release/squadala_builder.py bases --pin hookshot/PIN-v4 [--platform P]
    python -I tools/release/squadala_builder.py fetch-base --pin hookshot/PIN-v4 --platform P --out DIR [--all]
    python -I tools/release/squadala_builder.py pack FILE --out PACK
    python -I tools/release/squadala_builder.py check-zstd PACK [--zstd ZSTD]
    python -I tools/release/squadala_builder.py released FILE --sha256 HEX --out OUT
    python -I tools/release/squadala_builder.py windowed IN --out OUT
    python -I tools/release/squadala_builder.py delta --base B --full F --out D [--zstd ZSTD]
    python -I tools/release/squadala_builder.py apply --base B --delta D --sha256 HEX --out O [--zstd ZSTD]
    python -I tools/release/squadala_builder.py manifest --pin hookshot/PIN-v4 --version V --platform P --full F
                                                     --deltas DIR --release-url URL --out JSON
    python -I tools/release/squadala_builder.py release-action --assets JSON [--list JSON]
    python -I tools/release/squadala_builder.py zstd-pin --pin hookshot/PIN-v4 [--platform windows-x64]
    python -I tools/release/squadala_builder.py shaders --from STOCK_TREE --to CHECKOUT

- `bases`: PIN-v4's bases= list (the Longshot releases a delta is made from), one `<platform> <tag> <sha256> <file>`
  a line.
- `fetch-base`: a base's full file from Longshot's forge (its CDN first, as Longshot's own fetch asks), checked by
  PIN-v4's SHA-256; the first base of the platform (the one the build reuses), or every one with --all.
- `pack`: the pack a release program carries, cut from its end (Longshot's build-driver sources.rs trailer), its
  SHA-256 checked: what `release sources --reuse` takes unchanged members from.
- `check-zstd`: whether this PC's zstd is the one the base's pack was made with (a member's reuse key is the SHA-256
  of the zstd program's -V and of its raw bytes, sources.rs member_key): with another zstd no member is reused and the
  delta is large, so CI stops here and says which zstd it needs.
- `released`: a program as released: a Windows program made windowed (PE subsystem 2) back to the console one (3)
  when that is what gives --sha256 (Longshot's release crate install.rs as_released); exit 1 when neither does.
- `windowed`: a Windows program made windowed (subsystem 2), as Longshot's fetch installs it (release::swap::windowed).
- `delta`: `zstd --patch-from=<base> --long=31 -19`, then decoded again (`zstd -d --long=31 --patch-from`) and
  compared with the full file whole.
- `apply`: what the installer does: the delta decoded on the base, its SHA-256 checked against --sha256; with --zstd
  the kit's own zstd (CI's check that the kit decodes what CI encoded).
- `manifest`: squadala-builders.json, the kit's one list of what it may download: per platform the full file's
  name, size and SHA-256 and, per base SHA-256 (PIN-v4's bases=), the delta's. A platform already in --out is kept.
- `release-action`: what the tag's run may do with its release (never replace a file of it): prints `upload` (no builder
  file there) or `keep` (the whole set its own squadala-builders.json names, sizes and SHA-256 equal); else exit 1.
- `zstd-pin`: PIN-v4's zstd line for a platform as `<url> <sha256> <path in zip>`.
- `shaders`: the base release's compiled shaders (gen/shaders/ and every `out` its STAMP names, from the stock pack
  unpacked) into the checkout, which tracks none of them (build-driver sources.rs generated_shaders): patches-v4 change
  no shader source, so these are the bytes compiling them again gives (a changed source fails the build loudly:
  shaders_out_of_date), and the pack's tree/gen member stays the stock one.

Python's standard library only; exit status 0 done, 1 failed, 2 a command line it does not take.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request

# Longshot's build-driver sources.rs: the trailer a release program ends with, and a member's reuse key.
TRAILER_MAGIC = b"LSPKEND\n"
TRAILER_VERSION = 1
TRAILER_LEN = 64
PACK_MAGIC = b"LSPAK02\n"
KEY_FRAME_MAGIC = 0x184D2A5E
KEY_FRAME_LEN = 40
MEMBER_ZSTD = ["-19", "-T1", "-q", "-c", "--check"]
RSYNCABLE_MEMBER = "tree/longshot-rs"
RSYNCABLE_ZSTD = ["--rsyncable", "-B256KB"]

# The delta's zstd arguments: --long=31 lets a match reach the whole base (Longshot's full file is ~160 MB); a delta
# made with it is refused by a decoder not given --long=31 too (design-longshot4-install I2).
DELTA_ENCODE = ["-19", "--long=31", "-q", "-f"]
DELTA_DECODE = ["-d", "--long=31", "-q", "-f"]

PLATFORMS = ("windows-x64", "linux-x64")
FORGE_FILES = ("https://git-cdn.magicbean.dev/MagicBeanDev/Longshot/releases/download/",
               "https://git.magicbean.dev/MagicBeanDev/Longshot/releases/download/")


class Fail(Exception):
    pass


def sha256_bytes(b):
    return hashlib.sha256(b).hexdigest()


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def read_pin(path):
    """PIN-v4 as a dict of its key=value lines (comments and blank lines skipped)."""
    pin = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            k, v = line.split("=", 1)
            pin[k.strip()] = v.strip()
    return pin


def release_file(tag, platform):
    """Longshot's name for a release's full file (releases.md: the release files' names)."""
    if platform not in PLATFORMS:
        raise Fail("unknown platform %s" % platform)
    return "longshot-builder-%s-%s%s" % (tag, platform, ".exe" if platform == "windows-x64" else "")


def bases(pin, platform=None):
    """PIN-v4's bases=: [(platform, tag, sha256, file)], in the pin's order."""
    out = []
    for item in pin.get("bases", "").split():
        parts = item.split("/")
        if len(parts) != 3 or parts[0] not in PLATFORMS or len(parts[2]) != 64:
            raise Fail("PIN-v4 bases=: %r is not <platform>/<tag>/<sha256>" % item)
        try:
            int(parts[2], 16)
        except ValueError:
            raise Fail("PIN-v4 bases=: %r: the SHA-256 is not hex" % item)
        if platform is None or parts[0] == platform:
            out.append((parts[0], parts[1], parts[2].lower(), release_file(parts[1], parts[0])))
    if not out:
        raise Fail("PIN-v4 has no base for %s" % (platform or "any platform"))
    tag = pin.get("tag")
    first = {}
    for b in out:
        first.setdefault(b[0], b)
    for p, b in first.items():
        if tag and b[1] != tag:
            raise Fail("PIN-v4: the first %s base is %s, not tag=%s (the build reuses its pack)" % (p, b[1], tag))
    return out


def zstd_pin(pin, platform="windows-x64"):
    v = pin.get("zstd-" + platform, "").split()
    if len(v) != 4 or v[1] != "sha256" or len(v[2]) != 64:
        raise Fail("PIN-v4 has no zstd-%s=<url> sha256 <hex> <path in zip>" % platform)
    return v[0], v[2].lower(), v[3]


# ---- the pack a release program carries ----

def carried_pack(data):
    """The pack at the end of a release program's bytes, its SHA-256 checked (sources.rs: trailer, find_pack)."""
    if len(data) < TRAILER_LEN or data[-TRAILER_LEN:][:8] != TRAILER_MAGIC:
        raise Fail("no pack trailer: not a Longshot release program")
    t = data[-TRAILER_LEN:]
    (version,) = struct.unpack_from("<I", t, 8)
    if version != TRAILER_VERSION:
        raise Fail("pack trailer version %d, not %d" % (version, TRAILER_VERSION))
    off, ln = struct.unpack_from("<QQ", t, 16)
    if off + ln != len(data) - TRAILER_LEN:
        raise Fail("the pack does not end where the trailer starts")
    pack = data[off:off + ln]
    if hashlib.sha256(pack).digest() != t[32:64]:
        raise Fail("the pack's SHA-256 is not the trailer's (a damaged file)")
    if pack[:8] != PACK_MAGIC:
        raise Fail("the pack's magic is %r, not %r" % (pack[:8], PACK_MAGIC))
    return pack


def pack_members(pack):
    """[(name, bytes)] of a pack, in its table's order."""
    (n,) = struct.unpack_from("<I", pack, 8)
    i, out = 12, []
    for _ in range(n):
        (ln,) = struct.unpack_from("<H", pack, i)
        i += 2
        name = pack[i:i + ln].decode("utf-8")
        i += ln
        off, size = struct.unpack_from("<QQ", pack, i)
        i += 16
        digest = pack[i:i + 32]
        i += 32
        body = pack[off:off + size]
        if hashlib.sha256(body).digest() != digest:
            raise Fail("pack member %s: SHA-256 differs from its table" % name)
        out.append((name, body))
    return out


def member_args(name):
    return MEMBER_ZSTD + (RSYNCABLE_ZSTD if name == RSYNCABLE_MEMBER else [])


def member_key(raw, zstd_version, name):
    """sources.rs member_key(raw, member_settings(version, name))."""
    settings = "%s; %s" % (zstd_version, " ".join(member_args(name)))
    h = hashlib.sha256()
    h.update(b"longshot pack member key 1\0")
    h.update(settings.encode("utf-8"))
    h.update(b"\0")
    h.update(hashlib.sha256(raw).digest())
    return h.digest()


def stored_key(body):
    if len(body) < KEY_FRAME_LEN:
        return None
    magic, size = struct.unpack_from("<II", body, len(body) - KEY_FRAME_LEN)
    if magic != KEY_FRAME_MAGIC or size != 32:
        return None
    return body[-32:]


# ---- Windows programs: console <-> windowed (release::swap::set_subsystem) ----

def set_subsystem(exe, to):
    """exe (a bytearray) with its PE subsystem set to `to`; the subsystem it had (2 or 3)."""
    if exe[:2] != b"MZ" or len(exe) < 0x40:
        raise Fail("the Windows program is not a PE image")
    (pe,) = struct.unpack_from("<I", exe, 0x3C)
    if exe[pe:pe + 4] != b"PE\0\0":
        raise Fail("the Windows program is not a PE image")
    optional, subsystem = pe + 24, pe + 24 + 68
    if len(exe) < subsystem + 2:
        raise Fail("the Windows program has no optional header")
    (magic,) = struct.unpack_from("<H", exe, optional)
    if magic not in (0x10B, 0x20B):
        raise Fail("the Windows program has no optional header")
    (was,) = struct.unpack_from("<H", exe, subsystem)
    if was not in (2, 3):
        raise Fail("the Windows program's subsystem is %d, not a console's or a window's" % was)
    struct.pack_into("<H", exe, subsystem, to)
    return was


def as_released(data, sha256):
    """A program's bytes as the full file released (install.rs as_released); Fail when it is not that file."""
    if sha256_bytes(data) == sha256:
        return bytes(data)
    b = bytearray(data)
    try:
        if set_subsystem(b, 3) == 2 and sha256_bytes(b) == sha256:
            return bytes(b)
    except Fail:
        pass
    raise Fail("the program is not the file whose SHA-256 is %s" % sha256)


# ---- zstd ----

def zstd_program(given=None):
    z = given or shutil.which("zstd")
    if not z:
        raise Fail("no zstd program (give --zstd)")
    return z


def zstd_version(z):
    r = subprocess.run([z, "-V"], capture_output=True, text=True)
    v = r.stdout.strip()
    if r.returncode or not v:
        raise Fail("%s -V said no version" % z)
    return v


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        raise Fail("%s: exit %d: %s" % (" ".join(cmd), r.returncode, (r.stderr or r.stdout).strip()[-400:]))


def make_delta(z, base, full, out):
    run([z] + DELTA_ENCODE + ["--patch-from=" + base, full, "-o", out])


def apply_delta(z, base, delta, out):
    run([z] + DELTA_DECODE + ["--patch-from=" + base, delta, "-o", out])


# ---- commands ----

def cmd_bases(a):
    for b in bases(read_pin(a.pin), a.platform):
        print(" ".join(b))


def download(urls, out, sha256):
    last = "no URL"
    for url in urls:
        part = out + ".part"
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "squadala-builder-ci"})
            with urllib.request.urlopen(req, timeout=120) as r, open(part, "wb") as f:
                shutil.copyfileobj(r, f, 1 << 20)
        except OSError as e:
            last = "%s: %s" % (url, e)
            continue
        got = sha256_file(part)
        if got != sha256:
            last = "%s: SHA-256 %s, not %s" % (url, got, sha256)
            os.remove(part)
            continue
        os.replace(part, out)
        return url
    raise Fail("could not download %s (%s)" % (os.path.basename(out), last))


def cmd_fetch_base(a):
    os.makedirs(a.out, exist_ok=True)
    want = bases(read_pin(a.pin), a.platform)
    for platform, tag, sha, name in (want if a.all else want[:1]):
        out = os.path.join(a.out, name)
        if os.path.isfile(out) and sha256_file(out) == sha:
            print(out)
            continue
        download([u + tag + "/" + name for u in FORGE_FILES], out, sha)
        print(out)


def cmd_pack(a):
    with open(a.file, "rb") as f:
        pack = carried_pack(f.read())
    with open(a.out, "wb") as f:
        f.write(pack)
    print("%s: %d bytes, %d members" % (a.out, len(pack), len(pack_members(pack))))


def cmd_check_zstd(a):
    z = zstd_program(a.zstd)
    version = zstd_version(z)
    with open(a.pack, "rb") as f:
        pack = f.read()
    keyed = [(n, b) for n, b in pack_members(pack) if stored_key(b)]
    if not keyed:
        raise Fail("the pack's members carry no reuse key: nothing can be reused")
    name, body = min(keyed, key=lambda m: len(m[1]))
    with tempfile.TemporaryDirectory() as t:
        src, raw = os.path.join(t, "m.zst"), os.path.join(t, "m")
        with open(src, "wb") as f:
            f.write(body)
        run([z, "-d", "-q", "-f", src, "-o", raw])
        with open(raw, "rb") as f:
            data = f.read()
    if member_key(data, version, name) != stored_key(body):
        raise Fail("this zstd (%s) is not the one the base's pack was made with: no member would be reused "
                   "(member %s's key differs); install the zstd the base release used" % (version, name))
    print("zstd %s: the base's members are reusable (checked on %s)" % (version, name))


def cmd_released(a):
    with open(a.file, "rb") as f:
        data = as_released(f.read(), a.sha256.lower())
    with open(a.out, "wb") as f:
        f.write(data)
    print("%s: the released file, sha256 %s" % (a.out, a.sha256.lower()))


def cmd_windowed(a):
    with open(a.file, "rb") as f:
        b = bytearray(f.read())
    set_subsystem(b, 2)
    with open(a.out, "wb") as f:
        f.write(b)
    print(a.out)


def cmd_delta(a):
    z = zstd_program(a.zstd)
    make_delta(z, a.base, a.full, a.out)
    with tempfile.TemporaryDirectory() as t:
        back = os.path.join(t, "full")
        apply_delta(z, a.base, a.out, back)
        if sha256_file(back) != sha256_file(a.full):
            raise Fail("the delta does not decode to the full file")
    print("delta %s: %d bytes (full %d, base %d)" % (a.out, os.path.getsize(a.out), os.path.getsize(a.full),
                                                    os.path.getsize(a.base)))


def cmd_apply(a):
    z = zstd_program(a.zstd)
    part = a.out + ".part"
    apply_delta(z, a.base, a.delta, part)
    got = sha256_file(part)
    if got != a.sha256.lower():
        os.remove(part)
        raise Fail("the delta gave SHA-256 %s, not %s" % (got, a.sha256.lower()))
    os.replace(part, a.out)
    print("%s: sha256 %s" % (a.out, got))


def full_name(version, platform):
    return "squadala-builder-%s-%s%s" % (version, platform, ".exe" if platform == "windows-x64" else "")


def delta_name(version, platform, base_tag):
    return "squadala-builder-%s-%s-from-%s.zst" % (version, platform, base_tag)


def cmd_manifest(a):
    pin = read_pin(a.pin)
    full = {"name": os.path.basename(a.full), "size": os.path.getsize(a.full), "sha256": sha256_file(a.full)}
    if full["name"] != full_name(a.version, a.platform):
        raise Fail("the full file is named %s, not %s" % (full["name"], full_name(a.version, a.platform)))
    deltas = {}
    for platform, tag, sha, _ in bases(pin, a.platform):
        path = os.path.join(a.deltas, delta_name(a.version, platform, tag))
        if not os.path.isfile(path):
            print("::warning::no delta from %s (%s): players with it download the full file" % (tag, path))
            continue
        deltas[sha] = {"base": tag, "name": os.path.basename(path), "size": os.path.getsize(path),
                       "sha256": sha256_file(path)}
    m = {}
    if os.path.isfile(a.out):
        with open(a.out, encoding="utf-8") as f:
            m = json.load(f)
        if m.get("version") != a.version:
            m = {}
    m.update({"v": 1, "version": a.version, "url": a.release_url.rstrip("/") + "/",
              "longshot": {"tag": pin.get("tag", ""), "commit": pin.get("commit", "")},
              "decode": DELTA_DECODE[:2]})
    if a.squadala_ui:
        # (tools/squadala_ui_mod.py --stamp of the mod copied into this build's tree: the kit checks it, owner5b 5a)
        if not re.fullmatch(r"[0-9a-f]{64}", a.squadala_ui):
            raise Fail("--squadala-ui is no SHA-256 (tools/squadala_ui_mod.py --stamp): %r" % a.squadala_ui)
        m["squadala_ui"] = a.squadala_ui
    m.setdefault("platforms", {})[a.platform] = {
        "program": "Longshot.exe" if a.platform == "windows-x64" else "Longshot",
        "full": full, "deltas": deltas}
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(m, f, indent=1, sort_keys=True)
        f.write("\n")
    print("%s: %s full %d bytes; %s" % (a.out, a.platform, full["size"], ", ".join(
        "delta from %s %d bytes" % (d["base"], d["size"]) for d in deltas.values()) or "no delta"))


def release_action(assets, listed):
    """What a tag's run may do with its release: "upload" when it has no builder file, "keep" when it has the whole
    set its own list names. assets: gh's `release view --json assets`; listed: that release's squadala-builders.json
    (None when it has none). Anything between fails: the kits carry the release's list, so a file is never replaced."""
    have = {x["name"]: x for x in assets if x["name"].startswith("squadala-builder")}
    if not have:
        return "upload"
    if listed is None:
        raise Fail("the release has builder files but no squadala-builders.json: %s" % ", ".join(sorted(have)))
    bad = []
    for plat in listed["platforms"].values():
        for want in [plat["full"]] + list(plat["deltas"].values()):
            got = have.get(want["name"])
            if got is None:
                bad.append("%s is missing" % want["name"])
            elif got["size"] != want["size"] or got.get("digest") not in (None, "", "sha256:" + want["sha256"]):
                bad.append("%s is not the listed file" % want["name"])
    if bad:
        raise Fail("the release does not match its own squadala-builders.json: %s" % "; ".join(bad))
    return "keep"


def cmd_release_action(a):
    with open(a.assets, encoding="utf-8") as f:
        assets = json.load(f)["assets"]
    listed = None
    if a.list and os.path.exists(a.list):
        with open(a.list, encoding="utf-8") as f:
            listed = json.load(f)
    print(release_action(assets, listed))


def cmd_zstd_pin(a):
    print(" ".join(zstd_pin(read_pin(a.pin), a.platform)))


def cmd_shaders(a):
    stamp = os.path.join(a.src, "gen", "shaders", "STAMP")
    if not os.path.isfile(stamp):
        raise Fail("%s: no gen/shaders/STAMP in the stock tree" % a.src)
    with open(stamp, encoding="utf-8") as f:
        outs = [l[5:] for l in f.read().splitlines() if l.startswith("out  ")]
    shutil.copytree(os.path.join(a.src, "gen", "shaders"), os.path.join(a.to, "gen", "shaders"), dirs_exist_ok=True)
    copied = 0
    for rel in outs:
        if any(p in ("", ".", "..") for p in rel.split("/")):
            raise Fail("STAMP names %r, not a path in the tree" % rel)
        src, dst = os.path.join(a.src, *rel.split("/")), os.path.join(a.to, *rel.split("/"))
        if not os.path.isfile(src):
            raise Fail("the stock tree has no %s (its STAMP names it)" % rel)
        if not os.path.isfile(dst):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(src, dst)
            copied += 1
    print("shaders: gen/shaders and %d of %d STAMP outputs copied from the stock tree" % (copied, len(outs)))


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    s = p.add_subparsers(dest="what", required=True)
    c = s.add_parser("bases")
    c.add_argument("--pin", required=True)
    c.add_argument("--platform", choices=PLATFORMS)
    c.set_defaults(fn=cmd_bases)
    c = s.add_parser("fetch-base")
    c.add_argument("--pin", required=True)
    c.add_argument("--platform", choices=PLATFORMS, required=True)
    c.add_argument("--out", required=True)
    c.add_argument("--all", action="store_true")
    c.set_defaults(fn=cmd_fetch_base)
    c = s.add_parser("pack")
    c.add_argument("file")
    c.add_argument("--out", required=True)
    c.set_defaults(fn=cmd_pack)
    c = s.add_parser("check-zstd")
    c.add_argument("pack")
    c.add_argument("--zstd")
    c.set_defaults(fn=cmd_check_zstd)
    c = s.add_parser("released")
    c.add_argument("file")
    c.add_argument("--sha256", required=True)
    c.add_argument("--out", required=True)
    c.set_defaults(fn=cmd_released)
    c = s.add_parser("windowed")
    c.add_argument("file")
    c.add_argument("--out", required=True)
    c.set_defaults(fn=cmd_windowed)
    c = s.add_parser("delta")
    c.add_argument("--base", required=True)
    c.add_argument("--full", required=True)
    c.add_argument("--out", required=True)
    c.add_argument("--zstd")
    c.set_defaults(fn=cmd_delta)
    c = s.add_parser("apply")
    c.add_argument("--base", required=True)
    c.add_argument("--delta", required=True)
    c.add_argument("--sha256", required=True)
    c.add_argument("--out", required=True)
    c.add_argument("--zstd")
    c.set_defaults(fn=cmd_apply)
    c = s.add_parser("manifest")
    c.add_argument("--pin", required=True)
    c.add_argument("--version", required=True)
    c.add_argument("--platform", choices=PLATFORMS, required=True)
    c.add_argument("--full", required=True)
    c.add_argument("--deltas", required=True)
    c.add_argument("--release-url", required=True)
    c.add_argument("--out", required=True)
    c.add_argument("--squadala-ui", default="", help="tools/squadala_ui_mod.py --stamp of the tree's game/mods/squadala")
    c.set_defaults(fn=cmd_manifest)
    c = s.add_parser("release-action")
    c.add_argument("--assets", required=True)
    c.add_argument("--list")
    c.set_defaults(fn=cmd_release_action)
    c = s.add_parser("zstd-pin")
    c.add_argument("--pin", required=True)
    c.add_argument("--platform", choices=PLATFORMS, default="windows-x64")
    c.set_defaults(fn=cmd_zstd_pin)
    c = s.add_parser("shaders")
    c.add_argument("--from", dest="src", required=True)
    c.add_argument("--to", required=True)
    c.set_defaults(fn=cmd_shaders)
    a = p.parse_args(argv)
    try:
        a.fn(a)
    except Fail as e:
        print("squadala_builder: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
