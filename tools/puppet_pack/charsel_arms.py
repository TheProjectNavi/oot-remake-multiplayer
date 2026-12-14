"""Row 314: Character Select skins' arms as the game's hand IK expects them (the kit runs this on the mod's folder).

Player report (0.12.0): with some skins, as an adult, the arms move very weird.

Why. Snail's rig (his tools/npcrig.py, step 1) gives every joint of a character a static parent "Fx_<joint>" that
carries the character's bone length (character offset - Link offset). The game's IK solvers name only the END bone and
take its parent and grandparent as the middle and root joints. For the FEET he found it himself (his NOTES, "The
ankles"; npcrig step 5): the foot IK (Phive/FootIKParam/Player, IKBone Ankle_L/R) bent the Fx_Ankle stub below the knee
instead of the knee, and his rig now makes Leg_1 -> Leg_2 -> Ankle direct parents (the character's length then comes
from the model through the clips' retargeting, AnimationParam IsRetarget, which his packs turn on for every set).
The ARMS kept the stubs: on 114 of his 116 characters (both ages, read from the installed files)
Wrist_L < Fx_Wrist_L < Arm_2_L < Fx_Arm_2_L < Arm_1_L. The hand IK (Phive/HandIKParam/Player and Player_Child:
HandTwoBoneIKSolverParam, IKBone Wrist_L / Wrist_R, UseClavicle false) then turns Fx_Wrist (a 1-11 cm stub) as the
forearm and Arm_2 as the upper arm: the arm bends at the wrist and the elbow swings like a shoulder. The adult reaches
that IK in moves a child never does: the bow, hookshot and hammer (HandIKSettingsParam Player_Delay_Bow / _Hook /
_Hammer), Epona (Player_HorseRideOn_L/R, Player_HorseHorn) and the big lifts (Player_Lift*); climbing, ladders, blocks
and doors use it at both ages.

The fix is his leg fix for the arms: each stub "Fx_Arm_2_<side>" and "Fx_Wrist_<side>" is folded into its joint. The
joint hangs under the stub's parent (Arm_1, Arm_2) and its translation becomes stub + joint. A stub is only folded when
it is exactly a static offset: no rotation, scale one, no skin weights, one child (its joint), its parent the joint the
chain wants; then the joint's rest place in the world, every inverse bind matrix and the mesh stay as they were, and
nothing but two bone records per arm changes (same length: the size table stays right). The stub stays in the bone
list as a leaf (no bone is removed or renumbered). Running it again changes nothing (an arm already folded has no stub
above its joint). A model of another shape is left alone.

    charsel_arms.py --mod <Character Select folder> --romfs <the game's RomFS>

Every Model/Player_<Age>_C<nnn>.Player_<Age>.bfres.zs of the folder; a changed file is written to a new file that
then replaces it (a folder the kit made with links shares no bytes with the one it came from). Exit 0 (one line says
how many files and arms), 2 when it could not read what it needs. Tests: tests/test_charsel_arms.py.
"""
import argparse
import os
import re
import struct
import sys

MODEL_FILE = re.compile(r"^Player_(Adult|Child)_C\d{3}\.Player_(Adult|Child)\.bfres\.zs$")

# FRES (v0.10, the game's): header +0x28 the model array (FMDL records), +0xDC the model count; FMDL +0x18 its FSKL;
# FSKL +0x10 the bone array, +0x38 the bone count (u16). A bone record is 0x58 bytes: +0x00 name (a pointer to a u16
# length and the text), +0x20 index (u16), +0x22 parent (i16), +0x24 smooth matrix, +0x26 rigid matrix (i16, -1 none),
# +0x2C flags (u32), +0x30 scale (3 f32), +0x3C rotation (Euler XYZ, 4 f32), +0x4C translation (3 f32).
# (Layout as Snail's tools/bfres.py reads and round-trips it, MIT; checked on the game's player models.)
FRES = b"FRES    "
MODELS_AT, MODEL_COUNT_AT = 0x28, 0xDC
FMDL_SKELETON_AT = 0x18
FSKL_BONES_AT, FSKL_COUNT_AT = 0x10, 0x38
BONE_SIZE = 0x58
B_NAME, B_INDEX, B_PARENT, B_SMOOTH, B_RIGID, B_FLAGS = 0x00, 0x20, 0x22, 0x24, 0x26, 0x2C
B_SCALE, B_ROTATE, B_TRANSLATE = 0x30, 0x3C, 0x4C
FLAG_TRANSLATE_ZERO = 1 << 27   # a hint "translation is zero"; never wrong when clear
STUB = "Fx_"
# (joint, the parent the hand IK's chain wants for it) per side
ARM_CHAIN = (("Arm_2", "Arm_1"), ("Wrist", "Arm_2"))
EPS = 1e-6


def _q(raw, at):
    return struct.unpack_from("<Q", raw, at)[0]


def _name(raw, ptr):
    if not 0 <= ptr <= len(raw) - 2:
        raise ValueError("a bone name points outside the file")
    n = struct.unpack_from("<H", raw, ptr)[0]
    return bytes(raw[ptr + 2:ptr + 2 + n]).decode("utf-8", "replace")


def bones(raw):
    """(the bone array's offset, [bone names], [parent indices]) of the file's first model; ValueError when the file is
    not a model file shaped as the game's."""
    if len(raw) < 0x100 or raw[:8] != FRES:
        raise ValueError("not a model file")
    if struct.unpack_from("<H", raw, MODEL_COUNT_AT)[0] < 1:
        raise ValueError("no model in the file")
    fm = _q(raw, MODELS_AT)
    if fm + 0x78 > len(raw) or raw[fm:fm + 4] != b"FMDL":
        raise ValueError("no FMDL")
    skl = _q(raw, fm + FMDL_SKELETON_AT)
    if skl + 0x40 > len(raw) or raw[skl:skl + 4] != b"FSKL":
        raise ValueError("no FSKL")
    at = _q(raw, skl + FSKL_BONES_AT)
    count = struct.unpack_from("<H", raw, skl + FSKL_COUNT_AT)[0]
    if at + count * BONE_SIZE > len(raw):
        raise ValueError("the bone array runs past the file")
    names, parents = [], []
    for i in range(count):
        o = at + i * BONE_SIZE
        if struct.unpack_from("<H", raw, o + B_INDEX)[0] != i:
            raise ValueError(f"bone {i} has another index")
        names.append(_name(raw, _q(raw, o + B_NAME)))
        parents.append(struct.unpack_from("<h", raw, o + B_PARENT)[0])
    return at, names, parents


def fold(raw):
    """(the model file `raw` (unpacked) with every arm stub folded into its joint, the number of stubs folded).
    The bytes as they were and 0 when there is nothing to fold."""
    at, names, parents = bones(raw)
    index = {n: i for i, n in enumerate(names)}
    out = bytearray(raw)
    folded = 0
    for side in ("L", "R"):
        for joint, want in ARM_CHAIN:
            j = index.get(f"{joint}_{side}")
            s = index.get(f"{STUB}{joint}_{side}")
            w = index.get(f"{want}_{side}")
            if j is None or s is None or w is None or parents[j] != s or parents[s] != w or not w < j:
                continue
            so = at + s * BONE_SIZE
            jo = at + j * BONE_SIZE
            if [k for k, p in enumerate(parents) if p == s] != [j]:
                continue
            if struct.unpack_from("<hh", raw, so + B_SMOOTH) != (-1, -1):
                continue
            scale = struct.unpack_from("<3f", raw, so + B_SCALE)
            rot = struct.unpack_from("<3f", raw, so + B_ROTATE)
            if any(abs(v - 1.0) > EPS for v in scale) or any(abs(v) > EPS for v in rot):
                continue
            st = struct.unpack_from("<3f", raw, so + B_TRANSLATE)
            jt = struct.unpack_from("<3f", raw, jo + B_TRANSLATE)
            struct.pack_into("<h", out, jo + B_PARENT, w)
            struct.pack_into("<3f", out, jo + B_TRANSLATE, *(a + b for a, b in zip(st, jt)))
            flags = struct.unpack_from("<I", out, jo + B_FLAGS)[0]
            struct.pack_into("<I", out, jo + B_FLAGS, flags & ~FLAG_TRANSLATE_ZERO)
            parents[j] = w
            folded += 1
    return (bytes(out), folded) if folded else (raw, 0)


def _dict_name(dicts, did):
    for name, d in dicts.by_name.items():
        if d.dict_id() == did:
            return name
    raise ValueError(f"no dictionary with id {did}")


def fold_folder(mod, game_romfs, log=print):
    """Fold the arms of every character model in `mod`/romfs/Model. Returns (files changed, stubs folded)."""
    from .zs import Dicts, ZSTD_MAGIC, frame_dict_id

    models = os.path.join(mod, "romfs", "Model")
    if not os.path.isdir(models):
        return 0, 0
    dicts = None
    files = stubs = 0
    for n in sorted(os.listdir(models)):
        if not MODEL_FILE.match(n):
            continue
        path = os.path.join(models, n)
        with open(path, "rb") as f:
            data = f.read()
        packed = data[:4] == ZSTD_MAGIC
        if packed and dicts is None:
            dicts = Dicts.from_romfs(game_romfs)
        raw = dicts.decompress(data) if packed else data
        try:
            new, k = fold(raw)
        except ValueError as e:
            log(f"character arms: {n} left as it is ({e})")
            continue
        if not k:
            continue
        if packed:
            did = frame_dict_id(data)
            new = dicts.compress(new, _dict_name(dicts, did) if did else None)
        tmp = path + ".arms.tmp"
        with open(tmp, "wb") as f:
            f.write(new)
        os.replace(tmp, path)
        files += 1
        stubs += k
    return files, stubs


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    ap.add_argument("--mod", required=True)
    ap.add_argument("--romfs", required=True)
    a = ap.parse_args(argv)
    try:
        files, stubs = fold_folder(a.mod, a.romfs)
    except (OSError, ValueError, KeyError) as e:
        print(f"character arms: could not fold the arms ({e})")
        return 2
    print(f"character arms: {stubs} arm joints in {files} character models now follow the hand IK")
    return 0


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    from puppet_pack import charsel_arms as _self  # (relative imports: run as the package's module)
    sys.exit(_self.main())
