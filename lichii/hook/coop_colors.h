// Player colours (docs/puppet.md, "Colour"): each player's puppet is tinted in
// that player's colour, so players tell each other apart. No emulator code
// here, so it is tested on its own.
//
// The tint is the game's own hit flash. The AI node
// ExecuteSetAndCountModelDamageColor (vtable 0x49d4a30, run 0x283f5b0) takes
// the actor's model with 0xc71c20 (actor -> [[actor + 0x270] + 0x260]) and
// sets its colour with 0x2e1d200(model, float rgba[4]): that function only
// copies the four floats to model + 0x20 and, when they changed, ors 4 into
// the model's dirty bits at + 0x120. The node writes (1, 0, 0, 1) for the red
// flash (alpha 0.25 for a softer one) and (0, 0, 0, 0) to end it, so alpha is
// the strength. Being a plain store, the director does it from the SVC
// handler, with no call into the game.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CoopPuppet {
class Guest;
}

namespace CoopColors {

namespace addr {
inline constexpr std::uint64_t kActorParts = 0x270;    // actor -> parts
inline constexpr std::uint64_t kPartsModel = 0x260;    // parts -> model (0xc71c20)
inline constexpr std::uint64_t kModelColor = 0x20;     // 4 x f32: r, g, b, strength
inline constexpr std::uint64_t kModelDirty = 0x120;    // u32 bits
inline constexpr std::uint32_t kDirtyColor = 0x4;      // 0x2e1d200 sets it
// Row 344: the stun look (the blue of a Deku Nut, boomerang or hookshot stun). The game's setter main+0x2e1e970
// (model, f32 ratio), called by the AI node ExecuteModelStunRatio (its run 0x273805c: ratio from the enemy's
// EnemyParam StunColorFadeTime + StunColorIntensityCurve) and by ExecuteSetEnemyDamageColorAndLight
// (IsCancelStunLight), stores the ratio at + 0x94 and the value drawn at + 0x9c (the ratio, or its curve's value
// when + 0x12a bit 6 is set), then ors 0x8000 into the dirty bits. The colour is SpecialFxParam's
// StunFxColorHigh/Middle/Low (the damage look's sibling: ratio + 0x90/+ 0x98, bit 0x4000, setter 0x6323d0).
inline constexpr std::uint64_t kModelStun = 0x94;      // f32 ratio
inline constexpr std::uint64_t kModelStunShown = 0x9c;  // f32 drawn
inline constexpr std::uint32_t kDirtyStun = 0x8000;     // 0x2e1e970 sets it
// Row 349: the damage look, the stun look's sibling (setter main+0x6323d0: ratio + 0x90, drawn + 0x98, bit 0x4000).
inline constexpr std::uint64_t kModelDamage = 0x90;       // f32 ratio
inline constexpr std::uint64_t kModelDamageShown = 0x98;  // f32 drawn
inline constexpr std::uint32_t kDirtyDamage = 0x4000;     // 0x6323d0 sets it
}  // namespace addr

using Rgba = std::array<float, 4>;

// The default strength (alpha) of a tint: enough to tell players apart and
// keep the tunic's own colours readable. LICHII_COOP_PUPPET_TINT overrides it.
inline constexpr float kDefaultStrength = 0.45f;

// A colour name (case does not matter) or #RRGGBB / RRGGBB. Nothing for
// anything else, and for "" (no colour chosen).
std::optional<std::uint32_t> Parse(std::string_view text);
// The names Parse knows, comma-separated, for error messages and the docs.
const char* Names();
// "#RRGGBB".
std::string Text(std::uint32_t rgb);
// The tint written for a colour: its channels as 0..1 and `strength` as alpha
// (clamped to 0..1). Strength 0 is no tint at all.
Rgba TintOf(std::uint32_t rgb, float strength);
// LICHII_COOP_PUPPET_TINT as a strength: a number 0 to 1, "0" or "off" turns
// the colours off. Unset or bad: kDefaultStrength.
float StrengthFrom(const char* text);

// The tunic a colour gets (docs/puppet.md, "Colour"): the preset of the
// puppet pack nearest it, as the actor suffix "Red", "Blue", ... (actor
// CoopPuppet_<Age>_<Suffix>, tools/puppet_pack/tunic.py COLORS), or "" for
// green, the game's own tunic (the plain CoopPuppet_<Age>).
std::string_view TunicOf(std::uint32_t rgb);
// Every suffix TunicOf returns besides "".
const std::vector<std::string_view>& Tunics();
// The colour a tunic copy's suffix stands for ("Red": 0xFF3030); nothing for one that is not.
std::optional<std::uint32_t> TunicColour(std::string_view suffix);

// 0.11.9 (the owner: any colour, exactly): each other player wears a tunic copy of their own, repainted live in their
// exact colour (CoopLook's puppets' tunics). The nine coloured copies are given out by player number, each to the
// one nearest of those still free; never the plain (green) puppet, whose tunic is the game's own texture the Kokiri
// share. `exact`: the player has a copy no one before them has, so its painting is theirs; past nine players, the
// rest share the copy nearest their colour (TunicOf, green included), shown in that preset as before.
struct TunicCopy {
    std::string suffix;   // "Red".."Black", or "" for the plain puppet
    bool exact = false;
};
// `before`: the last round's (review round 2): a player who stays keeps the exact copy they had (a join, a rejoin or
// another player's colour change never moves them, so their puppet is not made again); only players without one get
// one from those still free.
std::map<std::uint8_t, TunicCopy> AssignTunicCopies(const std::vector<std::pair<std::uint8_t, std::uint32_t>>& players,
                                                   const std::map<std::uint8_t, TunicCopy>& before = {});
// Row 387 (owner: each name tag in its player's tunic colour): the colour each player's puppet's tunic is drawn in,
// from `players` (number, colour) and AssignTunicCopies' `copies`. `repainted` (the pack has the copies' files): an
// exact copy is painted in its player's colour; a shared one (past nine players) is the copy another player has
// exact, so it shows in that player's colour, else in its preset (TunicColour); the plain puppet ("") is the game's
// own tunic, `plain`. Not repainted: each puppet is its colour's preset actor (TunicOf), unpainted.
std::map<std::uint8_t, std::uint32_t> TunicsShown(const std::vector<std::pair<std::uint8_t, std::uint32_t>>& players,
                                                  const std::map<std::uint8_t, TunicCopy>& copies, bool repainted,
                                                  std::uint32_t plain);

// The actor's model, or 0 when the actor has none (yet).
std::uint64_t ModelOf(CoopPuppet::Guest& guest, std::uint64_t actor);

enum class Applied { no_model, same, written };
// Writes `tint` into the actor's model as 0x2e1d200 does: the four floats,
// and the dirty bit, only when they differ from what is there.
Applied Apply(CoopPuppet::Guest& guest, std::uint64_t actor, const Rgba& tint);

// Row 344: a model's stun look (addr::kModelStun, kModelStunShown).
struct Stun {
    float ratio = 0.0f;
    float shown = 0.0f;
    bool operator==(const Stun&) const = default;
};
// The actor's stun look now; nullopt when it has no model (yet).
std::optional<Stun> ReadStun(CoopPuppet::Guest& guest, std::uint64_t actor);
// Writes `stun` into the actor's model as 0x2e1e970 does (both floats, then the dirty bit), only when it differs.
Applied ApplyStun(CoopPuppet::Guest& guest, std::uint64_t actor, const Stun& stun);

// Row 349: a model's hurt look: the hit flash colour (addr::kModelColor, what the AI node
// ExecuteSetAndCountModelDamageColor sets: (1, 0, 0, 1) the red flash, 0 to end it) and the damage look
// (addr::kModelDamage, kModelDamageShown).
struct Hurt {
    Rgba colour{};
    float damage = 0.0f;
    float damage_shown = 0.0f;
    bool operator==(const Hurt&) const = default;
};
// The actor's hurt look now; nullopt when it has no model (yet).
std::optional<Hurt> ReadHurt(CoopPuppet::Guest& guest, std::uint64_t actor);
// Writes `hurt` into the actor's model as the game's setters do (the colour with dirty bit 0x4, the damage pair
// with 0x4000), each part only when it differs.
Applied ApplyHurt(CoopPuppet::Guest& guest, std::uint64_t actor, const Hurt& hurt);

// Row 344: the stun look (Stun), row 349: the hurt look (Hurt) of the copies of other players' enemies, as their
// owners' games draw it. Each frame Show gets every copy we do not own with the look its owner's sample shows now
// (0 when its sample has none or is stale), and every other enemy the walk knows (ours, or no owner) with nullopt.
// A look is written only while it is not 0, and the 0 that ends it only to a copy we wrote one to: a copy's own
// stun or flash in our game (a hit of ours; a stun hands it to us) is left as its game draws it, and so is every
// enemy of an older owner (it sends no look). An enemy that became ours gets its 0 once, so no colour stays on it.
template <class T>
class ModelLooks {
public:
    struct Want {
        std::uint64_t actor = 0;
        std::optional<T> look;  // nullopt: not a copy of another player's (now)
    };
    // Returns how many writes were made. Actors not in `wants` (gone from the walk) and actors `alive` says are
    // gone are forgotten unwritten (their memory may hold another thing now).
    std::size_t Show(CoopPuppet::Guest& guest, const std::vector<Want>& wants,
                     const std::function<bool(std::uint64_t)>& alive = {});
    // Sharing stopped (left, dropped): the 0 to each look we wrote, on an actor still alive; then none kept.
    std::size_t EndAll(CoopPuppet::Guest& guest, const std::function<bool(std::uint64_t)>& alive = {});
    std::size_t Shown() const { return written_.size(); }

private:
    std::map<std::uint64_t, T> written_;  // copies whose model holds a look we wrote (not 0)
};
using StunLooks = ModelLooks<Stun>;
using HurtLooks = ModelLooks<Hurt>;

}  // namespace CoopColors
