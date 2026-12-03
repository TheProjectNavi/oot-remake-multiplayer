// SPDX-License-Identifier: GPL-3.0-or-later
//
// Row 11 looks (docs/native-player.md, "Looks on the real Player"): the real Player_<Age> that shows another player
// wears that player's whole look, the same as their CoopPuppet_* copy, by taking the copy's textures.
//
// Why textures and how (read from the game, dump/main.plain build e0f3ccfa):
// - Every colour co-op gives a puppet is in the textures its pack model names (the tunic copy's tile, dark tile and
//   other tunic textures, two-colour vest/leather, the hair copy, the gear copies C<k>_*), painted live in that
//   player's exact colours by the puppets' wardrobes (texture overrides found by the copies' own marked texels).
//   A real Player's model is Player_<Age>, which names YOUR textures (the S letter copies): drawn as it is, it wears
//   your look.
// - A model unit's material object (unit +0x108 / +0x110, coop_char_colours.cpp MaterialObject) keeps its own list of
//   bound textures: the engine's routine kSetTexture (main+0x34A5910) stores {texture, descriptor slot} at
//   [object + 0x50][place] and [object + 0x58][place] and calls the object's update hook at +0x78 when it changed;
//   the routine right after it (main+0x34A5970) sets every place back from the material's resource ([object] + 0x18,
//   count [object] + 0xa3, slot = [[texture + 0x40] + 0x90]). So the binding is the object's (each model instance),
//   not the shared resource's: one Player can draw another model's textures while every other actor keeps its own.
// - The donor is the player's own puppet (kept made, parked out of sight, by the Director): same Player_<Age> model
//   layout (the pack's tunic copies are the game's model with other texture names), so unit u, material m, place p
//   of the donor is the same piece as on the real Player. Each frame the real Player's places that differ from the
//   donor's get the donor's texture with the engine's own routine; one already the same costs only reads.
// - Shader parameters (eyes, Character Select hair, the Master Sword grip, row 277) are not textures: those the
//   caller puts on the real Player's model with CoopCharColours / CoopGearParams as on a puppet.
// - Gear: each worn piece (the equipment handles CoopCharColours walks) of the donor is matched to the real Player's
//   piece in the same handle; the same item model takes the donor piece's textures. A different item (your save's
//   sword where they hold another) is a mismatch: Result::gear_mismatch + its handle in Result::undressed. Only that piece is left as it is:
//   the real Player stays (its Lifter is the only way this screen lifts that player), Dresser::Undressed.
//
// No emulator or Hookshot code: the runtime gives the reads and the calls (CoopCharColours::Game). Any one thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "coop_char_colours.h"

namespace CoopNativeLook {

inline constexpr std::uint64_t kSetTexture = CoopCharColours::kSetTexture;   // (object, place, &{texture, slot})
inline constexpr std::uint64_t kObjTextures = 0x50, kObjSlots = 0x58;          // a material object's live lists
inline constexpr std::uint64_t kResSamplers = CoopCharColours::kMatSamplers;   // [object] + 0xa2
inline constexpr std::uint64_t kResTextures = CoopCharColours::kMatTextures;   // [object] + 0xa3: places
inline constexpr std::size_t kMaxUnits = 64, kMaxMaterials = 256;
// Guest memory the copier keeps its argument in (16 bytes: {texture, slot}).
inline constexpr std::uint64_t kCellBytes = 0x10;

// One model's look-up, kept between frames (the units and their material counts; a new unit pointer starts anew).
struct Model {
    std::uint64_t actor = 0;
    struct Unit {
        std::uint64_t unit = 0;
        std::int64_t materials = -1;   // the unit's own count (its +0xc8 virtual); -1 not asked yet
    };
    std::vector<Unit> units;
};

// One real Player's state: its body and its gear pieces (by handle), each against the donor's.
struct State {
    std::uint64_t cell = 0;   // kCellBytes of guest memory; 0: none, nothing is done
    Model body_donor, body;
    struct Piece {
        std::uint32_t handle = 0;   // the equipment handle (0..20)
        Model donor, target;
    };
    std::vector<Piece> pieces;
};

struct Result {
    std::size_t calls = 0;        // game calls made (material counts and kSetTexture)
    std::size_t set = 0;          // places given the donor's texture this frame
    std::size_t same = 0;         // places already the donor's
    bool failed = false;          // a read of a known object or a call failed: the frame stops there
    bool cut = false;             // the call budget ran out: the rest next frame
    bool waiting = false;         // a model is not there yet (no units): try again next frame
    bool body_mismatch = false;   // the models are not the same layout: the real Player cannot show this look
    bool gear_mismatch = false;   // a worn piece is another item than the donor's (or worn on one side only)
    std::string why;              // the first mismatch, for the log
    std::uint32_t undressed = 0;  // gear_mismatch: bit = the equipment handle of each piece that differs
    // Every place of the body and of each worn piece is the donor's (nothing waiting, cut, failed or mismatched).
    bool Matches() const { return !failed && !cut && !waiting && !body_mismatch && !gear_mismatch; }
};

// Gives `target`'s model (a real Player) and its worn gear pieces every texture of `donor`'s (that player's puppet).
// At most `max_calls` game calls. `state` keeps the look-ups; a donor or target actor other than the state's starts
// that side anew. `idle_handles` (bit = equipment handle): handles their player wears nothing in now. A piece only
// one side still has there is a carried piece (the held item, a tool) its player emptied the slot of: no call takes
// such a piece off, it stays put away on the copy that wore it, and a copy made later never gets it. Nothing of
// their look shows there, so it is no mismatch (owner rc0130: the donor's fresh copy after a lift had no slingshot,
// the real Player still did, and the real Player was refused: no carry on that screen from then on).
Result Copy(const CoopCharColours::Game& game, State& state, std::uint64_t donor, std::uint64_t target,
            std::size_t max_calls = 64, std::uint32_t idle_handles = 0);

// Only the model's textures (no gear walk): one actor's model to another's (the body, or one gear piece).
Result CopyModel(const CoopCharColours::Game& game, std::uint64_t cell, Model& donor, Model& target,
                 std::size_t max_calls = 64);

}  // namespace CoopNativeLook

namespace CoopNativeLook {

// The Director's side of it (coop_puppet.h Director::NativeLooks): each frame, every remote player's real Player
// takes its donor's look; a look that cannot be shown makes only that player the plain copy again.
struct Wearer {
    std::uint8_t number = 0;
    std::uint64_t actor = 0;        // the real Player
    std::uint64_t donor = 0;        // its player's parked puppet; 0 not live yet
    std::uint64_t cell = 0;         // kCellBytes of guest memory (the real Player's block)
    std::string donor_name;         // another donor actor: the copy starts anew
    std::uint64_t look_key = 0;     // passed to `fail`
    std::uint32_t idle_handles = 0; // Copy's `idle_handles` (Director::LookView::idle_handles)
};

class Dresser {
public:
    // A donor not live, or a model not there, this long after the real Player came: that player is refused.
    static constexpr std::uint64_t kWaitMs = 15000;
    // A body mismatch seen this long without a break: refused. A gear difference seen this long (a donor still
    // putting its gear on) never refuses: the real Player is dressed with that piece left as it is (Undressed).
    static constexpr std::uint64_t kMismatchMs = 3000;
    static constexpr std::size_t kCallsPerFrame = 192, kCallsPerWearer = 64;
    // `transient`: a wait ran out (no donor made, or its model not there, in kWaitMs: a slow scene load), not a look
    // the real Player cannot wear (a mismatch): CoopPuppet::NativeLookFailed tries it again after the next scene load.
    using Fail = std::function<void(std::uint8_t number, std::uint64_t look_key, const std::string& why, bool transient)>;
    using Say = std::function<void(const std::string&)>;
    // Returns the game calls made.
    std::size_t Frame(const CoopCharColours::Game& game, const std::vector<Wearer>& wearers, std::uint64_t now_ms,
                      const Fail& fail, const Say& say);
    // Row 11 animations: the real Player of player `number` that has worn its player's look (matched once, not
    // refused) as of the last Frame; 0 none. Until then it is not shown (CoopPuppet::NativeDressed).
    std::uint64_t Dressed(std::uint8_t number) const {
        for (const auto& k : kept_) {
            if (k.number == number && k.dressed && !k.refused) return k.actor;
        }
        return 0;
    }

    // design-look-mismatch: the equipment handles (bits) of player `number`'s real Player whose piece differs from
    // its donor's as of the last Frame (seen kMismatchMs); 0 none. The body and the other pieces wear their look.
    std::uint32_t Undressed(std::uint8_t number) const {
        for (const auto& k : kept_) {
            if (k.number == number && !k.refused) return k.undressed;
        }
        return 0;
    }

private:
    struct Kept {
        std::uint8_t number = 0;
        std::uint64_t actor = 0;
        std::string donor_name;
        State state;
        std::uint64_t since_ms = 0;       // this real Player with this donor
        std::uint64_t mismatch_ms = 0;    // the body mismatch seen since; 0 none
        std::uint64_t gear_ms = 0;        // a gear difference seen since; 0 none
        std::uint32_t undressed = 0;      // the differing handles said (Undressed)
        bool dressed = false;             // matched once (said)
        bool refused = false;             // failed (said once)
        bool said_failed = false;         // a failed read/call said once
    };
    std::vector<Kept> kept_;
    std::size_t first_ = 0;   // the wearer started first: one further each frame (the budget)
};

}  // namespace CoopNativeLook
