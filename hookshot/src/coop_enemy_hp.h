// design-enemy-health-display (reports/design-enemy-health-display.md), phase 0: the probe. Our live Z-target's life,
// read on the game's thread and LOGGED only (nothing drawn, nothing sent, no protocol change), so the owner's rc log
// says which actor Navi's id names on each enemy, boss and part, whether it has a Life value and how many life points
// a hit takes (the design's Not-proven 1 and 2). At most kMaxLines lines a session.
// Phase 1: on only with env COOP_ENEMY_HEARTS=1 (off: no read, no call at all); the probe's state then feeds the party
// HUD's foe block (Shown, HeartQuarters) every frame, after the line cap too (the cap stops lines, not reads).
//
// Lines (`enemy-hp: ` first):
//   show <actor name> life=N max=N src=own    a new target, or the life / max of the one shown changed
//   show <actor name> life=- max=- src=none   a new target with no readable life (no Life component or value entry,
//                                             max <= 0): phase 1 shows nothing for it
//   hide unlock    the lock ended (said kLingerMs later; a new lock on it in between keeps it)
//   hide dead      the target's life reached 0 (said kLingerMs later)
//   hide unload    the target's actor left the actor list (at once)
//   hide no-actor  the lock's id is on no actor of the list (looked for again every kFindEveryFrames frames)
//   hide no-life   the target shown had a life and it can no longer be read
//   hide player    the target is a player's body (phase 2 names them; phase 0 never does)
//   hide menu      a game menu came up (at once)
//   hide no-part   phase 1: no free pack slot (NoPart; once a target)
// src=owner (a boss copy's owner_life) is phase 2's; phase 0 says own or none only.
//
// Life -> hearts (section 2, the ONE rule): Eff and HeartsFor; phase 1 draws them, phase 0 only tests them.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopPuppet {
class Guest;
}
namespace CoopFairy {
class IdActor;
}

namespace CoopEnemyHp {

inline constexpr int kPointsPerHeart = 4;         // life points a heart (Not-proven 2: the P0 lines settle it)
inline constexpr int kMaxHearts = 20;             // the pack's 20 whole hearts (coop_party_hud.h)
inline constexpr std::uint64_t kLingerMs = 2000;  // kept after the lock ends or the target dies
inline constexpr int kMaxLines = 40;              // lines a session
inline constexpr std::uint64_t kFindEveryFrames = 30;  // a lock's id not on the list: looked for again this often

// The Life read (lichii/hook/coop_objects.cpp header + kLifeValue / kLifeMax; coop_hookshot.cpp's Life step reads the
// same): component = [[actor + 0x270] + 0x2b8] (CoopBossNative::addr::kActorComponents / kComponentLife), life s32 at
// [component + 0x1c10] + 8, max s32 at [component + 0x1c18] + 8.
inline constexpr std::uint64_t kLifeValue = 0x1c10;
inline constexpr std::uint64_t kLifeMax = 0x1c18;
inline constexpr std::uint64_t kEntryValue = 8;

struct Life {
    std::int32_t life = 0;
    std::int32_t max = 0;
};

// ceil(raw x pct / 100); pct <= 0 counts as 100 (no Kind). raw <= 0 -> raw.
std::int32_t Eff(std::int32_t raw, int pct);

struct Hearts {
    int hearts = 0;    // whole hearts shown (1..kMaxHearts)
    int quarters = 0;  // quarters filled (0..hearts x 4)
    int per = 1;       // life points a quarter (> 1: the text line says "x<per>")
};
// From effective life and max: per = max(1, ceil(eff_max / (kPointsPerHeart x kMaxHearts))), hearts =
// ceil(eff_max / (4 x per)) capped to 1..kMaxHearts, quarters = ceil(eff_life / per) capped to 0..hearts x 4.
// eff_max <= 0: nothing.
std::optional<Hearts> HeartsFor(std::int32_t eff_life, std::int32_t eff_max);
// Each whole heart's quarters filled (0..4), as the party HUD's blocks take them.
std::vector<int> HeartQuarters(const Hearts& h);

enum class Hide { unlock, dead, unload, no_actor, no_life, player, menu, no_part };
std::string_view HideName(Hide h);

// What the glue found for one actor id this frame.
struct Look {
    bool found = false;          // an actor with that id is on the list (and present)
    bool player = false;         // it is a player's body (phase 2)
    std::string name;            // its name ("?" unread)
    std::optional<Life> life;    // its life and max; none: no Life component / value entry
};

// The pure probe: which id is the target this frame (the live lock; else the last one, kept kLingerMs), what it says.
// Frame returns the lines to log (already capped: none once kMaxLines were said).
class Probe {
public:
    std::vector<std::string> Frame(std::uint64_t now_ms, bool menu, std::optional<std::uint32_t> lock,
                                   const std::function<Look(std::uint32_t id)>& look);
    bool Done() const { return lines_ >= kMaxLines; }   // (no more lines; Frame still follows the target)
    // Phase 1: the target shown now with a readable life (kept while it lingers: unlock, or dead at life 0); none
    // while nothing is shown or the shown target has no life (src=none).
    struct Showing {
        std::uint32_t id = 0;
        Life life;
    };
    std::optional<Showing> Shown() const;
    // Phase 1: the HUD had no free pack slot for the shown target: `hide no-part` once a target.
    void NoPart(std::vector<std::string>& out, bool no_part);
    int Lines() const { return lines_; }

private:
    void Say(std::vector<std::string>& out, std::string line);
    void Hidden(std::vector<std::string>& out, Hide why);
    void Clear();
    void Expire(std::vector<std::string>& out, std::uint64_t now_ms, std::optional<std::uint32_t> lock);

    std::optional<std::uint32_t> id_;  // the target (shown or tried)
    bool shown_ = false;               // a show line stands for id_ (no hide yet)
    bool had_actor_ = false;           // id_'s actor was found
    bool had_life_ = false;            // a life was read for id_
    bool no_actor_said_ = false;       // hide no-actor said for id_
    bool no_part_said_ = false;        // hide no-part said for id_
    std::optional<Life> last_;         // the life last said
    std::optional<std::uint64_t> linger_until_;
    Hide linger_why_ = Hide::unlock;
    std::optional<std::uint32_t> gone_;  // the id whose hide was said while the lock stayed on it (no new show)
    int lines_ = 0;
};

// Glue (the game's thread): the Life read of `actor` (none: no component, no value entry, unread).
std::optional<Life> ReadLife(CoopPuppet::Guest& guest, std::uint64_t actor);
// Glue: id -> Look through the shared find (CoopFairy::IdActor), its name and its Life.
Look LookAt(CoopPuppet::Guest& guest, std::uint64_t main_base, CoopFairy::IdActor& find, std::uint32_t id,
            std::uint64_t frame);

}  // namespace CoopEnemyHp
