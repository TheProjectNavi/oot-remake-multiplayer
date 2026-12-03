// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Forest Temple basement's turning floor (docs/dungeon.md, "The turning floor"): Obj_ForestTemple_PivotedFloor_A_01
// at 0 59.5 -3.5, room 27, a capstan a player grabs by one of its two bars and pushes; each push turns it an eighth of
// a lap. Its direction is the int flag ForestTemple_SageOfForest_PivotedFloor_A_01 (InitialDirIndexGameDataPath),
// which co-op shares, but the floor reads it only when the room loads: a turn in one game left the other games' floor
// where it was (run st-pivot, 2026-11-21: the flag set under a loaded floor did nothing). Run st-pivot3 measured a
// push: the actor's own 3x3 turns (yaw 0 to -45 in about 1.4 s, even steps) while the other game's stays at 0, and at
// the turn's end the flag reads 7 (0 before): the yaw is 45 x the direction.
//
// So each game turns its own floor to the shared direction: when the flag's direction and the floor's yaw differ and
// the floor has rested at a direction (a multiple of 45 degrees) for kOwnQuietMs (never during our own player's push,
// which starts slower than a look can tell from one look to the next), our floor is turned the shortest way at the game's own speed (45 degrees in
// 1.4 s) through the game's set-matrix call, which moves its collision too. A player standing on the ring is carried
// with it or shut in by its walls (the design: "blocking them in is better, since it's close and an easy unblock").
// Plain logic: tested in tests/lichii/pivot_test.cpp; coop_objects.cpp reads the floor and drives it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace CoopPivot {

inline constexpr std::string_view kActor = "Obj_ForestTemple_PivotedFloor_A_01";
inline constexpr std::string_view kFlag = "ForestTemple_SageOfForest_PivotedFloor_A_01";
inline constexpr std::uint32_t kFlagHash = 0x4037fff8;
// Row 362: the floor's grab (its ForceControl input) is fed by OR(the basement step switch's focus camera, this saved
// flag) in Logic/ForestTemple_Level_Room_17_Prefab_60db; coop_dungeon.cpp shares the flag.
inline constexpr std::string_view kSwitchFlag = "ForestTemple_Room17_Switch_On_01";
inline constexpr std::uint32_t kSwitchFlagHash = 0x985d21fd;
inline constexpr std::string_view kGrabInput = "ForceControl";

// Row 362, read from the floor's AI (AI/Obj_ForestTemple_PivotedFloor_A_01.root.ainb, in its pack) and the shared
// AI/Capstan.module.ainb (AI.Global pack):
// - ForceControl and Burn only light the floor's torches (ForceControl and Burn: OneShotChemicalRequestIgnite;
//   ForceControl off: put out). They do not gate the grab.
// - The grab prompt is the Capstan module's attention: on while the module input IsSendAttention is on (the floor
//   passes 1) and its blackboard s32 CurrentRotateState is 0; off while it is 1 or 2 (a push turning it). The grab
//   itself (its saddle) is off while the floor's blackboard bool CanRidden is 0 (GrabObjectRidableChange...module).
// - A push counts from the blackboard s32 CurrentDirIndex: QueryObjCapstanCalcNextMoveAngle(CurrentDirIndex, the
//   hinge's angle) gives its TargetIndex; at its end the AI puts CurrentDirIndex and MovedDirIndex to it, snaps the
//   body to that direction's matrix (QueryCapstanCalcTargetDirIndexMtx) and the floor writes its DirIndex to kFlag.
//   CurrentDirIndex is set from kFlag only when the floor is made. So after a turn we drove, the floor's AI still
//   counted from its old direction: our player's next push snapped the floor to old +-1 (a jump) and wrote that
//   wrong direction to every game. The Mover now sets both keys, with the game's own setter, when our turn ends.
inline constexpr std::array<std::string_view, 2> kDirKeys{"CurrentDirIndex", "MovedDirIndex"};
inline constexpr std::string_view kRotateStateKey = "CurrentRotateState";
inline constexpr std::string_view kCanRiddenKey = "CanRidden";
inline constexpr int kPushPerLap = 8;  // CapstanParam PushPerLap

// `dir` as the floor's AI keeps it: 0..7.
int DirOf(int dir);

// Row 362, the receiver's side. The bars' two attention clients (Obj_ForestTemple_PivotedFloor_A_01_Grab_01/_02) send
// ActionType Grab (murmur3 0x7527438e) with only an AreaFan and an AreaBox check (murmur3 0xaae56150, 0xaac1cced),
// 15 m: nothing co-op touches. The player's A press (its do action, coop_dbno_body.h kWorkDoAction) is the ActionType
// the receiver's pick takes: the first valid target of category 0 of its sorted list (patch 0051's note), so another
// target sorted first (a Talk, a Lift or LockOn copy of another player) takes A from the bars with the floor's own
// gate open. The enum, as its names follow in main ("None", "Talk", ..., "Crawl", "Grab", ...): Crawl 14 is the value
// issue 337 proved in a game, so Grab is 15.
inline constexpr std::int64_t kActionGrab = 15;
// The enum's name of an ActionType ("?" past the names read from main).
std::string_view ActionName(std::int64_t type);
// Beside the bars: the do action (-1: not read) when a Grab target is in our Link's attention list `types` (each
// entry's ActionType, -1 not valid); kNoGrabNear when none is (not at a bar, or the bars' attention is off).
inline constexpr int kNoGrabNear = -2;
int GrabPick(const std::vector<std::int64_t>& types, std::optional<std::uint32_t> action);

// One key of an actor's blackboard (coop_brain_state.h addr: the game's layout): its name's slot (what the game's
// setter takes as x1) and its value's address.
struct BoardKey {
    std::uint64_t name_slot = 0;
    std::uint64_t value_at = 0;
};
using ReadFn = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
// The actor's blackboard, [[[actor + 0x270]] + 0x10]; 0 when none (0 or -1).
std::uint64_t BlackboardOf(const ReadFn& read, std::uint64_t actor);
// The key `name` in its s32 group (is_s32) or its bool group; none when not there or a read fails.
std::optional<BoardKey> FindKey(const ReadFn& read, std::uint64_t blackboard, std::string_view name, bool is_s32);

inline constexpr float kStepDeg = 45.0f;             // yaw = 45 x direction (st-pivot3: a push to yaw -45, flag 7)
inline constexpr std::uint64_t kStepMs = 1400;        // one push's turn
inline constexpr std::uint64_t kOwnQuietMs = 600;     // turned only once it has rested this long
inline constexpr float kSameDeg = 1.5f;               // closer than this: at the direction (or a resting place)
inline constexpr float kStillDeg = 0.05f;             // a look to look change bigger than this: it is moving

// The yaw (degrees, -180..180) of direction `dir` (any whole number; 8 a lap).
float YawOfDir(int dir);
// b - a the short way round (degrees, -180..180).
float Short(float a, float b);

// A turn we drive: from `from` to `to` (the short way), started at `start_ms`, `ms` long.
struct Turn {
    float from = 0.0f;
    float to = 0.0f;
    std::uint64_t start_ms = 0;
    std::uint64_t ms = 0;
    // The yaw at `now_ms` (the end's once done).
    float At(std::uint64_t now_ms) const;
    bool Done(std::uint64_t now_ms) const { return now_ms >= start_ms + ms; }
};

// One floor's follower: Look() each scan with our floor's yaw and the shared direction; a turn to drive comes back
// when one starts. The driver writes Turn::At every game frame until Done.
class Follower {
public:
    // `yaw`: our floor's yaw now; `dir`: the shared flag (none: not known yet). Returns a new turn to drive.
    std::optional<Turn> Look(std::uint64_t now_ms, float yaw, std::optional<int> dir);
    // The turn being driven (none: idle or our game's own).
    const std::optional<Turn>& Driving() const { return driving_; }
    // A new floor (the room loaded again): what was seen is forgotten.
    void Reset();

private:
    std::optional<float> last_yaw_;
    std::uint64_t still_ms_ = 0;  // since when our floor has not moved (0: not seen still yet)
    std::optional<Turn> driving_;
};

} // namespace CoopPivot
