"""The Squadala window mod into a patched Longshot v4 tree (design-longshot4-ui section 3).

The mod's source is ours, mods/squadala-ui/. Longshot embeds every script mod under game/mods/ in the game and in the
builder when it is built (system-mods.md: the api crate's build script), and ipc is for those system mods only, so
the kit's fork is built from a tree that holds the mod as game/mods/squadala. This copies it there (after the
patches-v4 series is applied, before the tree is committed and archived), and --check says whether a tree's copy is
the same as ours, file for file.

  squadala_ui_mod.py <v4 tree>           copy (replacing an older copy whole)
  squadala_ui_mod.py <v4 tree> --check   exit 1 when the tree's copy differs or is missing
  squadala_ui_mod.py --stamp              print the stamp of our copy (stamp())

The stamp goes into the builder's squadala-builders.json ("squadala_ui", the squadala-builder workflow) and
make_kit_hookshot.ps1 -Builders refuses a list whose stamp is missing or not ours (owner5b 5a: a builder made
without the mod has no Squadala window, and nothing said so).
"""

import argparse
import filecmp
import hashlib
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(HERE, "..", "mods", "squadala-ui")
TARGET = os.path.join("game", "mods", "squadala")
# Not shipped: what the game would not read (the mod's own types folder is made by `mod types`; never commit it).
SKIP = {"types", "node_modules", "__pycache__"}


def files(root):
    """Every file under root, as paths relative to it with '/' (SKIP folders left out), sorted."""
    out = []
    for d, dirs, names in os.walk(root):
        dirs[:] = sorted(x for x in dirs if x not in SKIP)
        for n in names:
            rel = os.path.relpath(os.path.join(d, n), root).replace(os.sep, "/")
            out.append(rel)
    return sorted(out)


def differences(source, target):
    """What differs between the two folders: missing, extra or changed files (empty: the same)."""
    if not os.path.isdir(target):
        return ["missing: " + target]
    a, b = files(source), files(target)
    diff = ["missing: " + f for f in a if f not in b] + ["extra: " + f for f in b if f not in a]
    for f in a:
        if f in b and not filecmp.cmp(os.path.join(source, f), os.path.join(target, f), shallow=False):
            diff.append("changed: " + f)
    return diff


def stamp(root=SOURCE):
    """The mod's stamp: SHA-256 of the lines "<file sha256>  <path>\n" of files(root), in that order (lowercase hex).
    make_kit_hookshot.ps1 Get-KitSquadalaUiStamp makes the same from the same files."""
    lines = []
    for f in files(root):
        with open(os.path.join(root, *f.split("/")), "rb") as fh:
            lines.append("%s  %s\n" % (hashlib.sha256(fh.read()).hexdigest(), f))
    return hashlib.sha256("".join(lines).encode("utf-8")).hexdigest()


def copy(source, target):
    if os.path.isdir(target):
        shutil.rmtree(target)
    for f in files(source):
        dst = os.path.join(target, *f.split("/"))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(os.path.join(source, *f.split("/")), dst)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("tree", nargs="?", help="the patched Longshot v4 source tree")
    p.add_argument("--check", action="store_true", help="only compare; exit 1 when it differs")
    p.add_argument("--stamp", action="store_true", help="print our copy's stamp (no tree)")
    a = p.parse_args(argv)
    if a.stamp:
        print(stamp())
        return 0
    if not a.tree:
        p.error("a v4 tree is needed (or --stamp)")
    if not os.path.isfile(os.path.join(a.tree, "game", "mods", "tsconfig.base.json")):
        print(f"squadala_ui_mod: {a.tree} is no Longshot v4 tree (no game/mods/tsconfig.base.json)", file=sys.stderr)
        return 2
    target = os.path.join(a.tree, TARGET)
    if a.check:
        diff = differences(SOURCE, target)
        for d in diff:
            print("squadala_ui_mod: " + d)
        return 1 if diff else 0
    copy(SOURCE, target)
    print(f"squadala_ui_mod: {len(files(SOURCE))} files -> {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
