"""The game's AI files (.ainb, `AIB `, version 0x408): just enough to make a one-shot xlink root.

Issue 166: a shot's spark and sound where it lands are played by the game's shootable code, which
the copies of another player's shots do not run. The game has an AI node that plays one xlink key
on an actor, `OneShotXLinkSearchAndEmit` (inputs `ELinkCall`, `SLinkCall`, `XLinkKeyName`). The
Business Scrub's seed has the smallest AI that uses it (`Shootable_ScrubBusinessSees_PostUpdateMatrix`,
1,806 bytes: a selector on the shootable's state, the emit node with the key
`ScrubBusinessSeed_HitGround`, and a do-nothing node). `oneshot_root` turns a copy of such a file
into a root that is the emit node alone, with our key and calls: an actor with that AI plays the
key once, when it is made. The game has roots that are one OneShot node (`Item_Dungeon_Map`,
`NavMeshDummyBox`, `BeltConveyor_Hole`).

Layout read from the files (not a full reader):
  header 0x74 bytes: +0x04 version, +0x08 file name (string offset), +0x0c commands, +0x10 nodes,
                     +0x24 the string pool's offset (the last section: strings are added at the end)
  commands from 0x74, 0x18 each: +0x00 name, +0x04 GUID, +0x14 the root node's index (s16)
  nodes after them, 0x3c each: +0x00 type, +0x02 index, +0x06 flags (ROOT_FLAG), +0x08 name
  immediate parameters, 0x10 each where the node's are: +0x00 name, +0x04 0x0000ffff,
                     +0x08 type bits, +0x0c the value (a bool's 0/1, a string's offset)
"""

import struct

MAGIC = b"AIB "
VERSION = 0x408
HEADER = 0x74
COMMAND = 0x18
NODE = 0x3C
EMIT = "OneShotXLinkSearchAndEmit"
# Issue 198: the node flag every command's root node has in the game's root files (a scan of every
# Pack/Actor pack of the dump, 2026-11-29: 7200 of 7200 `.root.ainb` command roots; the only roots
# without it are a few `.module.ainb` query entries). A root without it was never made: the game
# dropped every create of an actor with such an AI (CoopShot_Seed with its Tail, every CoopHit_*).
NODE_FLAGS = 0x06
ROOT_FLAG = 0x04


class AinbError(ValueError):
    pass


class _File:
    def __init__(self, data):
        if data[:4] != MAGIC:
            raise AinbError("not an AI file")
        (self.version,) = struct.unpack_from("<I", data, 4)
        if self.version != VERSION:
            raise AinbError(f"AI file version {self.version:#x}, not {VERSION:#x}")
        self.data = bytearray(data)
        self.commands, self.nodes = struct.unpack_from("<II", data, 0x0C)
        (self.pool,) = struct.unpack_from("<I", data, 0x24)
        if not HEADER + COMMAND * self.commands + NODE * self.nodes <= self.pool <= len(data):
            raise AinbError("AI file sections out of place")

    def string(self, offset):
        a = self.pool + offset
        end = self.data.find(b"\0", a)
        if offset < 0 or a >= len(self.data) or end < 0:
            raise AinbError(f"no string at {offset:#x}")
        return self.data[a:end].decode("utf-8")

    def find_string(self, text):
        """The offset of `text` as a whole string of the pool, or None."""
        want = text.encode("utf-8") + b"\0"
        a = self.pool
        while a < len(self.data):
            end = self.data.find(b"\0", a)
            if end < 0:
                break
            if self.data[a:end + 1] == want:
                return a - self.pool
            a = end + 1
        return None

    def add_string(self, text):
        found = self.find_string(text)
        if found is not None:
            return found
        if not self.data.endswith(b"\0"):
            raise AinbError("the string pool does not end the file")
        offset = len(self.data) - self.pool
        self.data += text.encode("utf-8") + b"\0"
        return offset

    def node_names(self):
        base = HEADER + COMMAND * self.commands
        return [self.string(struct.unpack_from("<I", self.data, base + NODE * i + 8)[0])
                for i in range(self.nodes)]

    def param(self, name):
        """Where the one immediate parameter called `name` keeps its value."""
        offset = self.find_string(name)
        if offset is None:
            raise AinbError(f"no parameter {name}")
        start = HEADER + COMMAND * self.commands + NODE * self.nodes
        hits = [a for a in range(start, self.pool - 0x0F, 4)
                if struct.unpack_from("<II", self.data, a) == (offset, 0xFFFF)]
        if len(hits) != 1:
            raise AinbError(f"parameter {name} found {len(hits)} times")
        return hits[0] + 0x0C


def oneshot_root(template, name, key, elink=True, slink=True):
    """A copy of `template` (an AI file with one OneShotXLinkSearchAndEmit node) whose first
    command runs that node alone, with XLinkKeyName `key` and the ELink/SLink calls on or off.
    `name` becomes the file's own name (`<actor>.root`)."""
    f = _File(template)
    if f.commands < 1:
        raise AinbError("the AI file has no command")
    names = f.node_names()
    if names.count(EMIT) != 1:
        raise AinbError(f"the AI file has {names.count(EMIT)} {EMIT} nodes")
    (old_root,) = struct.unpack_from("<h", f.data, HEADER + 0x14)
    emit = names.index(EMIT)
    struct.pack_into("<h", f.data, HEADER + 0x14, emit)
    # The root flag moves with the root (issue 198): on the emit node, off the template's old root
    # (a selector on the shootable's state, which a stand-in has none of).
    base = HEADER + COMMAND * f.commands
    if 0 <= old_root < f.nodes and old_root != emit:
        f.data[base + NODE * old_root + NODE_FLAGS] &= ~ROOT_FLAG & 0xFF
    f.data[base + NODE * emit + NODE_FLAGS] |= ROOT_FLAG
    places = {p: f.param(p) for p in ("ELinkCall", "SLinkCall", "XLinkKeyName")}
    struct.pack_into("<I", f.data, places["ELinkCall"], 1 if elink else 0)
    struct.pack_into("<I", f.data, places["SLinkCall"], 1 if slink else 0)
    struct.pack_into("<I", f.data, places["XLinkKeyName"], f.add_string(key))
    struct.pack_into("<I", f.data, 0x08, f.add_string(name))
    return bytes(f.data)


def root_flags(data):
    """{node index: True when it has ROOT_FLAG} of an AI file, and the first command's root index."""
    f = _File(data)
    base = HEADER + COMMAND * f.commands
    (root,) = struct.unpack_from("<h", f.data, HEADER + 0x14)
    return {i: bool(f.data[base + NODE * i + NODE_FLAGS] & ROOT_FLAG) for i in range(f.nodes)}, root


def describe(data):
    """(root node name, XLinkKeyName, ELinkCall, SLinkCall, file name) of a one-shot root."""
    f = _File(data)
    (root,) = struct.unpack_from("<h", f.data, HEADER + 0x14)

    def value(p):
        return struct.unpack_from("<I", f.data, f.param(p))[0]

    return (f.node_names()[root], f.string(value("XLinkKeyName")), bool(value("ELinkCall")),
            bool(value("SLinkCall")), f.string(struct.unpack_from("<I", f.data, 0x08)[0]))


def command_names(data):
    """The names of an AI file's commands (an action root's are the moves it plays: `BasicAttack`, `Jump:ToBehind`)."""
    f = _File(data)
    return [f.string(struct.unpack_from("<I", f.data, HEADER + COMMAND * i)[0]) for i in range(f.commands)]


def node_names(data):
    """The type names of an AI file's nodes, in order (e.g. `ExecuteBSAInvokeActionVerbWithArgs`)."""
    return list(_File(data).node_names())


def count_nodes(data, name):
    """How many nodes of an AI file are of type `name` (e.g. `ExecuteBSAInvokeActionVerbWithArgs`)."""
    return sum(1 for n in _File(data).node_names() if n == name)


def int_params(data, name):
    """The values of every immediate parameter called `name` (e.g. each node's `ActionVerb`, the game's action verb
    number), as a list."""
    f = _File(data)
    offset = f.find_string(name)
    if offset is None:
        return []
    start = HEADER + COMMAND * f.commands + NODE * f.nodes
    return [struct.unpack_from("<I", f.data, a + 0x0C)[0] for a in range(start, f.pool - 0x0F, 4)
            if struct.unpack_from("<II", f.data, a) == (offset, 0xFFFF)]


# A node's body (its +0x14 offset, row 342 rc17j): 6 immediate + 12 input/output parameter lists (8 bytes each), then
# 10 link kinds as (u8 count, u8 first), then one u32 offset per link. A link: u32 node index, u32 name (string
# offset), u32, u32 value. A SelectorBSABrainVerbUpdater's standard links (kind 2) are named `__CHILD_ENUM[k]` with the
# brain verb (the game's BrainVerb enum number) as value, and `__CHILD_ENUM_OTHER` (the child for any other verb).
NODE_BODY = 0x14
BODY_LINKS = 0x90
LINK_KINDS = 10
STANDARD_LINK = 2
BRAIN_SELECTOR = "SelectorBSABrainVerbUpdater"
CASE_PREFIX = "__CHILD_ENUM["


def brain_verb_cases(data):
    """[(selector node index, {brain verb: child node index})] for every SelectorBSABrainVerbUpdater of an AI file (a
    brain root): the brain verbs each one handles (any other takes its __CHILD_ENUM_OTHER child)."""
    f = _File(data)
    base = HEADER + COMMAND * f.commands
    names = f.node_names()
    out = []
    for i, name in enumerate(names):
        if name != BRAIN_SELECTOR:
            continue
        (body,) = struct.unpack_from("<I", f.data, base + NODE * i + NODE_BODY)
        counts = body + BODY_LINKS
        if not base + NODE * f.nodes <= body or counts + 2 * LINK_KINDS > f.pool:
            raise AinbError(f"node {i}'s body out of place")
        kinds = [(f.data[counts + 2 * k], f.data[counts + 2 * k + 1]) for k in range(LINK_KINDS)]
        total = sum(c for c, _ in kinds)
        offsets = struct.unpack_from(f"<{total}I", f.data, counts + 2 * LINK_KINDS)
        cases = {}
        at = 0
        for kind, (count, _) in enumerate(kinds):
            for link in offsets[at:at + count]:
                if not 0 <= link <= f.pool - 0x10:
                    raise AinbError(f"node {i}'s link out of place")
                child, label, _, value = struct.unpack_from("<IIII", f.data, link)
                if kind == STANDARD_LINK and f.string(label).startswith(CASE_PREFIX):
                    if child >= f.nodes:
                        raise AinbError(f"node {i}'s case {value} names no node")
                    cases[value] = child
            at += count
        out.append((i, cases))
    return out
