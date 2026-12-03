"""Writes lichii/hook/coop_enemy_defeat_counters.inc: which of the game's own kill counters each enemy raises.

Row 342 (enemy forms): a form is offered only for an enemy kind the player has killed on this save. The game already
keeps that record itself, per save and solo (the enemy book's data): a saved Int `DefeatedEnemyNum.<actor>` for 134
actors (GameDataList Int, ResetTypeValue 24, SaveFileIndex 0; the struct `DefeatedEnemyNum` lists them, and
`HaveDefeatedEnemy_<actor>` is the BoolExp "that Int > 0"). An enemy names the counter it raises in its own
EnemyCommonParam: `DefeatedNumGameDataHash` / `DefeatedNumGameDataName` (+0xf0 of the param, registered at
main+0x30c3694) and `IsIncrementDefeatedNumOnDeath` (+0x157, main+0x30c356c). Variants point at their base kind's
counter there (Enemy_Stalchild_Big -> DefeatedEnemyNum.Enemy_Stalchild), so the fold is the game's own, not a name
rule. The game raises it in its death procedure (main+0x2de8210 -> 0xf06de0 sets the component's pending bit 0x800
when the death's param bool +0x99 is 1 -> 0x94ba80 reads +0x157 and +0xf0 and adds 1 through main+0x1100a00); no
step there checks who killed the enemy.

Each line of the file is one actor with a counter it raises: the actor, the counter's actor (the name after
`DefeatedEnemyNum.`) and the counter's hash. Actors with no counter, or IsIncrementDefeatedNumOnDeath false, are
left out.

    python -m puppet_pack.defeat_counters --romfs <extracted romfs> --out lichii/hook/coop_enemy_defeat_counters.inc

Only actor names and flag hashes go in the file (as coop_boss_beaten.inc holds).
"""
import argparse
import os
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import byml, sarc, zs  # noqa: E402
from .boss_beaten import _num, murmur3  # noqa: E402

PREFIX = "DefeatedEnemyNum."
ACTOR_DIR = "Actor/"
ACTOR_SUFFIX = ".engine__actor__ActorParam.bgyml"


def _in_pack(path):
    """A param path as a pack member: '?GameParameter/X.bgyml' or 'Work/GameParameter/X.gyml' -> 'GameParameter/X.bgyml'."""
    if path.startswith("?"):
        return path[1:]
    if path.startswith("Work/") and path.endswith(".gyml"):
        return path[len("Work/"):-len(".gyml")] + ".bgyml"
    return path


def _merged(files, member, seen=()):
    """A param member with its $parent chain applied (the child's keys win)."""
    if member in seen or member not in files:
        return {}
    v = byml.loads(files[member])
    out = {}
    if isinstance(v, dict) and "$parent" in v:
        out.update(_merged(files, _in_pack(v["$parent"]), seen + (member,)))
    if isinstance(v, dict):
        for k, x in v.items():
            if k == "$parent":
                continue
            if k == "Components" and isinstance(x, dict):
                out["Components"] = {**out.get("Components", {}), **x}
            else:
                out[k] = x
    return out


def counter_of(actor, files):
    """(counter actor name, counter hash) the actor raises on death, or None. The actor's ActorParam names its
    GameParameterTable (`GameParameterTableRef`, through its $parent chain: Enemy_Stalfos_ForChild uses
    Enemy_Stalfos's, Enemy_Keese uses Keese's), the table names its EnemyCommonParam."""
    ref = _merged(files, ACTOR_DIR + actor + ACTOR_SUFFIX).get("Components", {}).get("GameParameterTableRef")
    table = _merged(files, _in_pack(ref)) if ref else {}
    ref = table.get("Components", {}).get("EnemyCommonParam")
    if not ref:
        return None
    param = _merged(files, _in_pack(ref))
    if not param.get("IsIncrementDefeatedNumOnDeath"):
        return None
    h = _num(param.get("DefeatedNumGameDataHash", 0))
    name = param.get("DefeatedNumGameDataName", "")
    if not h or "?" + PREFIX not in name:
        return None
    counter = name.split("?" + PREFIX, 1)[1]
    if murmur3(PREFIX + counter) != h:
        raise ValueError(f"{actor}: {name} does not hash to {h}")
    return counter, h


def read_romfs(romfs):
    dicts = zs.Dicts.from_romfs(romfs)
    with open(os.path.join(romfs, "GameData/GameDataList.Product.110.byml.zs"), "rb") as f:
        data = byml.loads(dicts.decompress(f.read()))["Data"]
    ints = {_num(e["Hash"]) for e in data["Int"]}
    rows = []
    folder = os.path.join(romfs, "Pack", "Actor")
    for fname in sorted(os.listdir(folder)):
        actor = fname.split(".")[0]
        if not fname.endswith(".pack.zs") or not actor.startswith("Enemy_"):
            continue
        with open(os.path.join(folder, fname), "rb") as f:
            files = sarc.read(dicts.decompress(f.read()))
        got = counter_of(actor, files)
        if got:
            if got[1] not in ints:
                raise ValueError(f"{actor}: counter {got[0]} is not a GameDataList Int")
            rows.append((actor, got[0], got[1]))
    return rows


def render(rows):
    lines = ["// Written by tools/puppet_pack/defeat_counters.py from the game's romfs (each enemy's EnemyCommonParam",
             "// DefeatedNumGameDataName/Hash with IsIncrementDefeatedNumOnDeath). Do not edit: run the tool again.",
             "// Read by coop_enemy_forms_unlock.cpp: {actor, counter actor (DefeatedEnemyNum.<it>), counter hash}."]
    for actor, counter, h in rows:
        lines.append(f'{{"{actor}", "{counter}", {h}u}},')
    return "\n".join(lines) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--romfs", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    rows = read_romfs(a.romfs)
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(render(rows))
    print(f"{len(rows)} actors with a kill counter -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
