"""Enemy forms (row 342, phase 1; design: coord report enemy-forms-342, docs/enemy-forms.md): a player can play as an
enemy kind they killed. The body is the game's own enemy, made from the player's own romfs at pack time:
`CoopForm_<Enemy>` is the enemy's ActorParam (its `$parent` chain merged) and its pack's files, with:

- its own action sequences kept, but never run: the enemy's BSA scheduler (`SchedulerParam`, read from the romfs)
  maps each brain verb to an action-sequence container; the form's copy is the WHOLE scheduler (row 342 rc17f, B #205):
  every brain verb keeps the enemy's own container, so the form's own first verb (e.g. Wolfos' Wait), which runs a frame
  or two before the hook's verb, always has the container the game gives it, never a verb whose container we took away.
  Its fight (`Enemy_Stalchild_LandBattle`, whose AI asks its moves through 13 `ExecuteBSAInvokeActionVerbWithArgs`
  nodes) must be there; the event one (`EnemyBase_EventAIAndHidden`) asks no move. The hook needs one node of the form's own AI that asks a
  move (the game's request function keeps the asking node in the move's slot and reads its name: coop_boss_native.h
  RequestFromAction), so it sets the fight's brain verb, refuses the form's own brain changing it, and answers every
  move the fight asks as taken without running it (as a boss copy's own are skipped); the moves (walk, attack, sink)
  come from the player's pad through the BSA's own request function (main+0xc08f0) with that node. The event
  container alone asks nothing: its only AI, AI.Global `EnemyCommon.Brain.EventAIAndHidden.module.ainb`, has brain
  verb setters, model alpha and a dummy action, no action-verb ask (the cause of 0.13.0 rc2's "back to Link after
  ~7 s": no node within Session::kMakeMs + kNodeMs). The action root, its modules, the hit reactions
  (InterruptSeqParam), animations, shapes, effects and sounds stay the game's own.
- the player's affiliation (`AffiliationRef` of the player's ActorParam): enemies take it for a foe and its attacks
  hit enemies, as Link's do.
- no `ActorGameDataSetting` (never in the save: a game-made actor) and no `DropRef` (a form drops nothing).

No AI file is added (issue 198: actors with a new AI root made by us were refused by the game). Made with
`build.py --enemy-forms`, which the kit passes (forms are on by default; the hook's LICHII_COOP_ENEMY_FORMS=0 turns
them off); a pack made without the flag has no form. One form per KINDS row (forms-kinds-342), each checked by
check_form. Nothing from the game is in this file.
"""
import os

from . import ainb, byml, msbt
from .boss_beaten import murmur3

# The kinds (forms-kinds-342): (the enemy's actor, the form's actor, the moves the hook's driver asks as (the enemy's
# action-root command, the game's action verb number)). The hook's rows are lichii/hook/coop_enemy_forms_kinds.h
# kKinds (the same actors, order and verbs: tests/test_enemy_forms.py). check_form proves at pack time, from the
# player's own romfs, that every move is one the enemy's own AI asks (asked_verbs), that its action root has a command
# for it and that its fight AI names a node to ask moves with; else the kind is left out of the pack (never made).
# (Not a kind: the Moblin with club, Enemy_Moblin_Club: none of its AI asks Walk or Run, only Wait 40, Search 73 and
# BasicAttack 112, so it could not be moved with its own asked moves.)
KINDS = (
    ("Enemy_Stalchild", "CoopForm_Stalchild",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112), ("Disappear", 96), ("Appear", 95))),
    ("Enemy_Moblin", "CoopForm_Moblin",
     (("Walk", 1), ("RushAttack", 116), ("DodgeAttack", 118))),
    ("Enemy_Stalfos", "CoopForm_Stalfos",
     (("Run", 4), ("BasicAttack", 112), ("Jump", 13), ("BackStep", 9))),
    ("Enemy_Wolfos", "CoopForm_Wolfos",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112), ("Jump", 13), ("BackFlip", 10))),
    # P4 (forms-kinds-p4): ground movers whose own AI asks a walk and an attack (reports/forms-kinds-342-p4-tools scan).
    ("Enemy_Dinolfos", "CoopForm_Dinolfos",
     (("Walk", 1), ("Run", 4), ("RushAttack", 116), ("Jump", 13), ("BackStep", 9))),
    ("Enemy_IronKnuckle_Black", "CoopForm_IronKnuckle_Black",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112), ("DodgeAttack", 118))),
    ("Enemy_LikeLike", "CoopForm_LikeLike",
     (("Walk", 1), ("BasicAttack", 112))),
    ("Enemy_TorchSlug", "CoopForm_TorchSlug",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112))),
    ("Enemy_ReDead", "CoopForm_ReDead",
     (("Walk", 1), ("BasicAttack", 112))),
    ("Enemy_Gibdo", "CoopForm_Gibdo",
     (("Walk", 1), ("BasicAttack", 112))),
    # P5 (forms-kinds-p5): the next ground movers of the same scan, each with its own kill counter and game name.
    ("Enemy_IronKnuckle_Silver", "CoopForm_IronKnuckle_Silver",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112), ("DodgeAttack", 118))),
    ("Enemy_IronKnuckle_White", "CoopForm_IronKnuckle_White",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112), ("DodgeAttack", 118))),
    ("Enemy_Wolfos_White", "CoopForm_Wolfos_White",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112), ("Jump", 13), ("BackFlip", 10))),
    ("Enemy_Dodongo", "CoopForm_Dodongo",
     (("Walk", 1), ("BasicAttack", 112), ("SpinAttack", 117))),
    ("Enemy_BabyDodongo", "CoopForm_BabyDodongo",
     (("Walk", 1), ("BasicAttack", 112), ("Dive", 93), ("Appear", 95))),
    # P6 (forms-kinds-p6): the scan of every Enemy_* pack (coop_enemy_forms_kinds.h top: the rows and those left out).
    ("Enemy_Freezard", "CoopForm_Freezard",
     (("Run", 4), ("BasicAttack", 112), ("Disappear", 96), ("Appear", 95))),
    ("Enemy_MiddleBoss_Lizalfos", "CoopForm_MiddleBoss_Lizalfos",
     (("Walk", 1), ("Run", 4), ("BasicAttack", 112), ("Jump", 13))),
    ("Enemy_Tektite_Blue", "CoopForm_Tektite_Blue",
     (("Walk", 1), ("Run", 4), ("Jump", 13))),
    ("Enemy_Tektite_Red", "CoopForm_Tektite_Red",
     (("Walk", 1), ("Run", 4), ("Jump", 13))),
    # P7 (forms-kinds-p7): the one kind P5/P6 left out that passes with its own asks and its AI starts no event and
    # writes no GameData (coop_enemy_forms_kinds.h top).
    ("Enemy_MiddleBoss_BigOcto", "CoopForm_MiddleBoss_BigOcto",
     (("Walk", 1), ("SpinAttack", 117), ("Jump", 13))),
)
# (the enemy's actor, the form's actor). The hook (coop_enemy_forms.h kForms) makes these same ones.
FORMS = tuple((enemy, actor) for enemy, actor, _ in KINDS)
MOVES = {actor: moves for _, actor, moves in KINDS}
# Asked of every kind: Wait when the stick is let go (coop_enemy_forms.h verb::kWait, Move's default).
COMMON_MOVES = (("Wait", 40),)
# AI node types a form's kept AI must not hold (forms-kinds-p7, review-a105-6): a node starting an event (the
# mid-bosses' brain roots: BossCommon.StartEvent.module) or writing the save's GameData (the Gerudo Thief's
# InterruptDie: OneShotSetNonStructGameDataBool, its "defeated" record). A form is the player, made by the game
# at his place: it must never start its enemy's fight event or change the save. Matched as parts of the type name.
FORM_REFUSED_NODES = ("StartEvent", "SetNonStructGameData", "SetGameData")
# Moves kept exactly as P1 shipped them (0.13.0, A #105 21:57: row 0 stays as it is): checked against the action root
# only, not by asked_verbs. The Stalchild's Run is asked by none of its AI (dump romfs, 2026-11-29); no game run has
# shown it either way.
P1_KEPT = {"CoopForm_Stalchild": ("Run",)}
# The fight's brain verb, LandBattle (the same for every kind), and the AI node type that asks a move (its node is the
# one the hook asks the pad's moves with). Two numbers for the one verb (rc17f/rc17j crash, forms-crash-342-3):
# - FIGHT_BRAIN_VERB: as the romfs bgyml files keep it (SchedulerParam BrainVerbs): murmur3 of the name;
# - FIGHT_BRAIN_VERB_ENUM: as the game runs it (the BSA's s32 brain verb, the brain root selectors' cases): the game's
#   BrainVerb enum number, its names in decompressed main at file offset 0x3eefbd0 ("None", "Wait", ..., LandBattle the
#   13th). The hook sets this one (coop_enemy_forms.h kFightBrainVerb); the murmur3 one crashed every form.
FIGHT_BRAIN_VERB = 860217336
FIGHT_BRAIN_VERB_ENUM = 12
ASK_NODE = "ExecuteBSAInvokeActionVerbWithArgs"
# The game's shared AI pack (Pack/AI.Global.Product.<n>.pack.zs): the Stalfos', Wolfos' and every Simple fight AI
# are there, not in the enemy's own pack.
AI_GLOBAL_GLOB = "AI.Global.Product.*.pack.zs"
FORM_DROP_COMPONENTS = ("ActorGameDataSetting", "DropRef")
# The battle presentation every form gets (row 342 review-a105-6 13): the game's own no-BGM, no-battle-group one
# (BattlePresentationParam EnemyNoBattleBgm: 4 start conditions, no BgmName, no BattleGroupNameHash; the plain
# Moblin's own, and the parent of EnemyCommon). A form must never keep its enemy's: the mid-boss ones
# (Enemy_IronKnuckle_Pair, Enemy_MiddleBoss_Lizalfos: $parent EnemyMiddleBoss, IsEnabledBattleGroup True, a
# BattleGroupNameHash; EnemyMiddleBoss itself: BGM_MiddleBoss) play the mid-boss music and join the real mid-boss
# fight's battle group; EnemyCommon plays BGM_EnemyBattle. Every enemy pack of the dump romfs holds this member
# (coord reports/forms-kinds-342-p6-tools/p6presentation.py); a pack without it is left out (FormError).
FORM_BATTLE_PRESENTATION = ("Component/BattlePresentationParam/EnemyNoBattleBgm"
                            ".game__component__BattlePresentationParam.bgyml")

BSA_PARAM_DIR = "Component/BSAParam/"
BSA_PARAM_SUFFIX = ".game__component__BSAParam.bgyml"
SCHEDULER_DIR = "BSA/SchedulerParam/"
SCHEDULER_SUFFIX = ".game__bsa__SchedulerParam.bgyml"


class FormError(ValueError):
    pass


def _work(member):
    """A pack member path as a `Work/...gyml` reference (as the game's BSAParam names its scheduler)."""
    return "Work/" + (member[:-6] + ".gyml" if member.endswith(".bgyml") else member)


def _num(v):
    return v.v if isinstance(v, byml._Num) else v


def form_scheduler(scheduler):
    """The form's SchedulerParam: the enemy's whole one, every brain verb with its own container (row 342 rc17f,
    B #205). A trimmed copy (only the fight and event verbs) left the form's own first verb (Wolfos: Wait x2,
    SpringOutAppear, ReturnToHome, InaccessibleToTarget) with no container for the frames before the hook's verb; the
    hook refuses the form's own verb changes after the first, so nothing is gained by trimming. It must hold the fight
    verb the hook holds the form in (FIGHT_BRAIN_VERB, coop_enemy_forms_game.h kDrivenBrainVerb)."""
    if not isinstance(scheduler, dict) or not isinstance(scheduler.get("BrainVerbs"), list):
        raise FormError("the enemy's SchedulerParam has no BrainVerbs list")
    if not any(isinstance(v, dict) and _num(v.get("BrainVerb")) == FIGHT_BRAIN_VERB for v in scheduler["BrainVerbs"]):
        raise FormError("the enemy's SchedulerParam has no LandBattle brain verb")
    return dict(scheduler)


def param_sources(members, source, name, flatten, ref_to_member):
    """{the form's own param member: the enemy's member it is made from}: its BSAParam and SchedulerParam (build_form
    writes them under the form's name). build.py sizes each from its source's size-table entry (build.chain_entry):
    the game parses a param in a heap of its entry, and its entries run ~5.3 KB (BSAParam) and 5.7-7.7 KB
    (SchedulerParam) over the file (every Enemy_* pack of the dump romfs). Sized as the file and 4 KB, every form
    create was dropped by the game (row 342, rc3 and rc17d: 'CoopForm_<X>: request dropped' right after its pack
    loaded; the issue 111 lesson)."""
    comps = dict(flatten(members, source))
    bsa_member = ref_to_member(comps.get("BSARef"))
    if not bsa_member or bsa_member not in members:
        raise FormError(f"{source} has no BSAParam in its pack")
    sched_member = ref_to_member(byml.loads(members[bsa_member]).get("SchedulerParamPath"))
    if not sched_member or sched_member not in members:
        raise FormError(f"{source}'s BSAParam names no SchedulerParam in its pack")
    return {f"{BSA_PARAM_DIR}{name}{BSA_PARAM_SUFFIX}": bsa_member,
            f"{SCHEDULER_DIR}{name}{SCHEDULER_SUFFIX}": sched_member}


def build_form(members, source, name, player_members, player_components, flatten, collect, ref_to_member,
               actor_param_path):
    """{member path: bytes} of form `name` made from enemy `source` (its pack `members`). Every file of the enemy's
    pack is kept (its AI roots and modules are named as `Work/AI/Root/*.ain` and loaded from the actor's own pack),
    less its own ActorParam; the form's ActorParam (flat, no `$parent`), BSAParam and SchedulerParam are its own.
    `player_members` and `player_components` are the player's pack and merged ActorParam (for its affiliation).
    The other arguments are build.py's readers (passed in: build.py imports this file)."""
    comps = dict(flatten(members, source))
    for k in FORM_DROP_COMPONENTS:
        comps.pop(k, None)
    if FORM_BATTLE_PRESENTATION not in members:
        raise FormError(f"{source}'s pack has no {FORM_BATTLE_PRESENTATION} (the no-battle presentation)")
    comps["BattlePresentationRef"] = "?" + FORM_BATTLE_PRESENTATION
    aff = player_components.get("AffiliationRef")
    if not aff:
        raise FormError("the player's ActorParam has no AffiliationRef")
    comps["AffiliationRef"] = aff

    bsa_member = ref_to_member(comps.get("BSARef"))
    if not bsa_member or bsa_member not in members:
        raise FormError(f"{source} has no BSAParam in its pack")
    bsa = dict(byml.loads(members[bsa_member]))
    sched_member = ref_to_member(bsa.get("SchedulerParamPath"))
    if not sched_member or sched_member not in members:
        raise FormError(f"{source}'s BSAParam names no SchedulerParam in its pack")
    sched = form_scheduler(byml.loads(members[sched_member]))

    files = {k: v for k, v in members.items() if k != actor_param_path(source)}
    aff_member = ref_to_member(aff)
    if aff_member in player_members:
        for k, v in collect(player_members, {"r": aff}).items():
            files.setdefault(k, v)
    own_sched = f"{SCHEDULER_DIR}{name}{SCHEDULER_SUFFIX}"
    own_bsa = f"{BSA_PARAM_DIR}{name}{BSA_PARAM_SUFFIX}"
    bsa["SchedulerParamPath"] = _work(own_sched)
    files[own_sched] = byml.dumps(sched)
    files[own_bsa] = byml.dumps(bsa)
    comps["BSARef"] = "?" + own_bsa
    files[actor_param_path(name)] = byml.dumps({"Components": comps})
    return files


def _ai_member(ain_path):
    """`Work/AI/Root/[Enemy/]X.ain` (an AI root as the game's params name it) as its file: `AI/X.ainb`."""
    if not isinstance(ain_path, str) or not ain_path.endswith(".ain"):
        return None
    return "AI/" + ain_path.rsplit("/", 1)[-1] + "b"


def _ai_file(members, ai_global, ain_path):
    member = _ai_member(ain_path)
    if member is None:
        return None
    return members.get(member) if member in members else ai_global.get(member)


ASKED_ROOT_KEYS = ("ActionSlotMainAin", "BrainAinPath", "UtilityAinPath")


def _from(members, ai_global, f):
    return members.get(f) if f in members else ai_global.get(f)


def _asked_files(members, ai_global, bsa):
    """{member: bytes} of the AI files asked_verbs reads (as P2-P6): the pack's own .ainb, the BSAParam roots
    ASKED_ROOT_KEYS and every action-sequence container's AinPath, from its pack or else AI.Global."""
    names = {k for k in members if k.endswith(".ainb")}
    for key in ASKED_ROOT_KEYS:
        if _ai_member(bsa.get(key)):
            names.add(_ai_member(bsa.get(key)))
    for _, seq in _container_seqs(members):
        if _ai_member(seq.get("AinPath")):
            names.add(_ai_member(seq.get("AinPath")))
    return {f: data for f in names if (data := _from(members, ai_global, f))}


def _module_member(node_type):
    """`BossCommon.StartEvent.module` (a node that runs a module) as its file: `AI/BossCommon.StartEvent.module.ainb`;
    else None."""
    return "AI/" + node_type + ".ainb" if node_type.endswith(".module") else None


def kept_ai_files(members, ai_global, bsa):
    """{member: bytes} of every AI file a form made from these `members` keeps and can run: the pack's own .ainb, every
    BSAParam root (each key ending in `Ain` or `AinPath` with a value: ActionSlotMainAin/SubAin/SPAin..., BrainAinPath,
    UtilityAinPath, PostSensorUtilityAinPath, NoCalcSkipUtilityAin ...), every action-sequence container's AinPath,
    and, followed recursively, every module their nodes run (a node type `<X>.module`), each from its pack or else
    AI.Global (`ai_global`); a file in neither is left out."""
    todo = {k for k in members if k.endswith(".ainb")}
    for key, value in bsa.items():
        if isinstance(key, str) and (key.endswith("Ain") or key.endswith("AinPath")) and _ai_member(value):
            todo.add(_ai_member(value))
    for _, seq in _container_seqs(members):
        if _ai_member(seq.get("AinPath")):
            todo.add(_ai_member(seq.get("AinPath")))
    out = {}
    while todo:
        f = todo.pop()
        if f in out:
            continue
        data = _from(members, ai_global, f)
        if not data:
            continue
        out[f] = data
        try:
            types = ainb.node_names(data)
        except ainb.AinbError:
            continue
        todo.update(m for m in map(_module_member, types) if m and m not in out)
    return out


def _container_seqs(members):
    """(member, ActionSeq dict) of every action-sequence container in the pack."""
    for k, data in members.items():
        if "ActionSeqContainer/" not in k or not k.endswith(".bgyml"):
            continue
        try:
            seqs = byml.loads(data).get("ActionSeqs") or []
        except byml.BymlError:
            continue
        for seq in seqs:
            if isinstance(seq, dict):
                yield k, seq


def asked_verbs(members, ai_global, bsa, ref_to_member, names):
    """The action verbs the enemy's own AI asks: every `ActionVerb` parameter of its AI files (_asked_files: the
    pack's, and those its BSAParam roots ASKED_ROOT_KEYS and action-sequence containers name, from its pack or
    AI.Global: the ask nodes' ExecuteBSAInvokeActionVerbWithArgs and the AI's verb checks), and each container
    ActionSeq's own ActionVerb / ApproachMoveActionVerb (murmur3 of the verb's name: an ActionSeq_Simple asks it),
    matched by `names` ({name: number}). (The same files as P2-P6: not kept_ai_files' wider set, so a verb only a
    shared module asks does not count.)"""
    by_hash = {murmur3(n): v for n, v in names.items()}
    out = set()
    for _, seq in _container_seqs(members):
        for key in ("ActionVerb", "ApproachMoveActionVerb"):
            v = by_hash.get(_num(seq.get(key)))
            if v is not None:
                out.add(v)
    for data in _asked_files(members, ai_global, bsa).values():
        try:
            out.update(ainb.int_params(data, "ActionVerb"))
        except ainb.AinbError:
            pass
    return out


def refused_nodes(members, ai_global, bsa):
    """[(AI file, node type)] of the form's kept AI files whose node type holds a FORM_REFUSED_NODES part, sorted."""
    out = set()
    for f, data in kept_ai_files(members, ai_global, bsa).items():
        try:
            types = ainb.node_names(data)
        except ainb.AinbError:
            continue
        out.update((f, t) for t in types if any(part in t for part in FORM_REFUSED_NODES))
    return sorted(out)


def check_form(members, source, name, ai_global, flatten, ref_to_member):
    """Raise FormError unless form `name` (made from enemy `source`, its pack `members`) can be driven: the enemy's
    fight container (FIGHT_BRAIN_VERB) has an AI with an ASK_NODE (else the hook never learns a node: back to Link
    after Session::kMakeMs + kNodeMs, the 0.13.0 rc2 lesson), and its action root (BSAParam ActionSlotMainAin) has a
    command for each of the kind's MOVES (else the game has no such move to play), each asked by the enemy's own AI
    (asked_verbs), and none of its kept AI files (kept_ai_files) holds a FORM_REFUSED_NODES node (an event start or
    a GameData write). `ai_global` is the game's AI.Global pack ({member: bytes}, empty when the romfs has
    none)."""
    moves = MOVES.get(name)
    if moves is None:
        raise FormError(f"{name} is not a kind")
    comps = dict(flatten(members, source))
    bsa_member = ref_to_member(comps.get("BSARef"))
    if not bsa_member or bsa_member not in members:
        raise FormError(f"{source} has no BSAParam in its pack")
    bsa = byml.loads(members[bsa_member])
    sched_member = ref_to_member(bsa.get("SchedulerParamPath"))
    if not sched_member or sched_member not in members:
        raise FormError(f"{source}'s BSAParam names no SchedulerParam in its pack")
    sched = byml.loads(members[sched_member])
    fight = [v for v in sched.get("BrainVerbs") or [] if isinstance(v, dict)
             and _num(v.get("BrainVerb")) == FIGHT_BRAIN_VERB]
    if not fight:
        raise FormError(f"{source} has no LandBattle brain verb")
    cont_member = ref_to_member(fight[0].get("ActionSeqContainer"))
    if not cont_member or cont_member not in members:
        raise FormError(f"{source}'s LandBattle container is not in its pack")
    asks = 0
    for seq in byml.loads(members[cont_member]).get("ActionSeqs") or []:
        data = _ai_file(members, ai_global, seq.get("AinPath")) if isinstance(seq, dict) else None
        if data:
            try:
                asks += ainb.count_nodes(data, ASK_NODE)
            except ainb.AinbError:
                pass
    if asks == 0:
        raise FormError(f"{source}'s fight AI names no node to ask moves with")
    check_brain_root(_ai_file(members, ai_global, bsa.get("BrainAinPath")), source)
    root = _ai_file(members, ai_global, bsa.get("ActionSlotMainAin"))
    if not root:
        raise FormError(f"{source}'s action root is in neither its pack nor AI.Global")
    try:
        commands = set(ainb.command_names(root))
    except ainb.AinbError as e:
        raise FormError(f"{source}'s action root: {e}") from None
    every = tuple(moves) + COMMON_MOVES
    missing = [c for c, _ in every if c not in commands]
    if missing:
        raise FormError(f"{source}'s action root has no {', '.join(missing)} command")
    asked = asked_verbs(members, ai_global, bsa, ref_to_member, dict(every))
    unasked = [c for c, v in every if v not in asked and c not in P1_KEPT.get(name, ())]
    if unasked:
        raise FormError(f"no AI of {source} asks {', '.join(unasked)}")
    refused = refused_nodes(members, ai_global, bsa)
    if refused:
        raise FormError(f"{source}'s AI starts an event or writes GameData: "
                        + ", ".join(f"{f} {t}" for f, t in refused))
    return asks


def check_brain_root(data, source):
    """Raise FormError unless the enemy's brain root (`data`, its BSAParam BrainAinPath file) handles the fight verb the
    hook holds the form in: every SelectorBSABrainVerbUpdater of it has a FIGHT_BRAIN_VERB_ENUM case. Any other verb
    takes the selector's __CHILD_ENUM_OTHER child, an Alert node a release game never builds: the game crashed on the
    null node (rc17f/rc17j, every form). Taken from the player's own romfs, so no kind is made whose brain cannot hold it."""
    if not data:
        raise FormError(f"{source}'s brain root is in neither its pack nor AI.Global")
    try:
        selectors = ainb.brain_verb_cases(data)
    except ainb.AinbError as e:
        raise FormError(f"{source}'s brain root: {e}") from None
    if not selectors:
        raise FormError(f"{source}'s brain root has no brain verb selector")
    lacking = [i for i, cases in selectors if FIGHT_BRAIN_VERB_ENUM not in cases]
    if lacking:
        raise FormError(f"{source}'s brain root does not handle LandBattle (selector node {lacking[0]})")


def read_ai_global(pack_dir, read_pack):
    """The game's AI.Global pack ({member: bytes}) from `pack_dir` (romfs/Pack); `read_pack(path)` -> {member: bytes}.
    None there: empty (the kinds whose fight AI is only there are then left out)."""
    try:
        names = sorted((_product(n), n) for n in os.listdir(pack_dir) if _product(n) is not None)
    except OSError:
        return {}
    return read_pack(os.path.join(pack_dir, names[-1][1])) if names else {}


def _product(n):
    """The number of an `AI.Global.Product.<n>.pack.zs` name (newest = highest, by number), else None."""
    head, tail = AI_GLOBAL_GLOB.split("*")
    mid = n[len(head):len(n) - len(tail)] if n.startswith(head) and n.endswith(tail) else ""
    return int(mid) if mid.isdigit() else None


def form_row(source_row, name, overrides):
    """The form's ActorInfo row: the enemy's (model, heaps, its ELink and SLink users so its effects and sounds
    play), calculated wherever it is (`overrides`: build.INFO_OVERRIDES, as the puppet)."""
    row = dict(source_row)
    row.update(overrides)
    row["__RowId"] = name
    return row


# Row 342 P3 (forms-sync-342): the other games' copy of a player's form. Every other game makes `CoopFormCopy_<X>`
# where that player's form is and asks it the moves the form's game asked (lichii/hook/coop_form_copies.h), so the
# others see the real enemy with its own animations. It must not fight on their game: the form's game already
# landed every hit (on its own enemies natively, on another game's as DAMAGE to their owner), and hits on the form
# are its own game's (P1: Link's hearts). So the copy is the form without `SensorHitRef`: the SensorHit component
# holds both the hits an actor gives and the hits it takes (SensorHitParam: AtHitInfoBufferSize and
# TgHitInfoBufferSize, docs/native-puppets.md "Being hit, guarding"); the puppets have none either. Its body,
# model, animations, AI, effects and sounds are the form's.
COPY_VARIANT = True
COPY_DROP_COMPONENTS = ("SensorHitRef",)


def copy_name(form_name):
    """CoopForm_<X> -> CoopFormCopy_<X> (the hook's CoopFormCopies::CopyActorFor makes the same name)."""
    prefix = "CoopForm_"
    if not form_name.startswith(prefix):
        raise FormError(f"{form_name} is not a form actor name")
    return "CoopFormCopy_" + form_name[len(prefix):]


def make_copy_variant(files, form_name, actor_param_path):
    """{member path: bytes} of the copy of form `form_name` from the form's own pack `files` (build_form's
    answer): the same files, its ActorParam under the copy's name, without COPY_DROP_COMPONENTS."""
    name = copy_name(form_name)
    form_ap = actor_param_path(form_name)
    if form_ap not in files:
        raise FormError(f"{form_name} has no ActorParam")
    doc = byml.loads(files[form_ap])
    comps = dict(doc.get("Components") or {})
    for k in COPY_DROP_COMPONENTS:
        comps.pop(k, None)
    out = {k: v for k, v in files.items() if k != form_ap}
    out[actor_param_path(name)] = byml.dumps({"Components": comps})
    return name, out


# The strip's names (A #105 01:35): each form's enemy as the game itself names it, in every language the romfs has.
# Each Mals archive (romfs/Mals/<code>.Product.<n>.sarc.zs: USen, JPja, EUfr ...) holds ActorMsg/Enemy.msbt, whose
# label <enemy>_Name is the enemy's name as the game shows it ("Enemy_IronKnuckle_Black_Name": "Iron Knuckle" in
# USen). Its grammar tags (gender, article) are left out: only the text. Written to NAMES_FILE beside
# coop_puppet.json, one "<form actor>\t<Mals code>\t<name>" line each (UTF-8); the hook's coop_enemy_forms_ui.h
# ParseFormNames reads it and shows the game's language (its font set has those letters).
NAMES_FILE = "coop_form_names.txt"
NAMES_MSBT = "ActorMsg/Enemy.msbt"
MALS_SUFFIX = ".sarc.zs"


def mals_archives(mals_dir):
    """{Mals code: archive path} of romfs/Mals: the highest Product number per code ("USen.Product.110.sarc.zs")."""
    best = {}
    try:
        names = os.listdir(mals_dir)
    except OSError:
        return {}
    for n in names:
        parts = n.split(".")
        if not n.endswith(MALS_SUFFIX) or len(parts) != 5 or parts[1] != "Product" or not parts[2].isdigit():
            continue
        code, num = parts[0], int(parts[2])
        if code not in best or num > best[code][0]:
            best[code] = (num, os.path.join(mals_dir, n))
    return {code: path for code, (_, path) in sorted(best.items())}


def game_names(msbts, sources):
    """{enemy: {Mals code: name}} for each of `sources` (enemy actors) from `msbts` ({Mals code: Msbt of
    NAMES_MSBT}). A language without the label, or whose text is empty, is left out for that enemy."""
    out = {}
    for source in sources:
        label = source + "_Name"
        row = {}
        for code, m in sorted(msbts.items()):
            try:
                items = m.text(label)
            except KeyError:
                continue
            text = "".join(i for i in items if isinstance(i, str)).strip()
            text = " ".join(text.replace("\t", " ").split())
            if text:
                row[code] = text
        if row:
            out[source] = row
    return out


def names_text(forms, names):
    """NAMES_FILE's text: one line per (form actor, Mals code), the forms in `forms`' order ((enemy, actor) pairs)."""
    lines = []
    for source, actor in forms:
        for code, text in sorted(names.get(source, {}).items()):
            lines.append(f"{actor}\t{code}\t{text}")
    return "".join(line + "\n" for line in lines)
