"""Tests for the enemy forms' actors (row 342, enemy_forms.py). Synthetic data only: no game files.

    python tools/puppet_pack/tests/test_enemy_forms.py
"""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from puppet_pack import build, byml, enemy_forms, rstb  # noqa: E402
from puppet_pack.boss_beaten import murmur3  # noqa: E402

LAND = 860217336     # Enemy_Stalchild_LandBattle's brain verb (romfs SchedulerParam)
EVENT = 1811304898   # EnemyBase_EventAIAndHidden's
OTHER = 12345        # a brain verb of another container (kept: the scheduler is kept whole)

AP = "Actor/Enemy_Stalchild.engine__actor__ActorParam.bgyml"
BASE = "Actor/EnemyBase.engine__actor__ActorParam.bgyml"
BSA = "Component/BSAParam/Enemy_Stalchild.game__component__BSAParam.bgyml"
SCHED = "BSA/SchedulerParam/Enemy_Stalchild.game__bsa__SchedulerParam.bgyml"
AI = "AI/Enemy_Stalchild.action.root.ainb"
PRES_DIR = "Component/BattlePresentationParam/"
PRES_SUFFIX = ".game__component__BattlePresentationParam.bgyml"
NO_BGM = PRES_DIR + "EnemyNoBattleBgm" + PRES_SUFFIX
MID_BOSS = PRES_DIR + "Enemy_IronKnuckle_Pair" + PRES_SUFFIX
PLAYER_AFF = "Component/AffiliationParam/Player.game__component__AffiliationParam.bgyml"
PLAYER_BB = "Component/Blackboard/BlackboardParamTable/ComponentAffiliation.engine__component__BlackboardParamTable.bgyml"


def enemy_members():
    return {
        BASE: byml.dumps({"Components": {
            "AffiliationRef": "?Component/AffiliationParam/EnemyCommon.game__component__AffiliationParam.bgyml",
            "DropRef": "?Component/DropParam/Drop_LowLevelEnemy_00.game__component__DropParam.bgyml"}}),
        AP: byml.dumps({"$parent": "Work/Actor/EnemyBase.engine__actor__ActorParam.gyml", "Components": {
            "BSARef": "?" + BSA,
            "ActorGameDataSetting": "?Component/ActorGameDataSetting/BancResetNoItemWarp.game__component__ActorGameDataSetting.bgyml",
            "ModelInfoRef": "?Component/ModelInfo/Enemy_Stalchild.engine__component__ModelInfo.bgyml",
            # A mid-boss presentation (as Enemy_IronKnuckle_Black's in the romfs): never the form's.
            "BattlePresentationRef": "?" + MID_BOSS}}),
        MID_BOSS: byml.dumps({"$parent": "Work/" + PRES_DIR + "EnemyMiddleBoss" + PRES_SUFFIX[:-6] + ".gyml",
                              "BattleGroupNameHash": byml.UInt(1853412701), "IsEnabledBattleGroup": True}),
        NO_BGM: byml.dumps({"BattlePresentationConditionList": []}),
        BSA: byml.dumps({"ActionSlotMainAin": "Work/AI/Root/Enemy_Stalchild.action.root.ain",
                         "BrainAinPath": "Work/AI/Root/Enemy_Stalchild.brain.root.ain",
                         "SchedulerParamPath": "Work/BSA/SchedulerParam/Enemy_Stalchild.game__bsa__SchedulerParam.gyml"}),
        SCHED: byml.dumps({"BrainVerbs": [
            {"ActionSeqContainer": "Work/Game/BSA/ActionSeqContainer/Enemy_Stalchild_LandBattle.game__bsa__ActionSeqContainer.gyml",
             "BrainVerb": byml.UInt(LAND), "EnterProcs": [], "LeaveProcs": []},
            {"ActionSeqContainer": "Work/Game/BSA/ActionSeqContainer/EnemyBase_EventAIAndHidden.game__bsa__ActionSeqContainer.gyml",
             "BrainVerb": byml.UInt(EVENT), "EnterProcs": [], "LeaveProcs": []},
            {"ActionSeqContainer": "Work/Game/BSA/ActionSeqContainer/EnemyBase_Wander.game__bsa__ActionSeqContainer.gyml",
             "BrainVerb": byml.UInt(OTHER), "EnterProcs": [], "LeaveProcs": []}],
            "UseCustomScheduler": False}),
        AI: b"AIB fake",
        "Component/ModelInfo/Enemy_Stalchild.engine__component__ModelInfo.bgyml": byml.dumps({"FmdbName": "x"}),
    }


def player():
    members = {
        PLAYER_AFF: byml.dumps({"BlackboardTableRef": "Work/" + PLAYER_BB[:-6] + ".gyml", "DefaultAffiliation": byml.UInt(1)}),
        PLAYER_BB: byml.dumps({}),
    }
    return members, {"AffiliationRef": "?" + PLAYER_AFF}


def form(members=None, player_parts=None):
    pm, pc = player_parts or player()
    return enemy_forms.build_form(members or enemy_members(), "Enemy_Stalchild", "CoopForm_Stalchild", pm, pc,
                                  build.flatten_actor_param, build.collect_members, build.ref_to_member,
                                  build.actor_param_path)


def hook_kinds():
    """The rows of lichii/hook/coop_enemy_forms_kinds.h kKinds: (enemy, actor, {nonzero verbs})."""
    import re
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
    with open(os.path.join(root, "lichii", "hook", "coop_enemy_forms_kinds.h"), encoding="utf-8") as f:
        text = f.read()
    table = text[text.index("kKinds{{"):text.index("}};", text.index("kKinds{{"))]
    rows = []
    for m in re.finditer(r'\{\.enemy = "(\w+)", \.actor = "(\w+)",(.*?)\}', table, re.S):
        fields = dict(re.findall(r"\.(\w+) = (-?\d+)\b(?![.f])", m.group(3)))
        verbs = {int(fields[k]) for k in ("walk", "run", "attack", "a_verb", "a_back", "r_verb") if int(fields[k])}
        rows.append((m.group(1), m.group(2), verbs))
    return rows


def fake_ainb(commands=(), nodes=(), verbs=()):
    """A minimal AI file as ainb.py reads one: commands (names), nodes (type names) and `ActionVerb` immediate
    parameters with `verbs` (0x10 each after the nodes: name, 0x0000ffff, type, value), the string pool last."""
    import struct
    strings = b""
    offsets = {}
    for n in list(commands) + list(nodes) + (["ActionVerb"] if verbs else []):
        if n not in offsets:
            offsets[n] = len(strings)
            strings += n.encode() + b"\0"
    head = bytearray(0x74)
    head[0:4] = b"AIB "
    pool = 0x74 + 0x18 * len(commands) + 0x3C * len(nodes) + 0x10 * len(verbs)
    struct.pack_into("<IIII", head, 4, 0x408, 0, len(commands), len(nodes))
    struct.pack_into("<I", head, 0x24, pool)
    body = bytearray()
    for c in commands:
        e = bytearray(0x18)
        struct.pack_into("<I", e, 0, offsets[c])
        body += e
    for n in nodes:
        e = bytearray(0x3C)
        struct.pack_into("<I", e, 8, offsets[n])
        body += e
    for v in verbs:
        body += struct.pack("<IIII", offsets["ActionVerb"], 0xFFFF, 0x800000, v)
    return bytes(head + body + strings)


def fake_brain_root(selectors=((12, 44, 62),), other=True, extra=()):
    """A minimal brain root as ainb.brain_verb_cases reads one (the game's layout, Enemy_Wolfos.brain.root of the dump):
    one SelectorBSABrainVerbUpdater per entry of `selectors` with a standard link `__CHILD_ENUM[k]` per brain verb
    (the game's BrainVerb enum number as the link's value) to one dummy child each, and its __CHILD_ENUM_OTHER link to
    an Alert node (type 10) when `other`, then one plain node per type name in `extra` (a node the brain root also
    runs, e.g. a `<X>.module`). Bodies after the nodes, the string pool last."""
    import struct
    names = ["Root", "SelectorBSABrainVerbUpdater", "ExecuteGenericDummyAction", "", "__CHILD_ENUM[0]",
             "__CHILD_ENUM_OTHER"] + list(extra)
    offsets, strings = {}, b""
    for n in names:
        if n in offsets:
            continue
        offsets[n] = len(strings)
        strings += n.encode() + b"\0"
    nodes = []  # (type, name, cases or None)
    for cases in selectors:
        nodes.append((0, "SelectorBSABrainVerbUpdater", tuple(cases)))
    first_child = len(nodes)
    nodes += [(0, "ExecuteGenericDummyAction", None) for c in selectors for _ in c]
    alert = len(nodes)
    nodes.append((10, "", None))
    nodes += [(0, n, None) for n in extra]
    base = 0x74 + 0x18
    out = bytearray(base + 0x3C * len(nodes))
    out[0:4] = b"AIB "
    struct.pack_into("<IIII", out, 4, 0x408, 0, 1, len(nodes))
    struct.pack_into("<I", out, 0x74, offsets["Root"])
    child = first_child
    for i, (typ, name, cases) in enumerate(nodes):
        struct.pack_into("<HH", out, base + 0x3C * i, typ, i)
        struct.pack_into("<I", out, base + 0x3C * i + 8, offsets[name])
        if cases is None:
            continue
        struct.pack_into("<I", out, base + 0x3C * i + 0x14, len(out))
        links = [(child + k, "__CHILD_ENUM[0]", v) for k, v in enumerate(cases)]
        child += len(cases)
        if other:
            links.append((alert, "__CHILD_ENUM_OTHER", 0))
        counts = bytearray(20)
        counts[2 * 2] = len(links)  # (all standard links, kind 2)
        out += bytes(0x90) + counts
        table = len(out)
        out += bytes(4 * len(links))
        for k, (node, label, value) in enumerate(links):
            struct.pack_into("<I", out, table + 4 * k, len(out))
            out += struct.pack("<IIII", node, offsets[label], 0, value)
    struct.pack_into("<I", out, 0x24, len(out))
    return bytes(out + strings)


BRAIN = "AI/Enemy_Stalchild.brain.root.ainb"
CONT = "Game/BSA/ActionSeqContainer/Enemy_Stalchild_LandBattle.game__bsa__ActionSeqContainer.bgyml"
FIGHT_AI = "AI/Enemy_Stalchild_LandBattle.actionseq.root.ainb"
STALCHILD_MOVES = ["Walk", "Run", "BasicAttack", "Disappear", "Appear", "Wait"]
STALCHILD_ASKS = (1, 40, 96, 112)  # its fight AI's ActionVerbs (Appear 95: the container's Simple, below)


def checked_members(fight_nodes=("ExecuteBSAInvokeActionVerbWithArgs",), commands=STALCHILD_MOVES, fight_in_pack=True,
                    asks=STALCHILD_ASKS, simple_verb="Appear", brain=None):
    m = enemy_members()
    m[AI] = fake_ainb(commands=commands, nodes=("ExecuteGenericDummyAction",))
    m[CONT] = byml.dumps({"ActionSeqs": [
        {"$type": "game__bsa__ActionSeq_Simple", "AinPath": "Work/AI/Root/Simple.actionseq.root.ain",
         "ActionVerb": byml.UInt(murmur3(simple_verb))},
        {"$type": "game__bsa__ActionSeq_RangeKeepMove",
         "AinPath": "Work/AI/Root/Enemy_Stalchild_LandBattle.actionseq.root.ain"}]})
    fight = fake_ainb(nodes=("QueryBSAGetActionVerb",) + tuple(fight_nodes), verbs=asks)
    gai = {BRAIN: fake_brain_root() if brain is None else brain}  # (the game's brain roots are in AI.Global)
    (m if fight_in_pack else gai)[FIGHT_AI] = fight
    return m, gai


def check(members, gai, name="CoopForm_Stalchild"):
    return enemy_forms.check_form(members, "Enemy_Stalchild", name, gai, build.flatten_actor_param,
                                  build.ref_to_member)


class CheckFormTest(unittest.TestCase):
    """A kind is made only when the game can drive it (forms-kinds-342): its fight AI names an ask node and its
    action root plays every move the hook asks."""

    def test_a_drivable_kind_passes(self):
        m, gai = checked_members()
        self.assertEqual(check(m, gai), 1)

    def test_a_fight_ai_without_an_ask_node_is_left_out(self):
        # (0.13.0 rc2's 7 s drop back: a container whose AI asks no move names no node)
        m, gai = checked_members(fight_nodes=())
        with self.assertRaisesRegex(enemy_forms.FormError, "names no node"):
            check(m, gai)

    def test_a_fight_ai_in_ai_global_counts_only_with_it(self):
        m, gai = checked_members(fight_in_pack=False)
        self.assertEqual(check(m, gai), 1)
        with self.assertRaises(enemy_forms.FormError):
            check(m, {BRAIN: gai[BRAIN]})

    def test_a_move_the_action_root_lacks_is_left_out(self):
        m, gai = checked_members(commands=["Walk", "Run", "BasicAttack", "Disappear", "Appear:Fast", "Wait"])
        with self.assertRaisesRegex(enemy_forms.FormError, "no Appear command"):
            check(m, gai)  # (a variation is not the plain command the hook asks)

    def test_no_fight_container_or_unknown_kind(self):
        m, gai = checked_members()
        sched = byml.loads(m[SCHED])
        sched["BrainVerbs"] = [v for v in sched["BrainVerbs"] if enemy_forms._num(v["BrainVerb"]) != LAND]
        m[SCHED] = byml.dumps(sched)
        with self.assertRaisesRegex(enemy_forms.FormError, "no LandBattle"):
            check(m, gai)
        with self.assertRaisesRegex(enemy_forms.FormError, "not a kind"):
            check(*checked_members(), name="CoopForm_Nothing")
        m, gai = checked_members()
        del m[CONT]
        with self.assertRaises(enemy_forms.FormError):
            check(m, gai)

    def test_every_move_must_be_one_its_own_ai_asks(self):
        # (review-a105-3: a move the enemy's AI never asks may need what only its AI sets up)
        m, gai = checked_members(asks=(40, 96, 112), simple_verb="Appear")
        with self.assertRaisesRegex(enemy_forms.FormError, "asks Walk"):
            check(m, gai)
        m, gai = checked_members(simple_verb="Wait")
        with self.assertRaisesRegex(enemy_forms.FormError, "asks Appear"):
            check(m, gai)  # Appear only asked by the Simple container's own verb
        m, gai = checked_members(fight_in_pack=False)
        self.assertEqual(check(m, gai), 1)  # asks read from AI.Global too
        m, gai = checked_members()
        self.assertEqual(enemy_forms.asked_verbs(m, gai, byml.loads(m[BSA]), build.ref_to_member, {"Appear": 95}),
                         {1, 40, 95, 96, 112})

    def test_a_kind_whose_ai_starts_an_event_or_writes_gamedata_is_left_out(self):
        # P7 (review-a105-6): Nabooru's Iron Knuckle and the Gerudo Thief start their fight event from the brain root
        # (BossCommon.StartEvent.module); the Thief's InterruptDie writes its GameData (a save write). A form must not.
        self.assertEqual(enemy_forms.FORM_REFUSED_NODES, ("StartEvent", "SetNonStructGameData", "SetGameData"))
        for node in ("BossCommon.StartEvent.module", "OneShotSetNonStructGameDataBool"):
            with self.subTest(node=node):
                m, gai = checked_members()
                m[BRAIN] = fake_brain_root(extra=(node,))
                with self.assertRaisesRegex(enemy_forms.FormError, "starts an event or writes GameData"):
                    check(m, gai)
                # ... also in a file only AI.Global holds (a container's fight AI)
                m, gai = checked_members(fight_in_pack=False,
                                         fight_nodes=("ExecuteBSAInvokeActionVerbWithArgs", node))
                with self.assertRaisesRegex(enemy_forms.FormError, FIGHT_AI):
                    check(m, gai)
        m, gai = checked_members()
        self.assertEqual(enemy_forms.refused_nodes(m, gai, byml.loads(m[BSA])), [])
        self.assertEqual(check(m, gai), 1)  # a plain query or dummy node is fine

    def test_the_refused_nodes_are_looked_for_in_every_kept_ai_file(self):
        # review-a105-6 (dbe8b3668): every BSAParam root (ActionSlotSubAin, PostSensorUtilityAinPath ... in AI.Global)
        # and every module a node runs (`<X>.module`, followed recursively: pack first, then AI.Global).
        bad = "OneShotSetNonStructGameDataBool"
        for key in ("ActionSlotSubAin", "PostSensorUtilityAinPath", "NoCalcSkipUtilityAin", "ActionSlotSPAin"):
            with self.subTest(root=key):
                m, gai = checked_members()
                bsa = byml.loads(m[BSA])
                bsa[key] = "Work/AI/Root/Enemy/Enemy_Other.sub.action.root.ain"
                m[BSA] = byml.dumps(bsa)
                gai["AI/Enemy_Other.sub.action.root.ainb"] = fake_ainb(nodes=(bad,))
                with self.assertRaisesRegex(enemy_forms.FormError, "Enemy_Other.sub.action.root.ainb " + bad):
                    check(m, gai)
        # A module in AI.Global, run from the pack's brain root, which runs another module that writes GameData.
        m, gai = checked_members()
        m[BRAIN] = fake_brain_root(extra=("EnemyCommon.Die.module",))
        gai["AI/EnemyCommon.Die.module.ainb"] = fake_ainb(nodes=("ExecuteGenericDummyAction", "Inner.Record.module"))
        gai["AI/Inner.Record.module.ainb"] = fake_ainb(nodes=(bad,))
        with self.assertRaisesRegex(enemy_forms.FormError, "Inner.Record.module.ainb " + bad):
            check(m, gai)
        kept = enemy_forms.kept_ai_files(m, gai, byml.loads(m[BSA]))
        self.assertIn("AI/EnemyCommon.Die.module.ainb", kept)
        self.assertIn("AI/Inner.Record.module.ainb", kept)
        # The pack's own copy of a module is the one read (pack first); a module in neither is skipped.
        m["AI/Inner.Record.module.ainb"] = fake_ainb(nodes=("ExecuteGenericDummyAction",))
        self.assertEqual(check(m, gai), 1)
        m, gai = checked_members()
        m[BRAIN] = fake_brain_root(extra=("Missing.Thing.module",))
        self.assertEqual(check(m, gai), 1)
        # Only P2-P6's files count for asked moves: a verb a shared module asks is not the enemy's own ask.
        m, gai = checked_members(asks=(40, 96, 112))
        m[BRAIN] = fake_brain_root(extra=("Shared.Walk.module",))
        gai["AI/Shared.Walk.module.ainb"] = fake_ainb(nodes=("ExecuteGenericDummyAction",), verbs=(1,))
        with self.assertRaisesRegex(enemy_forms.FormError, "asks Walk"):
            check(m, gai)

    def test_only_p1s_stalchild_run_is_kept_unasked(self):
        # Row 0 stays as P1 shipped it (A #105 21:57): its Run is not asked by its AI but is kept; no other kind's.
        self.assertEqual(enemy_forms.P1_KEPT, {"CoopForm_Stalchild": ("Run",)})
        self.assertIn(("Run", 4), enemy_forms.MOVES["CoopForm_Stalchild"])
        m, gai = checked_members()  # (STALCHILD_ASKS has no Run 4)
        self.assertEqual(check(m, gai), 1)
        m, gai = checked_members(commands=["Walk", "BasicAttack", "Disappear", "Appear", "Wait"])
        with self.assertRaisesRegex(enemy_forms.FormError, "no Run command"):
            check(m, gai)  # (still checked against the action root)

    def test_a_brain_root_without_the_fight_verb_is_left_out(self):
        # rc17f/rc17j (every form crashed): a brain verb outside the brain root's selector cases takes its
        # __CHILD_ENUM_OTHER Alert child, a node a release game never builds. Each kind's own brain root must handle
        # LandBattle (the enum number, 12), in every selector it has.
        self.assertEqual(check(*checked_members(brain=fake_brain_root(((1, 18, 12, 16, 44, 62, 56),)))), 1)  # Wolfos'
        m, gai = checked_members(brain=fake_brain_root(((1, 18, 16, 44, 62, 56),)))
        with self.assertRaisesRegex(enemy_forms.FormError, "does not handle LandBattle"):
            check(m, gai)
        m, gai = checked_members(brain=fake_brain_root(((12, 44), (1, 62))))
        with self.assertRaisesRegex(enemy_forms.FormError, "selector node 1"):
            check(m, gai)
        m, gai = checked_members(brain=fake_brain_root(((enemy_forms.FIGHT_BRAIN_VERB,),)))
        with self.assertRaisesRegex(enemy_forms.FormError, "does not handle LandBattle"):
            check(m, gai)  # (the murmur3 is the bgyml's number, never a case: the crash's verb)
        m, gai = checked_members(brain=fake_brain_root(()))
        with self.assertRaisesRegex(enemy_forms.FormError, "no brain verb selector"):
            check(m, gai)
        m, gai = checked_members()
        del gai[BRAIN]
        with self.assertRaisesRegex(enemy_forms.FormError, "brain root is in neither"):
            check(m, gai)
        m, gai = checked_members(brain=b"AIB fake")
        with self.assertRaisesRegex(enemy_forms.FormError, "brain root"):
            check(m, gai)

    def test_brain_verb_cases_reads_the_selectors(self):
        from puppet_pack import ainb
        cases = ainb.brain_verb_cases(fake_brain_root(((1, 12), (62,))))
        self.assertEqual([i for i, _ in cases], [0, 1])
        self.assertEqual(cases[0][1], {1: 2, 12: 3})
        self.assertEqual(cases[1][1], {62: 4})  # (the OTHER link is no case)
        self.assertEqual(ainb.brain_verb_cases(fake_brain_root(((12,),), other=False))[0][1], {12: 1})
        self.assertEqual(ainb.brain_verb_cases(fake_ainb(nodes=["A"])), [])

    def test_ai_global_is_the_newest_product_pack(self):
        with tempfile.TemporaryDirectory() as pack:
            self.assertEqual(enemy_forms.read_ai_global(os.path.join(pack, "none"), None), {})
            self.assertEqual(enemy_forms.read_ai_global(pack, None), {})
            for n in ("AI.Global.Product.99.pack.zs", "AI.Global.Product.111.pack.zs", "AI.Global.Product.x.pack.zs",
                      "AIScheduleParam.pack.zs"):
                open(os.path.join(pack, n), "wb").close()
            seen = []
            self.assertEqual(enemy_forms.read_ai_global(pack, lambda p: seen.append(os.path.basename(p)) or {"a": b""}),
                             {"a": b""})
            self.assertEqual(seen, ["AI.Global.Product.111.pack.zs"])

    def test_ainb_readers(self):
        from puppet_pack import ainb
        data = fake_ainb(commands=["BasicAttack", "Jump:ToBehind"], nodes=["A", "B", "A"])
        self.assertEqual(ainb.command_names(data), ["BasicAttack", "Jump:ToBehind"])
        self.assertEqual(ainb.count_nodes(data, "A"), 2)
        self.assertEqual(ainb.count_nodes(data, "C"), 0)
        self.assertEqual(ainb.int_params(fake_ainb(nodes=["A"], verbs=(1, 112)), "ActionVerb"), [1, 112])
        self.assertEqual(ainb.int_params(data, "ActionVerb"), [])


class EnemyFormTest(unittest.TestCase):
    def test_the_form_keeps_its_fight_and_event_containers(self):
        files = form()
        comps = byml.loads(files["Actor/CoopForm_Stalchild.engine__actor__ActorParam.bgyml"])["Components"]
        # Flat (no $parent), the enemy's own components, the player's affiliation, no save and no drops.
        self.assertEqual(comps["ModelInfoRef"], "?Component/ModelInfo/Enemy_Stalchild.engine__component__ModelInfo.bgyml")
        self.assertEqual(comps["AffiliationRef"], "?" + PLAYER_AFF)
        self.assertNotIn("ActorGameDataSetting", comps)
        self.assertNotIn("DropRef", comps)
        own_bsa = "Component/BSAParam/CoopForm_Stalchild.game__component__BSAParam.bgyml"
        self.assertEqual(comps["BSARef"], "?" + own_bsa)
        bsa = byml.loads(files[own_bsa])
        self.assertEqual(bsa["SchedulerParamPath"],
                         "Work/BSA/SchedulerParam/CoopForm_Stalchild.game__bsa__SchedulerParam.gyml")
        self.assertEqual(bsa["ActionSlotMainAin"], "Work/AI/Root/Enemy_Stalchild.action.root.ain")  # its own moves
        sched = byml.loads(files["BSA/SchedulerParam/CoopForm_Stalchild.game__bsa__SchedulerParam.bgyml"])
        # The whole scheduler (row 342 rc17f): every verb keeps the enemy's own container, none left without one.
        self.assertEqual(sched, byml.loads(enemy_members()[SCHED]))
        self.assertEqual([enemy_forms._num(v["BrainVerb"]) for v in sched["BrainVerbs"]], [LAND, EVENT, OTHER])
        self.assertIs(sched["UseCustomScheduler"], False)

    def test_every_form_gets_the_no_battle_presentation(self):
        # review-a105-6 13: a mid-boss enemy's presentation (its BGM, its battle group) is never the form's.
        files = form()
        comps = byml.loads(files["Actor/CoopForm_Stalchild.engine__actor__ActorParam.bgyml"])["Components"]
        self.assertEqual(comps["BattlePresentationRef"], "?" + NO_BGM)
        self.assertEqual(comps["BattlePresentationRef"], "?" + enemy_forms.FORM_BATTLE_PRESENTATION)
        self.assertIn(NO_BGM, files)  # the game's own member, kept from the enemy's pack
        self.assertEqual(byml.loads(files[NO_BGM]), {"BattlePresentationConditionList": []})  # unchanged
        # The others' copy is made from the form's files: the same presentation.
        copy, copy_files = enemy_forms.make_copy_variant(files, "CoopForm_Stalchild", build.actor_param_path)
        copy_comps = byml.loads(copy_files[build.actor_param_path(copy)])["Components"]
        self.assertEqual(copy_comps["BattlePresentationRef"], "?" + NO_BGM)
        # A source with no presentation at all gets it too.
        m = enemy_members()
        ap = byml.loads(m[AP])
        del ap["Components"]["BattlePresentationRef"]
        m[AP] = byml.dumps(ap)
        comps = byml.loads(form(m)["Actor/CoopForm_Stalchild.engine__actor__ActorParam.bgyml"])["Components"]
        self.assertEqual(comps["BattlePresentationRef"], "?" + NO_BGM)
        # A pack without the member is left out, never given an invented one.
        m = enemy_members()
        del m[NO_BGM]
        with self.assertRaises(enemy_forms.FormError):
            form(m)

    def test_every_enemy_file_is_kept_but_its_actor_param(self):
        files = form()
        for k in (BASE, BSA, SCHED, AI):  # the AI roots load from the actor's own pack
            self.assertIn(k, files)
        self.assertNotIn(AP, files)
        self.assertEqual(files[AI], b"AIB fake")
        self.assertIn(PLAYER_AFF, files)
        self.assertIn(PLAYER_BB, files)  # what the player's affiliation names comes with it
        self.assertFalse([k for k in files if k.endswith(".ainb") and "CoopForm" in k])  # no AI file of ours (issue 198)

    def test_errors(self):
        m = enemy_members()
        del m[SCHED]
        with self.assertRaises(enemy_forms.FormError):
            form(m)
        m = enemy_members()
        del m[BSA]
        with self.assertRaises(enemy_forms.FormError):
            form(m)
        with self.assertRaises(enemy_forms.FormError):
            form(player_parts=({}, {}))
        with self.assertRaises(enemy_forms.FormError):
            enemy_forms.form_scheduler({"UseCustomScheduler": False})
        with self.assertRaisesRegex(enemy_forms.FormError, "no LandBattle"):  # the verb the hook holds the form in
            enemy_forms.form_scheduler({"BrainVerbs": [{"BrainVerb": byml.UInt(EVENT)}]})

    def test_row(self):
        row = enemy_forms.form_row({"__RowId": "Enemy_Stalchild", "ELinkUserName": "Enemy_Stalchild",
                                    "SLinkUserName": "Enemy_Stalchild", "CalcRadius": 30.0},
                                   "CoopForm_Stalchild", build.INFO_OVERRIDES)
        self.assertEqual(row["__RowId"], "CoopForm_Stalchild")
        self.assertEqual(row["ELinkUserName"], "Enemy_Stalchild")  # its effects and sounds play
        self.assertEqual(row["CalcRadius"], 100000.0)

    def test_the_hook_makes_the_same_forms(self):
        # The hook's rows (coop_enemy_forms_kinds.h kKinds): the same actors in the same order (row 0 the Stalchild,
        # the default), and the same verbs as the moves the pack checks (one source: each verb's command name here).
        rows = hook_kinds()
        self.assertEqual([(e, a) for e, a, _ in rows], list(enemy_forms.FORMS))
        self.assertEqual(enemy_forms.FORMS[0], ("Enemy_Stalchild", "CoopForm_Stalchild"))
        for enemy, actor, verbs in rows:
            with self.subTest(actor=actor):
                self.assertEqual(actor, "CoopForm_" + enemy[len("Enemy_"):])
                self.assertEqual(verbs, {v for _, v in enemy_forms.MOVES[actor]})

    def test_every_kind_is_held_in_the_fight_verb_the_pack_keeps(self):
        self.assertEqual(enemy_forms.FIGHT_BRAIN_VERB, LAND)
        sched = {"BrainVerbs": [{"BrainVerb": byml.UInt(LAND)}, {"BrainVerb": byml.UInt(OTHER)}]}
        self.assertEqual(enemy_forms.form_scheduler(sched), sched)  # kept whole, the fight verb in it

    def test_the_hook_holds_the_form_in_a_kept_brain_verb(self):
        # 0.13.0 rc2's "back to Link after ~7 s": the hook set a brain verb whose container asks no move (no node).
        # The verb the hook holds the form in must be one the pack keeps, and the fight's (its AI asks moves).
        # It is the fight's as the game runs it: the BrainVerb enum number (12) that check_form proves each brain
        # root handles. rc17f/rc17j: the hook set the bgyml's murmur3 (860217336), which no brain root handles, and
        # every form crashed.
        import re
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
        hook = os.path.join(root, "lichii", "hook")
        with open(os.path.join(hook, "coop_enemy_forms_game.h"), encoding="utf-8") as f:
            game = f.read()
        with open(os.path.join(hook, "coop_enemy_forms.h"), encoding="utf-8") as f:
            rules = f.read()
        self.assertRegex(game, r"kDrivenBrainVerb = CoopEnemyForms::kFightBrainVerb;")
        m = re.search(r"kFightBrainVerb = (\d+);", rules)
        self.assertIsNotNone(m)
        self.assertEqual(int(m.group(1)), enemy_forms.FIGHT_BRAIN_VERB_ENUM)
        self.assertEqual(enemy_forms.FIGHT_BRAIN_VERB_ENUM, 12)
        self.assertEqual(enemy_forms.FIGHT_BRAIN_VERB, LAND)  # (the scheduler's number, kept: form_scheduler)

    def test_write_leaves_out_a_missing_enemy(self):
        with tempfile.TemporaryDirectory() as romfs:
            os.makedirs(os.path.join(romfs, "Pack", "Actor"))
            with self.assertRaises(build.BuildError):  # no player pack: the build says so
                build.write_enemy_forms(romfs, romfs, None, rstb.Rstb(), {}, [], [], log=lambda *_: None)


class _NoZs:
    """Dicts stand-in: packs stored as they are."""

    @staticmethod
    def decompress(data):
        return data

    @staticmethod
    def compress(data, _dict=None):
        return data


class FormSizeTableTest(unittest.TestCase):
    """forms-pick-342 (rc17d: 'CoopForm_Wolfos: request dropped' right after its pack loaded, rc3 the same for the
    Stalchild): the game parses each param in a heap of its size-table entry, and its own BSAParam / SchedulerParam
    entries run ~5.3 / 5.7-7.7 KB over the file. The form's own params were sized as the file and 4 KB: too small,
    every create dropped. Each must get at least the game's entry of the file it is made from."""

    # (the game's entries of the dump romfs: Enemy_Stalchild's BSAParam 6656, SchedulerParam 6984)
    GAME = {AP: 6000, BASE: 5600, BSA: 6656, SCHED: 6984}

    def write(self):
        from puppet_pack import sarc
        m, gai = checked_members()
        m.update(gai)  # (no AI.Global pack here: its brain root in the enemy's own)
        pm, _ = player()
        pm = dict(pm)
        pm["Actor/Player_Child.engine__actor__ActorParam.bgyml"] = byml.dumps(
            {"Components": {"AffiliationRef": "?" + PLAYER_AFF}})
        table = rstb.Rstb()
        for path, size in self.GAME.items():
            table.add_new(path, size)
        with tempfile.TemporaryDirectory() as romfs:
            os.makedirs(os.path.join(romfs, "Pack", "Actor"))
            for actor, members in (("Player_Child", pm), ("Enemy_Stalchild", m)):
                with open(os.path.join(romfs, "Pack", "Actor", f"{actor}.pack.zs"), "wb") as f:
                    f.write(sarc.write(members))
            out = build.write_enemy_forms(romfs, os.path.join(romfs, "out"), _NoZs(), table,
                                          {"Enemy_Stalchild": {"__RowId": "Enemy_Stalchild"}}, [], [],
                                          log=lambda *_: None)
        return m, table, out

    def test_every_own_param_has_the_room_of_the_file_it_is_made_from(self):
        m, table, out = self.write()
        self.assertIn("CoopForm_Stalchild", [f["actor"] for f in out])
        sources = enemy_forms.param_sources(m, "Enemy_Stalchild", "CoopForm_Stalchild", build.flatten_actor_param,
                                            build.ref_to_member)
        self.assertEqual(sorted(sources.values()), sorted([BSA, SCHED]))
        for path, src in sources.items():
            with self.subTest(path=path):
                self.assertGreaterEqual(table.get(path), self.GAME[src])
        for actor in ("CoopForm_Stalchild", "CoopFormCopy_Stalchild"):
            with self.subTest(actor=actor):
                # its ActorParam is the enemy's merged with its $parent: the room of both
                self.assertGreaterEqual(table.get(build.actor_param_path(actor)), self.GAME[AP] + self.GAME[BASE])


    def test_size_guard_every_form_and_copy_file(self):
        # pack-size-guard: every file of every CoopForm_* / CoopFormCopy_* pack with an entry has the room the game
        # gives its kind (size_guard: the BSAParam and SchedulerParam of forms-pick-342, the ActorParam, any file a
        # later change adds), with the game's files given game-like entries; one shrunk to its bytes and 4 KB fails.
        from puppet_pack import sarc
        from test_size_guard import assert_guarded, game_like
        m, gai = checked_members()
        m.update(gai)  # (no AI.Global pack here: its brain root in the enemy's own)
        pm, _ = player()
        pm = dict(pm)
        pm["Actor/Player_Child.engine__actor__ActorParam.bgyml"] = byml.dumps(
            {"Components": {"AffiliationRef": "?" + PLAYER_AFF}})
        game = {"Player_Child": pm, "Enemy_Stalchild": m}
        table = game_like(game)
        game_table = game_like(game)
        with tempfile.TemporaryDirectory() as romfs:
            os.makedirs(os.path.join(romfs, "Pack", "Actor"))
            for actor, members in game.items():
                with open(os.path.join(romfs, "Pack", "Actor", f"{actor}.pack.zs"), "wb") as f:
                    f.write(sarc.write(members))
            out = build.write_enemy_forms(romfs, os.path.join(romfs, "out"), _NoZs(), table,
                                          {"Enemy_Stalchild": {"__RowId": "Enemy_Stalchild"}}, [], [],
                                          log=lambda *_: None)
            new = {}
            for f in out:
                with open(os.path.join(romfs, "out", f["pack"]), "rb") as fh:
                    new[f["actor"]] = sarc.read(fh.read())
        self.assertEqual(sorted(new), ["CoopFormCopy_Stalchild", "CoopForm_Stalchild"])
        # (the form's own files: named after it, as its BSAParam and SchedulerParam and ActorParam)
        own = [p for p in new["CoopForm_Stalchild"] if "/CoopForm_Stalchild." in p]
        self.assertGreaterEqual(len(own), 3, own)
        self.assertGreaterEqual(assert_guarded(self, game, game_table, new, table, want=own), 3)


class FormCopyTest(unittest.TestCase):
    """Row 342 P3: the other games' copy of a form (enemy_forms.make_copy_variant)."""

    def with_sensor(self):
        m = enemy_members()
        base = byml.loads(m[BASE])
        base["Components"]["SensorHitRef"] = "?Component/SensorHitParam/Enemy.game__component__SensorHitParam.bgyml"
        m[BASE] = byml.dumps(base)
        return m

    def test_the_copy_gives_and_takes_no_hit_but_is_the_form_otherwise(self):
        files = form(self.with_sensor())
        form_comps = byml.loads(files["Actor/CoopForm_Stalchild.engine__actor__ActorParam.bgyml"])["Components"]
        self.assertIn("SensorHitRef", form_comps)  # the player's own form fights
        name, copy = enemy_forms.make_copy_variant(files, "CoopForm_Stalchild", build.actor_param_path)
        self.assertEqual(name, "CoopFormCopy_Stalchild")
        comps = byml.loads(copy["Actor/CoopFormCopy_Stalchild.engine__actor__ActorParam.bgyml"])["Components"]
        self.assertNotIn("SensorHitRef", comps)
        self.assertEqual({k: v for k, v in form_comps.items() if k != "SensorHitRef"}, comps)
        self.assertNotIn("Actor/CoopForm_Stalchild.engine__actor__ActorParam.bgyml", copy)
        for k, v in files.items():  # every other file is the form's own (its BSA, scheduler, AI, model)
            if k != "Actor/CoopForm_Stalchild.engine__actor__ActorParam.bgyml":
                self.assertEqual(copy[k], v)

    def test_copy_name_errors(self):
        with self.assertRaises(enemy_forms.FormError):
            enemy_forms.copy_name("Enemy_Stalchild")
        with self.assertRaises(enemy_forms.FormError):
            enemy_forms.make_copy_variant({}, "CoopForm_Stalchild", build.actor_param_path)

    def test_the_hook_makes_the_same_copy_names(self):
        import re
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
        with open(os.path.join(root, "lichii", "hook", "coop_form_copies.h"), encoding="utf-8") as f:
            text = f.read()
        self.assertIsNotNone(re.search(r'kCopyPrefix = "CoopFormCopy_";', text))
        self.assertIsNotNone(re.search(r'kFormPrefix = "CoopForm_";', text))
        self.assertTrue(enemy_forms.COPY_VARIANT)


def _make_msbt(entries):
    """An MSBT's bytes (test_msbt.make_msbt, loaded from beside this file): entries [(label, items)]."""
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "_test_msbt_for_forms", os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_msbt.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.make_msbt(entries)


class _Plain:
    """dicts for write_form_names: the archives are written uncompressed here."""
    @staticmethod
    def decompress(data):
        return data


class FormNamesTest(unittest.TestCase):
    """A #105 01:35: the strip shows each form by the game's own name (enemy_forms.NAMES_FILE)."""

    def test_game_names_take_the_text_without_its_tags(self):
        from puppet_pack import msbt
        en = msbt.read(_make_msbt([("Enemy_Foo_Name", ["Foo Bar"]), ("Enemy_Bar_Name", [])]))
        de = msbt.read(_make_msbt([("Enemy_Foo_Name", [msbt.Tag(201, 1, b"\x01\x00"), "Das  Foo\t"])]))
        names = enemy_forms.game_names({"USen": en, "EUde": de}, ["Enemy_Foo", "Enemy_Bar", "Enemy_None"])
        self.assertEqual(names, {"Enemy_Foo": {"USen": "Foo Bar", "EUde": "Das Foo"}})

    def test_names_text_one_line_per_form_and_language(self):
        text = enemy_forms.names_text([("Enemy_Foo", "CoopForm_Foo"), ("Enemy_Bar", "CoopForm_Bar")],
                                      {"Enemy_Foo": {"USen": "Foo", "EUde": "Föö"}})
        self.assertEqual(text, "CoopForm_Foo\tEUde\tFöö\nCoopForm_Foo\tUSen\tFoo\n")

    def test_mals_archives_newest_product_per_language(self):
        with tempfile.TemporaryDirectory() as d:
            for n in ("USen.Product.100.sarc.zs", "USen.Product.110.sarc.zs", "EUde.Product.99.sarc.zs",
                      "USen.Product.x.sarc.zs", "readme.txt"):
                open(os.path.join(d, n), "wb").close()
            got = enemy_forms.mals_archives(d)
            self.assertEqual(sorted(got), ["EUde", "USen"])
            self.assertTrue(got["USen"].endswith("USen.Product.110.sarc.zs"))
            self.assertEqual(enemy_forms.mals_archives(os.path.join(d, "missing")), {})

    def test_write_form_names_beside_the_manifest(self):
        from puppet_pack import sarc
        with tempfile.TemporaryDirectory() as d:
            romfs, mod = os.path.join(d, "romfs"), os.path.join(d, "mod")
            os.makedirs(os.path.join(romfs, "Mals"))
            os.makedirs(mod)
            arc = sarc.write({enemy_forms.NAMES_MSBT: _make_msbt([("Enemy_Stalchild_Name", ["Bone Kid"])])})
            with open(os.path.join(romfs, "Mals", "USen.Product.110.sarc.zs"), "wb") as f:
                f.write(arc)
            with open(os.path.join(romfs, "Mals", "EUde.Product.110.sarc.zs"), "wb") as f:
                f.write(b"not an archive")
            forms = [{"actor": "CoopForm_Stalchild", "from": "Enemy_Stalchild"},
                     {"actor": "CoopFormCopy_Stalchild", "from": "Enemy_Stalchild", "copy_of": "CoopForm_Stalchild"}]
            logs = []
            build.write_form_names(romfs, mod, _Plain, forms, logs.append)
            path = os.path.join(mod, enemy_forms.NAMES_FILE)
            with open(path, encoding="utf-8") as f:
                self.assertEqual(f.read(), "CoopForm_Stalchild\tUSen\tBone Kid\n")
            self.assertTrue(any("EUde not read" in line for line in logs))
            build.write_form_names(romfs, mod, _Plain, [], logs.append)  # no form made: the old file goes
            self.assertFalse(os.path.exists(path))

    def test_damaged_zstd_archive_is_a_value_error_and_skipped(self):
        # rc17 audit nit: zstandard's ZstdError is no ValueError, so a damaged .zs used to escape write_form_names'
        # except list and stop the pack build. zs.Dicts.decompress now raises zs.ZsError (a ValueError).
        import zstandard
        from puppet_pack import sarc, zs
        dicts = zs.Dicts(sarc.write({}))
        good = zstandard.ZstdCompressor(write_content_size=True).compress(b"x" * 4000)
        self.assertEqual(dicts.decompress(good), b"x" * 4000)
        bad = good[:6] + bytes(b ^ 0xFF for b in good[6:])
        for raw in (bad, good[:5], zs.ZSTD_MAGIC + b"\x20"):
            with self.assertRaises(zs.ZsError):
                dicts.decompress(raw)
        self.assertTrue(issubclass(zs.ZsError, ValueError))
        with tempfile.TemporaryDirectory() as d:
            romfs, mod = os.path.join(d, "romfs"), os.path.join(d, "mod")
            os.makedirs(os.path.join(romfs, "Mals"))
            os.makedirs(mod)
            arc = sarc.write({enemy_forms.NAMES_MSBT: _make_msbt([("Enemy_Stalchild_Name", ["Bone Kid"])])})
            with open(os.path.join(romfs, "Mals", "USen.Product.110.sarc.zs"), "wb") as f:
                f.write(zstandard.ZstdCompressor(write_content_size=True).compress(arc))
            with open(os.path.join(romfs, "Mals", "EUde.Product.110.sarc.zs"), "wb") as f:
                f.write(bad)
            logs = []
            build.write_form_names(romfs, mod, dicts, [{"actor": "CoopForm_Stalchild", "from": "Enemy_Stalchild"}],
                                   logs.append)
            with open(os.path.join(mod, enemy_forms.NAMES_FILE), encoding="utf-8") as f:
                self.assertEqual(f.read(), "CoopForm_Stalchild\tUSen\tBone Kid\n")
            self.assertTrue(any("EUde not read (damaged zstd frame" in line for line in logs), logs)


if __name__ == "__main__":
    unittest.main()
