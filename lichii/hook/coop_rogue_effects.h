// SPDX-License-Identifier: GPL-3.0-or-later
//
// Trial of Courage (code prefix rogue): the Effect Runner's pure rules (design-rogue-arsenal section 4.1, phase P0a).
// No emulator code: tests/lichii/rogue_effects_test.cpp. The game's side is coop_rogue_effects_game.h.
//
// - Runner: one timer per armed row. Fire(row, level) when the cooldown(level) has passed since the last fire; no
//   fire while our Link is downed, in an event, in a menu, in a load or in an enemy form (the timer is kept, not
//   reset); a fire over LiveCap is skipped and its timer kept ready; a scene swap re-arms it at a full cooldown.
// - Places: where a make row's actors go: 1.5 m in front of the nearest enemy within 12 m (on its side toward Link),
//   the next actors at the next enemies; with no enemy that near, 2 m ahead of Link's feet.
// - Attribution (design N3 / N4, REVIEW FIX 12-13): by the Life step's own hit record. A sum whose attacker is an
//   actor the Runner made is that fire's hit: on an enemy it takes the row's percent and counts; on our own Link it
//   is dropped (no self-damage) unless PvP is on. Any other sum (an enemy's hit in the same frames) is untouched.
// - ParseCommand: the dev command `/rogue effect <id> [level]` / `/rogue effect off` (LICHII_COOP_ROGUE_DEV=1).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop_rogue_arsenal.h"

namespace CoopRogueEffects {

using Vec3 = std::array<float, 3>;
using Row = CoopRogueArsenal::Row;

inline constexpr float kAimRangeM = 12.0f;  // the nearest enemy within this (design P0a)
inline constexpr float kInFrontM = 1.5f;    // ... the blast this far in front of it (design P0a)
inline constexpr float kAheadM = 2.0f;      // no enemy that near: this far ahead of Link's feet (design P0a)
inline constexpr float kSpreadM = 1.5f;     // CHOICE (P0a builder): more actors than enemies go this far to the side
inline constexpr std::size_t kCapAll = 12;  // design 4.1: 16 copy slots, 4 left for real arrows / bombs

// Design 4.1: live shared effect actors per player = max(1, 12 / max(1, players - 1)). Solo (1 player): 12.
std::size_t LiveCap(std::size_t players);

// What stops a fire (design 4.1); the timer is kept while any holds.
struct Hold {
    bool downed = false;
    bool event = false;
    bool menu = false;
    bool loading = false;  // no Link in the world: a load, the title
    bool in_form = false;  // v1: no fire in an enemy form
    bool Any() const { return downed || event || menu || loading || in_form; }
};

struct Fire {
    const Row* row = nullptr;
    int level = 1;
    std::uint32_t count = 0;  // actors to make now (the row's count, cut to the room under the cap)
    std::uint32_t pct = 100;
};

class Runner {
public:
    enum class Armed : std::uint8_t { ok, unknown, not_live };
    // Arms `id` at `level` (clamped to the row's levels) for our Link; it fires at the next Step. One row in P0a: a
    // new arm replaces the old one.
    Armed Arm(std::string_view id, int level);
    void Disarm();
    bool On() const { return row_ != nullptr; }
    const Row* row() const { return row_; }
    int level() const { return level_; }
    // A scene swap: the timer starts again at a full cooldown from `now_ms`.
    void Rearm(std::uint64_t now_ms);
    // The fire due at `now_ms`, if any. `live`: our made actors still live; `cap`: LiveCap.
    std::optional<Fire> Step(std::uint64_t now_ms, const Hold& hold, std::size_t live, std::size_t cap);

private:
    const Row* row_ = nullptr;
    int level_ = 1;
    std::optional<std::uint64_t> last_;  // the last fire (or re-arm); none: ready
};

// Where `count` actors of a fire go (see above). `foes`: living enemies' places (any order); `facing_yaw`: Link's
// forward as atan2(x, z) (none: +z).
std::vector<Vec3> Places(const Vec3& link, std::optional<float> facing_yaw, const std::vector<Vec3>& foes,
                         std::uint32_t count);
// The index in `foes` of each place's enemy (-1: ahead of Link), same order as Places.
std::vector<int> Targets(const Vec3& link, const std::vector<Vec3>& foes, std::uint32_t count);

// A hit sum at `pct` percent, rounded to the nearest; a positive sum stays at least 1.
std::int32_t Scaled(std::int32_t sum, std::uint32_t pct);

struct Judged {
    enum class Why : std::uint8_t { not_ours, enemy_hit, self_dropped, pvp };
    Why why = Why::not_ours;
    std::int32_t sum = 0;    // what the game takes
    std::uint64_t fire = 0;  // enemy_hit / self_dropped: the fire whose actor hit
};

class Attribution {
public:
    void Made(std::uint64_t actor, std::uint64_t fire, std::uint32_t pct);
    void Gone(std::uint64_t actor);
    void Clear() { made_.clear(); }
    bool Holds(std::uint64_t actor) const { return made_.count(actor) != 0; }
    std::size_t Size() const { return made_.size(); }
    // The Life step's sum on `life` whose record names `attacker` (0: none or unreadable).
    Judged Judge(std::uint64_t life, std::uint64_t attacker, std::int32_t sum, std::uint64_t our_link_life,
                 bool pvp) const;

private:
    struct Entry {
        std::uint64_t fire = 0;
        std::uint32_t pct = 100;
    };
    std::map<std::uint64_t, Entry> made_;
};

// /rogue in the chat (dev switch only). Nothing when the text is not /rogue ("/roguex" is chat).
struct Command {
    enum class Kind : std::uint8_t { show, effect, off, bad };
    Kind kind = Kind::show;
    std::string id;  // effect
    int level = 1;   // effect: 1-5 (default 1)
};
std::optional<Command> ParseCommand(std::string_view text);
// The chat's answer for a command (and the Runner's arm result for an effect).
std::string Usage();

}  // namespace CoopRogueEffects
