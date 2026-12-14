"""The game's actor tag table, RSDB/Tag.Product.<v>.rstbl.byml.zs (PvP gap 3, pvp-cursor).

The lock-on (cursor) manager asks HasTag(actor, "LockOnCursorAsEnemy") (main+0x2c3a60, called at main+0x2108e0,
main+0x2118a4 and main+0x4980fc) for the cursor's enemy look. HasTag finds the tag by a binary search of TagList by
name, then reads the actor's row (its index at [[actor + 0x3d8] + 0x58] + 0xd0, found at load by a binary search of
PathList with string compares, main+0x3498270 / main+0x349af10) in BitTable. The game's own table (dump romfs, 111):

  PathList   13047 strings = 4349 (prefix, name, suffix) triples: 'Work/Actor/' + name +
             '.engine__actor__ActorParam.gyml', or 'Work/Scene/' + name + '.engine__scene__SceneParam.gyml',
             sorted by the triple (Actor rows first; names are not sorted across the two prefixes).
  TagList    167 tag names, sorted (LockOnCursorAsEnemy = 88).
  BitTable   one bit per (row, tag) at bit row * len(TagList) + tag, low bit first in each byte;
             ceil(rows * tags / 8) bytes (90786).
  RankTable  per tag, ceil(rows / 32) little-endian u32: the count of rows with that tag in rows 0 .. 32 * (b + 1) - 1
             (inclusive per 32-row block; 167 * 136 * 4 = 90848 bytes).

All four were checked against the game's own file (tests/tag_table_test.py: the game's table rebuilt from its rows
is byte for byte the game's). Only 5 game actors carry LockOnCursorAsEnemy (Obj_AttentionRock_A_01..03 and
Obj_InsideJabu_Jabu_SwitchHit_A_01/02): the non-enemies the game shows the enemy cursor on; the enemies do not
need it. No puppet had any row before, so HasTag was false for every puppet.
"""

import struct

from . import byml

GLOB = "RSDB/Tag.Product.*.rstbl.byml.zs"
LOCK_ON_ENEMY = "LockOnCursorAsEnemy"
ACTOR_PREFIX = "Work/Actor/"
ACTOR_SUFFIX = ".engine__actor__ActorParam.gyml"
KEYS = ("BitTable", "PathList", "RankTable", "TagList")


class TagError(ValueError):
    pass


def _bytes(node, key):
    v = node.get(key)
    if not isinstance(v, byml.Binary):
        raise TagError(f"the tag table's {key} is not binary data")
    return bytes(v.v)


def rows_of(doc):
    """[(prefix, name, suffix, frozenset of tag names)] of a loaded tag table, in its own order."""
    if not isinstance(doc, dict) or sorted(doc) != sorted(KEYS):
        raise TagError("not a tag table (BitTable, PathList, RankTable, TagList)")
    paths, tags = doc["PathList"], doc["TagList"]
    if not isinstance(paths, list) or len(paths) % 3 or not isinstance(tags, list):
        raise TagError("the tag table's PathList is not (prefix, name, suffix) triples")
    bits = _bytes(doc, "BitTable")
    n, t = len(paths) // 3, len(tags)
    if len(bits) != (n * t + 7) // 8:
        raise TagError(f"the tag table's BitTable has {len(bits)} bytes, not {(n * t + 7) // 8}")
    out = []
    for r in range(n):
        have = frozenset(tags[k] for k in range(t) if (bits[(r * t + k) >> 3] >> ((r * t + k) & 7)) & 1)
        out.append((paths[3 * r], paths[3 * r + 1], paths[3 * r + 2], have))
    return out


def table(rows, tags):
    """The tag table document of rows [(prefix, name, suffix, tag names)] over the tag names `tags` (every name a row
    uses must be in it): rows sorted by their triple and the tag names sorted, as the game's own; BitTable and
    RankTable made from them."""
    tags = sorted(set(tags))
    index = {name: k for k, name in enumerate(tags)}
    rows = sorted(rows, key=lambda row: row[:3])
    for a, b in zip(rows, rows[1:]):
        if a[:3] == b[:3]:
            raise TagError(f"the tag table has two rows {''.join(a[:3])}")
    n, t = len(rows), len(tags)
    bits = bytearray((n * t + 7) // 8)
    blocks = (n + 31) // 32
    rank = [0] * (t * blocks)
    for r, row in enumerate(rows):
        for name in row[3]:
            if name not in index:
                raise TagError(f"the tag table has no tag {name}")
            k = index[name]
            bits[(r * t + k) >> 3] |= 1 << ((r * t + k) & 7)
            rank[k * blocks + r // 32] += 1
    for k in range(t):  # (inclusive counts per 32-row block)
        for b in range(1, blocks):
            rank[k * blocks + b] += rank[k * blocks + b - 1]
    return {"BitTable": byml.Binary(bytes(bits)),
            "PathList": [s for row in rows for s in row[:3]],
            "RankTable": byml.Binary(struct.pack(f"<{len(rank)}I", *rank)),
            "TagList": tags}


def with_tag(data, actors, tag=LOCK_ON_ENEMY):
    """The tag table `data` (byml bytes) with `tag` on each actor of `actors`: a row of its own (only that tag) for an
    actor the table lacks, the tag added to a row it has. Returns (bytes, [actors given a new row])."""
    doc = byml.loads(data)
    rows = rows_of(doc)
    if tag not in doc["TagList"]:
        raise TagError(f"the tag table has no tag {tag}")
    at = {row[:3]: i for i, row in enumerate(rows)}
    added = []
    for actor in sorted(set(actors)):
        key = (ACTOR_PREFIX, actor, ACTOR_SUFFIX)
        if key in at:
            row = rows[at[key]]
            rows[at[key]] = (*key, row[3] | {tag})
        else:
            at[key] = len(rows)
            rows.append((*key, frozenset((tag,))))
            added.append(actor)
    return byml.dumps(table(rows, doc["TagList"])), added


def has_tag(data, actor, tag=LOCK_ON_ENEMY):
    """Whether the tag table `data` gives `actor` the tag (as the game's HasTag reads it)."""
    doc = byml.loads(data)
    for prefix, name, suffix, tags in rows_of(doc):
        if (prefix, name, suffix) == (ACTOR_PREFIX, actor, ACTOR_SUFFIX):
            return tag in tags
    return False


# merge_tables (the kit's start): a mod that ships its own tag table hides the pack's, as with ActorInfo. These turn a
# tag table into rows with a __RowId (the full path) so merge_rows merges it as the other RSDB tables, and back.
def merge_rows(data):
    return [{"__RowId": "".join(row[:3]), "Path": list(row[:3]), "Tags": sorted(row[3])}
            for row in rows_of(byml.loads(data))]


def merge_dumps(rows, tag_lists):
    """The tag table of merge rows (merge_rows) over every tag name of `tag_lists` (each copy's TagList) and of the
    rows (a row taken from a copy whose list was not given keeps its tags)."""
    tags = set()
    for names in tag_lists:
        tags.update(names)
    for r in rows:
        tags.update(r["Tags"])
    return byml.dumps(table([(*r["Path"], frozenset(r["Tags"])) for r in rows], tags))


def tag_list(data):
    doc = byml.loads(data)
    if not isinstance(doc, dict) or not isinstance(doc.get("TagList"), list):
        raise TagError("not a tag table")
    return list(doc["TagList"])


def is_tag_table(fname):
    return fname.startswith("Tag.") and fname.endswith(".rstbl.byml.zs")
