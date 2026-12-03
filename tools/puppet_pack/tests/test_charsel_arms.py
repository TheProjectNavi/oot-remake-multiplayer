"""Row 314: Character Select skins' arm stubs folded for the hand IK (puppet_pack/charsel_arms.py)."""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import charsel_arms as ca  # noqa: E402

FMDL_AT, FSKL_AT, BONES_AT = 0x100, 0x180, 0x200


def model(bones):
    """A model file shaped as the game's, as charsel_arms reads one: `bones` = [(name, parent, translate, extra)],
    extra: {"rotate": (x, y, z), "scale": (x, y, z), "smooth": n}."""
    strings_at = BONES_AT + len(bones) * ca.BONE_SIZE
    pool = bytearray()
    ptrs = []
    for name, *_ in bones:
        ptrs.append(strings_at + len(pool))
        b = name.encode()
        pool += struct.pack("<H", len(b)) + b + b"\0"
        pool += b"\0" * (-len(pool) % 2)
    raw = bytearray(strings_at + len(pool))
    raw[:8] = ca.FRES
    struct.pack_into("<Q", raw, ca.MODELS_AT, FMDL_AT)
    struct.pack_into("<H", raw, ca.MODEL_COUNT_AT, 1)
    raw[FMDL_AT:FMDL_AT + 4] = b"FMDL"
    struct.pack_into("<Q", raw, FMDL_AT + ca.FMDL_SKELETON_AT, FSKL_AT)
    raw[FSKL_AT:FSKL_AT + 4] = b"FSKL"
    struct.pack_into("<Q", raw, FSKL_AT + ca.FSKL_BONES_AT, BONES_AT)
    struct.pack_into("<H", raw, FSKL_AT + ca.FSKL_COUNT_AT, len(bones))
    for i, (name, parent, t, extra) in enumerate(bones):
        o = BONES_AT + i * ca.BONE_SIZE
        struct.pack_into("<Q", raw, o + ca.B_NAME, ptrs[i])
        struct.pack_into("<Hhhh", raw, o + ca.B_INDEX, i, parent, extra.get("smooth", -1), -1)
        struct.pack_into("<I", raw, o + ca.B_FLAGS, 0x03801001 | ca.FLAG_TRANSLATE_ZERO * (t == (0, 0, 0)))
        struct.pack_into("<3f", raw, o + ca.B_SCALE, *extra.get("scale", (1.0, 1.0, 1.0)))
        struct.pack_into("<4f", raw, o + ca.B_ROTATE, *extra.get("rotate", (0.0, 0.0, 0.0)), 1.0)
        struct.pack_into("<3f", raw, o + ca.B_TRANSLATE, *t)
    raw[strings_at:] = pool
    return bytes(raw)


def arm(side, stub_wrist=None, stub_arm2=None, extra_child=False):
    """Snail's arm chain for one side: Clavicle < Fx_Arm_1 < Arm_1 < Fx_Arm_2 < Arm_2 < Fx_Wrist < Wrist."""
    s = side
    out = [("Clavicle_" + s, 0, (0.18, 0, 0), {}),
           ("Fx_Arm_1_" + s, None, (0.017, 0, -0.032), {}), ("Arm_1_" + s, None, (0.14, 0, 0.022), {"smooth": 1}),
           ("Fx_Arm_2_" + s, None, (0.027, 0, 0), stub_arm2 or {}), ("Arm_2_" + s, None, (0.236, 0, 0), {"smooth": 2}),
           ("Fx_Wrist_" + s, None, (0.008, 0, 0), stub_wrist or {}), ("Wrist_" + s, None, (0.245, 0, 0), {"smooth": 3})]
    if extra_child:
        out.append(("Nx_Ph_Elbow_" + s, "Fx_Wrist_" + s, (0, -0.04, 0), {}))
    return out


def skeleton(*chains):
    flat = [("Root", -1, (0, 0, 0), {})]
    for chain in chains:
        prev = None
        for name, parent, t, extra in chain:
            if parent is None:
                parent = prev
            if isinstance(parent, str):
                parent = [n for n, *_ in flat].index(parent)
            flat.append((name, parent, t, extra))
            prev = len(flat) - 1
    return model(flat)


def read(raw):
    at, names, parents = ca.bones(raw)
    trans = {n: struct.unpack_from("<3f", raw, at + i * ca.BONE_SIZE + ca.B_TRANSLATE) for i, n in enumerate(names)}
    return {n: names[p] if p >= 0 else None for n, p in zip(names, parents)}, trans


class FoldTest(unittest.TestCase):
    def test_both_arms_folded_as_the_hand_ik_wants(self):
        raw = skeleton(arm("L"), arm("R"))
        new, k = ca.fold(raw)
        self.assertEqual(k, 4)
        self.assertEqual(len(new), len(raw))
        par, t = read(new)
        for s in "LR":
            self.assertEqual(par["Wrist_" + s], "Arm_2_" + s)     # the IK's middle joint is the elbow
            self.assertEqual(par["Arm_2_" + s], "Arm_1_" + s)     # and its root the shoulder
            self.assertEqual(par["Arm_1_" + s], "Fx_Arm_1_" + s)  # (Arm_1's stub: not in the two-bone chain)
            self.assertAlmostEqual(t["Arm_2_" + s][0], 0.263, places=6)   # stub + joint: the same place in the world
            self.assertAlmostEqual(t["Wrist_" + s][0], 0.253, places=6)
            self.assertEqual(par["Fx_Wrist_" + s], "Arm_2_" + s)  # the stub stays, a leaf
        at, names, _ = ca.bones(new)
        flags = struct.unpack_from("<I", new, at + names.index("Wrist_L") * ca.BONE_SIZE + ca.B_FLAGS)[0]
        self.assertFalse(flags & ca.FLAG_TRANSLATE_ZERO)
        # Nothing else changed: only the two joints' records of each arm.
        diff = [i for i in range(len(raw)) if raw[i] != new[i]]
        rec = {(i - at) // ca.BONE_SIZE for i in diff}
        self.assertEqual({names[r] for r in rec}, {"Arm_2_L", "Wrist_L", "Arm_2_R", "Wrist_R"})

    def test_again_changes_nothing(self):
        once, _ = ca.fold(skeleton(arm("L"), arm("R")))
        twice, k = ca.fold(once)
        self.assertEqual((twice, k), (once, 0))

    def test_a_stub_that_is_not_a_plain_offset_is_left(self):
        for stub in ({"rotate": (0.0, 0.3, 0.0)}, {"scale": (1.2, 1.2, 1.2)}, {"smooth": 9}):
            new, k = ca.fold(skeleton(arm("L", stub_wrist=stub)))
            par, _ = read(new)
            self.assertEqual(par["Wrist_L"], "Fx_Wrist_L", stub)
            self.assertEqual(par["Arm_2_L"], "Arm_1_L", stub)     # the other stub of that arm is still folded
            self.assertEqual(k, 1)
        new, k = ca.fold(skeleton(arm("L", extra_child=True)))   # a stub something else hangs on
        self.assertEqual(read(new)[0]["Wrist_L"], "Fx_Wrist_L")

    def test_a_rig_without_stubs_or_not_a_model(self):
        plain = model([("Root", -1, (0, 0, 0), {}), ("Arm_1_L", 0, (0.1, 0, 0), {}), ("Arm_2_L", 1, (0.2, 0, 0), {}),
                       ("Wrist_L", 2, (0.2, 0, 0), {})])
        self.assertEqual(ca.fold(plain), (plain, 0))
        with self.assertRaises(ValueError):
            ca.fold(b"not a model" * 40)

    def test_folder_only_character_models_unpacked_files(self):
        with tempfile.TemporaryDirectory() as d:
            m = os.path.join(d, "romfs", "Model")
            os.makedirs(m)
            raw = skeleton(arm("L"), arm("R"))
            for n in ("Player_Adult_C011.Player_Adult.bfres.zs", "Player_Child_C002.Player_Child.bfres.zs",
                      "Player_Adult.Player_Adult.bfres.zs", "Player_Adult_01_Animation.Skeleton.bfres.zs"):
                with open(os.path.join(m, n), "wb") as f:
                    f.write(raw)
            self.assertEqual(ca.fold_folder(d, os.path.join(d, "no-game"), log=lambda *_: None), (2, 8))
            with open(os.path.join(m, "Player_Adult.Player_Adult.bfres.zs"), "rb") as f:
                self.assertEqual(f.read(), raw)                    # Link's own model: not a character's
            with open(os.path.join(m, "Player_Child_C002.Player_Child.bfres.zs"), "rb") as f:
                self.assertEqual(read(f.read())[0]["Wrist_R"], "Arm_2_R")
            self.assertEqual(sorted(os.listdir(m))[0], "Player_Adult.Player_Adult.bfres.zs")  # (no .tmp left)
            self.assertEqual(len(os.listdir(m)), 4)
            self.assertEqual(ca.fold_folder(d, os.path.join(d, "no-game"), log=lambda *_: None), (0, 0))


if __name__ == "__main__":
    unittest.main()
