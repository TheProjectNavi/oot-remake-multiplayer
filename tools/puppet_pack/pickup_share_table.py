"""Writes lichii/hook/coop_pickup_share_table.inc: what each drop gives, read from the game's own actor packs.

    python -m puppet_pack.pickup_share_table --romfs <romfs> --out lichii/hook/coop_pickup_share_table.inc
    python -m puppet_pack.pickup_share_table --romfs <romfs> --list   (every drop, its row or why it is left out)

design-shared-pickups-0143 (N1): with the host rule "Item pickups: Shared", the taker of a drop tells the others what
the drop gives (kind + nominal amount), and each other game adds it up to its own bags. The amounts are the game's
own, read from each drop's pack (Pack/Actor/<name>.pack.zs), never typed by hand:

- Life / magic: the actor's GameParameterTable -> CureParam (game__pouchcontent__CureParam): HitPointRecover (quarter
  hearts, the unit of PlayerStatus.Life) or MPRecover (the unit of PlayerStatus.MP).
- A bundle (PouchContentParam IsBundle true): BundleActorNum of its BundleActor (Obj_Rupee_Blue = 5 x Obj_Rupee_Green).
- Not a bundle: the actor itself is one of its PouchActor (or of itself without one): 1. The pack and its parent
  (ResidentCommon's PouchContentParam/Default) hold no count field for these; the game's bundles count in units
  of exactly these actors (Obj_Rupee_Green), and the run-time check logs "table N, game gave M".

The kind is the unit actor's count (the PouchActor / BundleActor read above): a unit not in UNITS is left out
(Obj_Arrow_Fire: an item, not a count). Left out by the design, never read: fairies, the silver rupee.
"""
import argparse
import os
import sys

if __package__ in (None, ""):
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    __package__ = "puppet_pack"  # noqa: A001

from . import byml, sarc, zs  # noqa: E402

# The drops of the drop sync (lichii/hook/coop_drops.cpp kDrops), in its order.
DROPS = [
    "Obj_Rupee_Green", "Obj_Rupee_Blue", "Obj_Rupee_Red", "Obj_Rupee_Purple", "Obj_Rupee_Silver", "Obj_Rupee_Gold",
    "Obj_Heart", "Obj_Heart_InWater", "Obj_Heart_Shootable", "Obj_MagicJar_Small", "Obj_MagicJar_Large",
    "Obj_ArrowBundle_Small", "Obj_ArrowBundle_Medium", "Obj_ArrowBundle_Large", "Obj_Bomb", "Obj_Bombchu",
    "Obj_DekuNut", "Obj_DekuSeed", "Obj_DekuStick", "Obj_Arrow_Fire", "Obj_Fairy",
]
# design-shared-pickups-0143 4.4 "Out in 0.14.3": never shared, so never read.
OUT_BY_DESIGN = {
    "Obj_Fairy": "fairies stay per player (a fairy could revive)",
    "Obj_Rupee_Silver": "placed silver rupees are puzzle keys",
}
# The unit actor of a count -> the kind (the C++ enum CoopPickupShare::Kind).
UNITS = {
    "Obj_Rupee_Green": "rupee",
    "Item_Arrow_Normal": "arrow",
    "Item_DekuSeed": "seed",
    "Item_DekuStick": "stick",
    "Item_DekuNut": "nut",
    "Item_Bomb": "bomb",
    "Item_Bombchu": "bombchu",
}


def _base(path):
    """'Work/Actor/Item_Bomb.engine__actor__ActorParam.gyml' -> 'Item_Bomb'."""
    return os.path.basename(path).split(".")[0] if path else ""


def _pack_path(ref):
    """A component reference ('?Component/X.bgyml', 'Work/Component/X.gyml') -> its path in a pack."""
    ref = ref.lstrip("?")
    if ref.startswith("Work/"):
        ref = ref[len("Work/"):]
    if ref.endswith(".gyml"):
        ref = ref[:-len(".gyml")] + ".bgyml"
    return ref


class Reader:
    def __init__(self, romfs):
        self.romfs = romfs
        self.dicts = zs.Dicts.from_romfs(romfs)
        self.resident = self._pack(os.path.join(romfs, "Pack", "ResidentCommon.pack.zs"))

    def _pack(self, path):
        with open(path, "rb") as f:
            entries = sarc.read(zs.maybe_decompress(self.dicts, f.read()))
        return dict(entries.items() if isinstance(entries, dict) else entries)

    def actor(self, name):
        path = os.path.join(self.romfs, "Pack", "Actor", name + ".pack.zs")
        return self._pack(path) if os.path.isfile(path) else None

    def load(self, pack, ref):
        """The file ref merged over its $parent chain (the pack first, then ResidentCommon): (dict, [paths])."""
        return merge(pack, self.resident, ref)


def merge(pack, resident, ref):
    """The file ref merged over its $parent chain (the pack first, then resident): (dict, [paths]).
    A child's value wins; Components merge key by key."""
    merged, paths, seen = {}, [], set()
    path = _pack_path(ref)
    while path and path not in seen:
        seen.add(path)
        data = pack.get(path, resident.get(path))
        if data is None:
            break
        obj = data if isinstance(data, dict) else byml.loads(data)
        paths.append(path)
        for k, v in obj.items():
            if k == "Components" and isinstance(v, dict):
                comps = merged.setdefault("Components", {})
                for ck, cv in v.items():
                    comps.setdefault(ck, cv)
            elif k != "$parent":
                merged.setdefault(k, v)
        path = _pack_path(obj.get("$parent", ""))
    return merged, paths


def read_row(reader, name):
    """(kind, amount, source) or (None, None, why)."""
    if name in OUT_BY_DESIGN:
        return None, None, "out by design: " + OUT_BY_DESIGN[name]
    pack = reader.actor(name)
    if pack is None:
        return None, None, "no pack Pack/Actor/%s.pack.zs" % name
    return row_of(pack, reader.resident, name)


def row_of(pack, resident, name):
    actor, _ = merge(pack, resident, "Actor/%s.engine__actor__ActorParam.bgyml" % name)
    comps = actor.get("Components", {})
    table_ref = comps.get("GameParameterTableRef", "")
    if table_ref:
        table, _ = merge(pack, resident, table_ref)
        cure_ref = table.get("Components", {}).get("CureParam", "")
        if cure_ref:
            cure, cure_paths = merge(pack, resident, cure_ref)
            for field, kind in (("HitPointRecover", "life"), ("MPRecover", "magic")):
                if isinstance(cure.get(field), int) and cure[field] > 0:
                    return kind, cure[field], "%s %s" % (cure_paths[0], field)
    pouch_ref = comps.get("PouchContentRef", "")
    if not pouch_ref:
        return None, None, "no PouchContentRef"
    pouch, pouch_paths = merge(pack, resident, pouch_ref)
    if not pouch_paths:
        return None, None, "PouchContentRef %s not found" % pouch_ref
    if pouch.get("IsBundle") is True:
        unit, amount = _base(pouch.get("BundleActor", "")), pouch.get("BundleActorNum")
        source = "%s BundleActor %s, BundleActorNum" % (pouch_paths[0], unit)
    else:
        unit, amount = _base(pouch.get("PouchActor", "")) or name, 1
        source = "%s IsBundle false: one %s" % (pouch_paths[0], unit)
    kind = UNITS.get(unit)
    if kind is None:
        return None, None, "unit %s is not a count (%s)" % (unit, pouch_paths[0])
    if not isinstance(amount, int) or amount <= 0:
        return None, None, "no amount (%s)" % source
    return kind, amount, source


def rows(romfs, names=DROPS):
    reader = Reader(romfs)
    return [(name,) + read_row(reader, name) for name in names]


def render(table):
    out = [
        "// Generated by tools/puppet_pack/pickup_share_table.py from the romfs: do not edit.",
        "// design-shared-pickups-0143 N1: what each drop gives (kind, the game's own amount), with the pack field read.",
    ]
    for name, kind, amount, source in table:
        if kind is None:
            out.append("// %s: left out, %s" % (name, source))
        else:
            out.append('{"%s", Kind::%s, %d},  // %s' % (name, kind, amount, source))
    return "\n".join(out) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--romfs", required=True)
    ap.add_argument("--out")
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args(argv)
    table = rows(args.romfs)
    if args.list or not args.out:
        for name, kind, amount, source in table:
            print("%-24s %-8s %5s  %s" % (name, kind or "-", amount if amount is not None else "-", source))
    if args.out:
        with open(args.out, "w", newline="\n") as f:
            f.write(render(table))
    return 0


if __name__ == "__main__":
    sys.exit(main())
