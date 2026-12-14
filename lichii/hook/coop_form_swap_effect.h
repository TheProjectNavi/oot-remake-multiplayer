// SPDX-License-Identifier: GPL-3.0-or-later
//
// The form swap effect (design-form-swap-effect-0143, row 457): turning into an enemy form and back is marked by the
// game's own Farore's Wind warp effect and sound on a Link's own users, nothing of ours drawn or added.
//
// The key FaroreWind_Warp is a top-level key of Link's own effect user (romfs ELink2: users Player and Player_Adult,
// call table entry 141, children _00 / _01 in the always-loaded static effect bundle); the sounds
// Magic_Farore_WarpStart / Magic_Farore_WarpEnd are named by Link's own sound users (romfs SLink2: Player,
// Player_Child, Player_Adult). Each is started with the game's own two calls, search (main+0x43db00: accessor, &asset,
// name) then emit (main+0x440630: user, &asset, &handle, 0), as the Link copies' LINK_EFFECT / LINK_SOUND Players and
// the Navis' calls do (coop_link_sound.h, coop_emote_body.cpp); a started effect is stopped by the game's handle kill
// after kEffectMaxMs at most.
//
// Each game decides alone from what it already knows, nothing is sent (protocol unchanged): on our screen the
// forms Session's start and leave (coop_enemy_forms_game.cpp). In = the effect + WarpStart on our Link the frame the
// body is ASKED (Link still shown), the effect once more at the body's first live frame when that came more than
// kCoverMs later; out = the effect + WarpEnd the frame the body goes with an effect reason (EffectLeave), Link shown
// again; form to form = the old body's out only (the next body starts without an in). A Heroes vs Villains
// possession's start and end are quiet. Our own swap emits are neither muted by the form mute nor caught for
// LINK_EFFECT / LINK_SOUND (CoopLinkSound::InSwapBlock): the game's own Farore's Wind stays caught and sent as today.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "coop_enemy_forms.h"

namespace CoopPuppet {
class Guest;
struct Call;
}  // namespace CoopPuppet

namespace CoopFormSwapEffect {

inline constexpr const char* kEffectKey = "FaroreWind_Warp";       // Link's ELink user (entry 141)
inline constexpr const char* kSoundIn = "Magic_Farore_WarpStart";  // Link's SLink users: the vanish
inline constexpr const char* kSoundOut = "Magic_Farore_WarpEnd";   // ... and the arrival
// A CHOICE (design kCoverFrames = 30, 0.5 s at 60 frames a second): the body's first live frame this much later than
// its ask gets the effect once more (a slow first make: the swirl still covers the body's arrival).
inline constexpr std::uint64_t kCoverMs = 500;
// A CHOICE (design N1): a started effect / sound is stopped with the game's handle kill after this at most (a key that
// loops outside its own action cannot stay).
inline constexpr std::uint64_t kEffectMaxMs = 3000;

enum class Emit : std::uint8_t { none, in, cover, out };
std::string_view EmitName(Emit e);

// Whether a form's end shows the out effect: the player's own ends (the forms button or a strip pick of Link, A at a
// door / ladder / talk). Every other end (death, event, scene, void-out, switch off, not made, no driver, gone) is
// quiet, as the design's 4.4 says.
constexpr bool EffectLeave(CoopEnemyForms::Leave l) {
    return l == CoopEnemyForms::Leave::button || l == CoopEnemyForms::Leave::do_action;
}

// The pure rule for one screen's body of one player, one Step a frame.
class Rule {
public:
    struct In {
        std::uint64_t epoch = 0;    // the body wanted now (0: none); a new number is a new body
        bool live = false;          // the body is made and live (Link hidden)
        bool quiet_start = false;   // read on a new epoch: no in (a possession, a switch's next body, a restore)
        bool effect_leave = false;  // read when the body goes: the out effect shows
    };
    struct Out {
        Emit emit = Emit::none;     // at most one a frame
        bool went_live = false;     // this Step saw the body's first live frame
        std::uint64_t live_after_ms = 0;  // ... this long after its ask
    };
    Out Step(const In& in, std::uint64_t now_ms);
    std::uint64_t Epoch() const { return epoch_; }

private:
    void Begin(std::uint64_t epoch, bool in_shown, std::uint64_t now_ms);
    std::uint64_t epoch_ = 0;
    bool in_shown_ = false;   // this body's start showed the in (so a late live re-covers)
    bool live_seen_ = false;
    std::uint64_t asked_ms_ = 0;
};

// The game's side: starts the asked effect + sound on one Link's users with the game's own calls (the calc thread's
// caller), and stops them after kEffectMaxMs. Asks come from any thread.
class Starter {
public:
    using Say = std::function<void(const std::string&)>;
    // Block layout (one block of the game's malloc, made on the first ask).
    static constexpr std::uint64_t kEffectAsset = 0x00;
    static constexpr std::uint64_t kSoundInAsset = 0x08;
    static constexpr std::uint64_t kSoundOutAsset = 0x10;
    static constexpr std::uint64_t kEffectHandle = 0x18;
    static constexpr std::uint64_t kSoundHandle = 0x20;
    static constexpr std::uint64_t kText = 0x28;  // one name at a time for the search (kTextMax bytes)
    static constexpr std::size_t kTextMax = 0x40;
    static constexpr std::uint64_t kBlockSize = 0x80;
    static constexpr std::size_t kAsksMax = 4;

    // `who`: the Link the lines name ("our Link", "P2's Link copy"); `own`: our own Link's (its block is the one
    // the emit wrap lets through, CoopLinkSound::SetSwapBlock).
    explicit Starter(std::string who = "our Link", bool own = true) : who_(std::move(who)), own_(own) {}
    void Ask(Emit e);
    // The caller's step: `link` the Link's actor (0: none: asks are dropped); `note` follows the started line (phase 2:
    // whether the Link copy was shown). Returns the next game call, or none.
    std::optional<CoopPuppet::Call> Next(CoopPuppet::Guest& guest, bool after_call, std::uint64_t result,
                                         std::uint64_t now_ms, std::uint64_t main_base, std::uint64_t link,
                                         const Say& say, std::string_view note = {});
    std::uint64_t Block() const { return block_; }
    // Anything asked, started or still to stop (the caller looks for bodies only then). Any thread.
    bool Busy();

private:
    enum class Pending : std::uint8_t { none, malloc, search, emit_effect, emit_sound, kill_effect, kill_sound };
    enum class Asset : std::uint8_t { effect, sound_in, sound_out };
    struct Found {
        bool tried = false;
        bool found = false;
    };
    std::optional<CoopPuppet::Call> Search(CoopPuppet::Guest& guest, std::uint64_t main_base, Asset a,
                                           std::uint64_t user, const Say& say);
    Found& FoundOf(Asset a);
    std::uint64_t CellOf(Asset a) const;

    std::string who_;
    bool own_ = true;
    std::mutex mutex_;
    std::deque<Emit> asks_;
    std::optional<Emit> job_;
    bool effect_done_ = false;  // the job's effect step is done (started or not found)
    Pending pending_ = Pending::none;
    Asset searching_ = Asset::effect;
    std::uint64_t block_ = 0;
    std::uint64_t effect_user_ = 0;
    std::uint64_t sound_user_ = 0;
    Found effect_{}, sound_in_{}, sound_out_{};
    std::uint64_t effect_ms_ = 0;  // a started effect's start (0: none runs)
    std::uint64_t sound_ms_ = 0;   // a started sound's
    std::uint64_t alive_frames_ = 0;  // frames the effect user was seen playing the key (design N1's line)
};
Starter& TheStarter();

// Phase 2: one Starter for each other player's Link copy (players 1..kPlayers), run by one caller: a chain of calls
// goes on with the Starter that asked the last one, then the next players' in turn.
class Starters {
public:
    static constexpr std::uint8_t kPlayers = 16;  // = coop::protocol::kMaxPlayers
    Starters();
    void Ask(std::uint8_t player, Emit e);
    bool Busy();
    // `body`: the player's Link copy (0: none) and whether it is shown (not parked for a hide).
    struct Body {
        std::uint64_t actor = 0;
        bool shown = false;
    };
    using BodyOf = std::function<Body(std::uint8_t player)>;
    std::optional<CoopPuppet::Call> Next(CoopPuppet::Guest& guest, bool after_call, std::uint64_t result,
                                         std::uint64_t now_ms, std::uint64_t main_base, const BodyOf& body_of,
                                         const Starter::Say& say);

private:
    std::deque<Starter> starters_;  // [0] unused; (a deque: Starter holds a mutex, never moved)
    std::uint8_t active_ = 0;       // the Starter whose call runs now (0 none)
};
Starters& TheCopyStarters();

// A start the next new body takes quietly (no in): the keep-over-load restore calls this before it asks the form
// again (design 4.4 "Overlap"). Any thread; taken by the next new epoch.
void QuietNextStart();
bool TakeQuietNextStart();

}  // namespace CoopFormSwapEffect
