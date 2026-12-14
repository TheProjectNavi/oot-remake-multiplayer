"""Unlocks every enemy form in a game's saves, offline: each kind's kill counter raised to its kind's number.

For the owner kits (owner 2026-12-09: "Make sure the games have all forms unlocked."). A form is offered for an enemy
kind once the save's own kill counter for it is at or above the kind's number (docs/enemy-forms.md, kill gate). The
counter is the game's saved Int `DefeatedEnemyNum.<actor>` (one per counter kind; variants share their base kind's),
an inline Int (type 2) in slot_NN/progress.sav; its hash and number come from lichii/hook/coop_form_thresholds.inc
(written by tools/puppet_pack/form_thresholds.py; the module reads the same table: coop_enemy_forms_unlock.cpp
NeededFor). Each counter is set to max(its value, the number): a count already higher is kept, nothing is lowered,
and a second run changes nothing (no write, no backup). Only Ints already in the save are changed (save_flags.py
set_values); a save without one of them is reported and left alone.

  forms_unlock_saves.py ROOT [ROOT ...]            set the counters in every slot_NN/progress.sav under each ROOT
  forms_unlock_saves.py --check ROOT [ROOT ...]    only say what would change (exit 1 when something would)

ROOT is a folder holding a game's saves, searched whole:
  Longshot 4 kit home: <home> (profile/ and profileB/: saves/save/<user>[-coop]/slot_NN and saves/save-work/...)
  Longshot 3 game:     <game> (user/save/<user>/slot_NN)
Folders whose name holds "backup" or "-kept" are skipped. Before a save is changed it is copied to
<ROOT>/forms-unlock-backup/<time>/<its path under ROOT>; the new bytes go to a temp file that replaces it, and a save
that changed since it was read is refused. Close the games first: they write their saves on every scene change.
"""
import argparse
import os
import re
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import save_flags as SF  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
THRESHOLDS = os.path.join(REPO, "lichii", "hook", "coop_form_thresholds.inc")
INT = SF.TYPES["int"]
BACKUP = "forms-unlock-backup"
ROW = re.compile(r'^\{"(\w+)", (\d+)u, \d+, (?:true|false), (?:true|false), (\d+)\},$')


def targets(path=THRESHOLDS):
    """[(counter actor, hash, kills needed)] from coop_form_thresholds.inc, in its order."""
    out = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            m = ROW.match(line.strip())
            if m:
                out.append((m.group(1), int(m.group(2)), int(m.group(3))))
    if not out:
        raise SF.SaveError(f"{path}: no counter rows")
    return out


def changes_for(data, rows):
    """([(INT, hash, needed)] for counters below their number, [actor names missing from the save])."""
    idx = SF.index(data)
    change, missing = [], []
    for actor, h, needed in rows:
        at = idx.get((INT, h))
        if at is None:
            missing.append(actor)
        elif struct.unpack_from("<I", data, at)[0] < needed:
            change.append((INT, h, needed))
    return change, missing


def skipped(name):
    low = name.lower()
    return "backup" in low or "-kept" in low


def find_saves(root):
    """Every <...>/slot_NN/progress.sav under root, sorted; backup and kept folders skipped."""
    out = []
    for here, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not skipped(d))
        if SF.SLOT.match(os.path.basename(here)) and "progress.sav" in files:
            out.append(os.path.join(here, "progress.sav"))
    return sorted(out)


def write(path, root, old, new, stamp):
    """Backs `old` up under <root>/forms-unlock-backup/<stamp>/, then replaces the file through a temp file."""
    SF.index(new)
    with open(path, "rb") as f:
        if f.read() != old:
            raise SF.SaveError(f"{path}: changed since it was read (is the game running?)")
    backup = os.path.join(root, BACKUP, stamp, os.path.relpath(path, root))
    os.makedirs(os.path.dirname(backup), exist_ok=True)
    shutil.copyfile(path, backup)
    with open(backup, "rb") as f:
        if f.read() != old:
            raise SF.SaveError(f"{path}: backup {backup} does not match; nothing written")
    tmp = f"{path}.tmp-{os.getpid()}"
    try:
        with open(tmp, "wb") as f:
            f.write(new)
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)
    return backup


def unlock(roots, check=False, rows=None, stamp=None, say=print):
    """Returns (saves seen, saves changed or due, problems)."""
    rows = rows or targets()
    stamp = stamp or time.strftime("%Y%m%d-%H%M%S")
    seen = changed = problems = 0
    for root in roots:
        root = os.path.abspath(root)
        if not os.path.isdir(root):
            say(f"{root}: not a folder")
            problems += 1
            continue
        saves = find_saves(root)
        if not saves:
            say(f"{root}: no slot_NN/progress.sav under it")
            problems += 1
        for path in saves:
            seen += 1
            rel = os.path.relpath(path, root)
            try:
                old = SF.read_file(path)
                change, missing = changes_for(old, rows)
                if missing:
                    problems += 1
                    say(f"{rel}: {len(missing)} counters not in this save ({', '.join(missing[:4])}...): left alone")
                    continue
                if not change:
                    say(f"{rel}: all {len(rows)} kinds already unlocked")
                    continue
                changed += 1
                if check:
                    say(f"{rel}: {len(change)} of {len(rows)} counters below their number")
                    continue
                new = bytearray(old)
                SF.set_values(new, change)
                backup = write(path, root, old, bytes(new), stamp)
                if changes_for(SF.read_file(path), rows) != ([], []):
                    raise SF.SaveError(f"{path}: read back still short")
                say(f"{rel}: {len(change)} counters raised, all {len(rows)} kinds unlocked "
                    f"(backup {os.path.relpath(backup, root)})")
            except (SF.SaveError, OSError) as e:
                problems += 1
                say(f"{rel}: {e}")
    return seen, changed, problems


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--check", action="store_true", help="only report; exit 1 when a save is not fully unlocked")
    p.add_argument("roots", nargs="+")
    a = p.parse_args(argv)
    seen, changed, problems = unlock(a.roots, check=a.check)
    verb = "would change" if a.check else "changed"
    print(f"forms unlock: {seen} saves, {changed} {verb}, {problems} problems")
    return 2 if problems else (1 if a.check and changed else 0)


if __name__ == "__main__":
    sys.exit(main())
