"""Prints the bean spots of lichii/hook/coop_bean_spots.h (kSpots): every soil a child plants a Magic Bean in.

Run by a developer against their own romfs dump; nothing from the game is in this tool:

    python -m puppet_pack.bean_spots --romfs <romfs>

A bean spot is a soil placement (`Obj_SmallFarm_A_01`, Zora's River `Obj_SmallFarm_A_02`). The soil's event graph sets,
and its root AI and the adult's lift (`Obj_SmallFarm_A_03`, Banc link "Plant") read, a saved Bool ONE PER SOIL, a member
of the GameDataList struct `IsPlantedMagicBean_SmallFarm`:

    IsPlantedMagicBean_SmallFarm.<the soil placement's Hash, decimal>

The struct's member is {Hash = murmur3(str(soil Hash)), Value = murmur3(full name)}; the Value is the Bool's hash in the
save (reports/design-bean-plants-shared-0143.md section 2). The Child and Adult Banc files of an area hold the same
placements: one row per soil.

The tool FAILS unless every member of the struct has a soil (Hash and Value both), every soil is a member, and every
member's Bool is in the Bool table, saved (ResetTypeValue 24).
"""
import argparse
import glob
import os
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import byml, zs  # noqa: E402
from .autogen_flags import murmur3  # noqa: E402
from .eye_switches import _int  # noqa: E402

STRUCT = "IsPlantedMagicBean_SmallFarm"
SOILS = ("Obj_SmallFarm_A_01", "Obj_SmallFarm_A_02")
RESET_SAVED = 24


class BeanSpotError(ValueError):
    pass


def bool_name(soil):
    """The soil's saved bool: IsPlantedMagicBean_SmallFarm.<soil Hash, decimal>."""
    return f"{STRUCT}.{soil}"


def _area(scene):
    """The Banc file's area: KokiriForest_Child_Static -> KokiriForest."""
    for tail in ("_Child", "_Adult"):
        i = scene.find(tail)
        if i > 0:
            return scene[:i]
    return scene


def soils(bancs):
    """bancs: [(area folder, Banc document)]. -> [row] sorted by bool hash, one per soil:
    {hash, area, soil, gyaml, at: (x, y, z)}."""
    rows = {}
    for area, root in bancs:
        for a in root.get("Actors", []) or []:
            if a.get("Gyaml", "") not in SOILS:
                continue
            soil = _int(a["Hash"])
            at = tuple(float(v) for v in (a.get("Translate") or (0.0, 0.0, 0.0)))
            if soil in rows:
                if rows[soil]["area"] != area:
                    raise BeanSpotError(f"soil {soil} placed in {rows[soil]['area']} and {area}")
                continue  # the area's other (Child / Adult) file
            rows[soil] = {"hash": murmur3(bool_name(soil)), "area": area, "soil": soil, "gyaml": a["Gyaml"], "at": at}
    return sorted(rows.values(), key=lambda r: r["hash"])


def struct_members(gamedata):
    """GameDataList's Data -> {member Hash: Value} of IsPlantedMagicBean_SmallFarm."""
    want = murmur3(STRUCT)
    for s in gamedata.get("Struct", []) or []:
        if _int(s["Hash"]) == want:
            return {_int(m["Hash"]): _int(m["Value"]) for m in s.get("DefaultValue", []) or []}
    raise BeanSpotError(f"no struct {STRUCT} ({want:#010x}) in GameDataList")


def bool_resets(gamedata):
    """GameDataList's Data -> {Bool hash: ResetTypeValue}."""
    return {_int(b["Hash"]): _int(b.get("ResetTypeValue", 0)) for b in gamedata.get("Bool", []) or []}


def check(rows, members, resets):
    """Every soil in the struct (member Hash and Value), every member a soil, every Value a saved Bool."""
    errors = []
    seen = set()
    for r in rows:
        m = murmur3(str(r["soil"]))
        if m not in members:
            errors.append(f"{r['area']} soil {r['soil']} ({r['gyaml']}): not in {STRUCT}")
        elif members[m] != r["hash"]:
            errors.append(f"{r['area']} soil {r['soil']}: member Value {members[m]:#010x} "
                          f"!= murmur3('{bool_name(r['soil'])}') {r['hash']:#010x}")
        seen.add(m)
    for m, v in sorted(members.items()):
        if m not in seen:
            errors.append(f"{STRUCT} member {m:#010x} (bool {v:#010x}) has no soil")
        if v not in resets:
            errors.append(f"{STRUCT} member {m:#010x}: bool {v:#010x} is not in the Bool table")
        elif resets[v] != RESET_SAVED:
            errors.append(f"{STRUCT} member {m:#010x}: bool {v:#010x} has ResetTypeValue {resets[v]}, "
                          f"not {RESET_SAVED} (saved)")
    if errors:
        raise BeanSpotError("\n".join(errors))


def read_romfs(romfs):
    """-> (rows, members, resets) read from the romfs."""
    dicts = zs.Dicts.from_romfs(romfs)

    def load(path):
        with open(path, "rb") as f:
            return dicts.decompress(f.read())

    bancs = []
    for path in sorted(glob.glob(os.path.join(romfs, "Banc", "*", "*.bcett.byml.zs"))):
        bancs.append((os.path.basename(os.path.dirname(path)), byml.loads(load(path))))
    data = byml.loads(load(os.path.join(romfs, "GameData", "GameDataList.Product.110.byml.zs")))["Data"]
    return soils(bancs), struct_members(data), bool_resets(data)


def table(rows):
    """The C++ table, as lines, in the header's order (by bool hash)."""
    out = [f"inline constexpr std::array<Spot, {len(rows)}> kSpots{{{{  // by planted Bool"]
    for r in rows:
        x, y, z = r["at"]
        out.append(f'    {{{r["hash"]:#010x}, 0x{r["soil"]:016x}ULL, "{r["area"]}"}},  // {x:.1f}, {y:.1f}, {z:.1f}'
                   + ("" if r["gyaml"] == SOILS[0] else f' {r["gyaml"]}'))
    out.append("}};")
    return out


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--romfs", required=True)
    a = p.parse_args(argv)
    rows, members, resets = read_romfs(a.romfs)
    try:
        check(rows, members, resets)
    except BeanSpotError as e:
        print(f"bean_spots: FAIL\n{e}", file=sys.stderr)
        return 1
    print(f"// {len(rows)}/{len(members)} soils in {STRUCT}, every Bool saved (ResetTypeValue {RESET_SAVED})")
    print("\n".join(table(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
