"""Prints the locked dungeon doors' saved "open" bools of lichii/hook/coop_dungeon.cpp (kLockDoorFlags, kLockDoors).

Run by a developer against their own romfs dump; nothing from the game is in this tool:

    python -m puppet_pack.lock_doors --romfs <romfs>

A small-key or boss door is a door placement whose `Reference` links name one or two lock actors
(`*DoorChainLock*`). The lock's AI (`AI/DoorChainLock.root.ainb`, `AI/BossDoorChainLock.root.ainb`) keeps the
door's "open" state in a saved Bool, ONE PER DOOR, a member of the GameDataList struct `IsChainLockDoorOpen`:

    IsChainLockDoorOpen.<the door placement's Hash, decimal>

The struct's member is {Hash = murmur3(str(door Hash)), Value = murmur3(full name)}; the Value is the Bool's hash
in the save (reports/design-locked-door.md section 2). The lock reads it when its room loads (its root `Enter`) and
removes itself when it is true, so the door is a normal door.

The tool FAILS unless every door's bool is a member of the struct (Hash and Value both), every member has a door,
and every lock actor's AI root (its pack's ActorParam `$parent` chain -> AIInfoRef -> AIInfo `RootAIRef`) is one of
the two lock AIs that read the bool. An event asker (`EventRequestActor`) that names a lock is no door. The Market's night shop locks (`HrlCity`) are no dungeon door: left out.
"""
import argparse
import glob
import os
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import byml, sarc, zs  # noqa: E402
from .autogen_flags import murmur3  # noqa: E402
from .eye_switches import _int  # noqa: E402

STRUCT = "IsChainLockDoorOpen"
LOCK = "DoorChainLock"
LEFT_OUT = "HrlCity"  # the Market's night shop locks: not in the struct
# An event asker that names a lock (the Gerudo Fortress cells' four) is no door: the door is the other placement
# that links the same lock.
NOT_DOORS = ("EventRequestActor",)
BOSS = ("Obj_DoorChainLock_A_02", "Dm_Obj_DoorChainLock_A_01")  # BossDoorChainLock.root: no small key
AI_ROOTS = ("DoorChainLock.root", "BossDoorChainLock.root")


class LockDoorError(ValueError):
    pass


def bool_name(door):
    """The door's saved bool: IsChainLockDoorOpen.<door Hash, decimal>."""
    return f"{STRUCT}.{door}"


def is_lock(gyaml):
    return LOCK in gyaml and LEFT_OUT not in gyaml


def doors(bancs):
    """bancs: [(scene, Banc document)]. -> [row] sorted by bool hash, one per door:
    {hash, scene, door, door_gyaml, locks: [(lock Hash, lock Gyaml)] sorted, boss}."""
    rows = {}
    for scene, root in bancs:
        actors = root.get("Actors", []) or []
        locks = {_int(a["Hash"]): a["Gyaml"] for a in actors if is_lock(a.get("Gyaml", ""))}
        for a in actors:
            if a.get("Gyaml", "") in NOT_DOORS:
                continue
            linked = sorted({_int(k["Dst"]) for k in a.get("Links", []) or []
                             if k.get("Name") == "Reference" and _int(k["Dst"]) in locks})
            if not linked:
                continue
            door = _int(a["Hash"])
            if door in rows:
                raise LockDoorError(f"door {door} placed twice ({rows[door]['scene']}, {scene})")
            row_locks = [(h, locks[h]) for h in linked]
            rows[door] = {
                "hash": murmur3(bool_name(door)), "scene": scene, "door": door, "door_gyaml": a["Gyaml"],
                "locks": row_locks, "boss": any(g in BOSS for _, g in row_locks),
            }
    return sorted(rows.values(), key=lambda r: r["hash"])


def struct_members(gamedata):
    """GameDataList's Data -> {member Hash: Value} of IsChainLockDoorOpen."""
    want = murmur3(STRUCT)
    for s in gamedata.get("Struct", []) or []:
        if _int(s["Hash"]) == want:
            return {_int(m["Hash"]): _int(m["Value"]) for m in s.get("DefaultValue", []) or []}
    raise LockDoorError(f"no struct {STRUCT} ({want:#010x}) in GameDataList")


def check(rows, members, bools):
    """Every door in the struct (member Hash and Value), every member a door, every Value a saved Bool."""
    errors = []
    seen = set()
    for r in rows:
        m = murmur3(str(r["door"]))
        if m not in members:
            errors.append(f"{r['scene']} door {r['door']} ({r['door_gyaml']}): not in {STRUCT}")
        elif members[m] != r["hash"]:
            errors.append(f"{r['scene']} door {r['door']}: member Value {members[m]:#010x} "
                          f"!= murmur3('{bool_name(r['door'])}') {r['hash']:#010x}")
        seen.add(m)
    for m, v in sorted(members.items()):
        if m not in seen:
            errors.append(f"{STRUCT} member {m:#010x} (bool {v:#010x}) has no door")
        if v not in bools:
            errors.append(f"{STRUCT} member {m:#010x}: bool {v:#010x} is not in the Bool table")
    if errors:
        raise LockDoorError("\n".join(errors))


def _member(ref):
    """`Work/X.gyml` or `?X.bgyml` -> the pack member `X.bgyml`."""
    if not isinstance(ref, str):
        return None
    p = ref[1:] if ref.startswith("?") else ref
    if p.startswith("Work/"):
        p = p[5:]
    if p.endswith(".gyml"):
        p = p[:-5] + ".bgyml"
    return p


def _chain(docs, path):
    """[document] of `path` and its `$parent` chain, the child first."""
    out, seen = [], set()
    while path:
        if path in seen:
            raise LockDoorError(f"$parent loop at {path}")
        seen.add(path)
        if path not in docs:
            raise LockDoorError(f"{path} is not in the pack")
        out.append(docs[path])
        path = _member(docs[path].get("$parent"))
    return out


def ai_root(docs, actor):
    """docs: {member path: document} of the actor's pack. -> its AI root ("DoorChainLock.root")."""
    info = None
    for doc in _chain(docs, f"Actor/{actor}.engine__actor__ActorParam.bgyml"):
        info = (doc.get("Components", {}) or {}).get("AIInfoRef")
        if info:
            break
    if not info:
        raise LockDoorError(f"{actor}: no AIInfoRef in its ActorParam chain")
    for doc in _chain(docs, _member(info)):
        root = doc.get("RootAIRef")
        if root:
            name = str(root).split("/")[-1]
            return name[:-4] if name.endswith(".ain") else name
    raise LockDoorError(f"{actor}: no RootAIRef in {info}")


def check_ai(roots):
    """roots: {lock actor: AI root}; fails on one that does not read the door's bool."""
    bad = [f"{a}: AI root {r} is neither {' nor '.join(AI_ROOTS)}" for a, r in sorted(roots.items())
           if r not in AI_ROOTS]
    if bad:
        raise LockDoorError("\n".join(bad))


def read_romfs(romfs):
    """-> (rows, members, bools, roots) read from the romfs."""
    dicts = zs.Dicts.from_romfs(romfs)

    def load(path):
        with open(path, "rb") as f:
            return dicts.decompress(f.read())

    bancs = []
    for path in sorted(glob.glob(os.path.join(romfs, "Banc", "*", "*.bcett.byml.zs"))):
        bancs.append((os.path.basename(os.path.dirname(path)), byml.loads(load(path))))
    data = byml.loads(load(os.path.join(romfs, "GameData", "GameDataList.Product.110.byml.zs")))["Data"]
    rows = doors(bancs)
    roots = {}
    for actor in sorted({g for r in rows for _, g in r["locks"]}):
        files = sarc.read(load(os.path.join(romfs, "Pack", "Actor", actor + ".pack.zs")))
        docs = {k: byml.loads(v) for k, v in files.items() if k.endswith(".bgyml")
                and (k.startswith("Actor/") or k.startswith("AI/AIInfo/"))}
        roots[actor] = ai_root(docs, actor)
    return rows, struct_members(data), {_int(b["Hash"]) for b in data["Bool"]}, roots


def tables(rows):
    """The two C++ tables, as lines."""
    out = [f"constexpr std::array kLockDoorFlags = std::to_array<LockDoorFlag>({{  // {len(rows)} doors"]
    for r in rows:
        out.append(f'    {{{r["hash"]:#010x}, "{r["scene"]}", {r["door"]}ull, {"true" if r["boss"] else "false"}}},')
    out.append("});")
    locks = sorted((r["hash"], h, g in BOSS) for r in rows for h, g in r["locks"])
    out.append(f"constexpr std::array kLockDoors = std::to_array<LockDoor>({{  // {len(locks)} locks, by door bool")
    for flag, lock, boss in locks:
        out.append(f'    {{{lock}ull, {flag:#010x}, {"true" if boss else "false"}}},')
    out.append("});")
    return out


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--romfs", required=True)
    a = p.parse_args(argv)
    rows, members, bools, roots = read_romfs(a.romfs)
    try:
        check(rows, members, bools)
        check_ai(roots)
    except LockDoorError as e:
        print(f"lock_doors: FAIL\n{e}", file=sys.stderr)
        return 1
    n_locks = sum(len(r["locks"]) for r in rows)
    print(f"// {len(rows)}/{len(members)} doors in {STRUCT}, {n_locks} locks; lock actor -> AI root:")
    for actor, root in sorted(roots.items()):
        print(f"//   {actor} -> AI/{root}.ainb")
    per_scene = {}
    for r in rows:
        per_scene[r["scene"]] = per_scene.get(r["scene"], 0) + len(r["locks"])
    print("// locks per scene: " + ", ".join(f"{s} {n}" for s, n in sorted(per_scene.items())))
    print("\n".join(tables(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
