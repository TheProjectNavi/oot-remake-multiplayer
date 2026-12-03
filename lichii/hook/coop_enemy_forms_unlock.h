// SPDX-License-Identifier: GPL-3.0-or-later
//
// Enemy forms (row 342, docs/enemy-forms.md): the kill gate. A form is offered only for an enemy kind the player has
// killed on this save. The game keeps that record itself, per save and solo, for its enemy book: a saved Int
// `DefeatedEnemyNum.<actor>` (GameDataList, 134 of them; `HaveDefeatedEnemy_<actor>` is the game's own "that Int > 0").
// Each enemy names the counter it raises in its own EnemyCommonParam (DefeatedNumGameDataHash with
// IsIncrementDefeatedNumOnDeath), and variants name their base kind's (Enemy_Stalchild_Big and the Stalchild both raise
// DefeatedEnemyNum.Enemy_Stalchild): coop_enemy_defeat_counters.inc, written from the romfs by
// tools/puppet_pack/defeat_counters.py. A kind is unlocked while its counter is above 0 in the loaded save, and another
// save has its own. The only save change of ours is a credited kill (below): the game's own record 0 -> 1, never more.
//
// Kill credit. The game raises the counter in its death procedure (main+0x2de8210 -> 0xf06de0 sets the pending bit
// 0x800 -> 0x94ba80 adds 1 to the param's hash through main+0x1100a00), and no step there checks who killed the enemy.
// So a kill made while in a form counts as the player's with no help (the form's hit takes the enemy's life, the
// enemy's own death runs in our game). A kill that lands in another game (an enemy that game owns, killed by our hit)
// runs the death there, not here: that game tells ours (forms-sync-342's KILL_CREDIT) and Credit() sets 1 here the
// game's own way (the Int's queued set, coop::host::GameFlags::set_int), only while the counter is still 0: a kill our
// game already counted (a copy's own death here) or a credit sent twice writes nothing.
//
// Threads: Frame runs on the module frame (present thread); Unlocked, UnlockedKinds, Generation and Credit may be
// called from any thread.
#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopEnemyFormsUnlock {

// The owner's playtest switch (owner 2026-12-01, row 342: "my playtest having all the ones you have finished
// included"): LICHII_COOP_FORMS_ALL=1 offers every form kind from the start, no kill needed. OFF unless set: the normal
// kit has no such line, so a form still needs a kill there. The rc builder puts `LICHII_COOP_FORMS_ALL=1` in the owner
// kit's coop-options.ini only (kit-paths.ps1 Read-KitOptions -> play.ps1 Set-KitOptionVariables -> this variable).
// It writes nothing to the save (the game's DefeatedEnemyNum counters stay the player's own) and needs the forms on.
// forms-off-0131 (owner 2026-12-01: forms out of 0.13.0): ignored while CoopEnemyForms::kBuilt is false
// (CoopEnemyFormsGame::AllUnlocked is false); the owner kit carries no such line any more.
inline constexpr const char* kAllSwitch = "LICHII_COOP_FORMS_ALL";
// On only for "1", "on", "ON", "On"; unset, empty or anything else is off.
constexpr bool AllSwitchOn(const char* value) {
    if (value == nullptr) {
        return false;
    }
    const std::string_view v(value);
    return v == "1" || v == "on" || v == "ON" || v == "On";
}

// One actor and the game's kill counter it raises on death.
struct Counter {
    std::string_view actor;
    std::string_view counter;  // the counter's actor: the Int is "DefeatedEnemyNum." + counter
    std::uint32_t hash;        // murmur3 of that Int's name (the param's DefeatedNumGameDataHash)
};
// The counter `actor` raises; none: the game counts no kill of it (no counter, or IsIncrementDefeatedNumOnDeath false).
std::optional<Counter> CounterFor(std::string_view actor);
// Whether `hash` is a counter some enemy raises (what Credit accepts).
bool IsCounter(std::uint32_t hash);
// Every row of coop_enemy_defeat_counters.inc, sorted by actor (tests).
const std::vector<Counter>& Counters();

using ReadInt = std::function<std::optional<std::int32_t>(std::uint32_t hash)>;
using WriteInt = std::function<bool(std::uint32_t hash, std::int32_t value)>;

// The unlocked kinds, from the counters (pure: the game's reads come in).
class Book {
public:
    // Reads the counter of each of `kinds` (the form kinds, in their order). A kind with no counter is never unlocked;
    // a read that fails (none) keeps that kind as it was. True when the unlocked set changed (Generation goes up).
    // `all` (LICHII_COOP_FORMS_ALL): every one of `kinds` is unlocked, counter or not, and nothing is read.
    bool Read(const std::vector<std::string_view>& kinds, const ReadInt& read, bool all = false);
    // No game (the title, a load): nothing unlocked. True when that changed the set.
    bool Clear();
    bool Unlocked(std::string_view kind) const;
    // The unlocked kinds in the order Read had them.
    std::vector<std::string> Kinds() const;
    std::uint64_t Generation() const { return generation_; }

private:
    std::vector<std::string> order_;
    std::map<std::string, bool, std::less<>> unlocked_;
    std::uint64_t generation_ = 0;
};

// Kills another game landed for us, waiting to be added to our counters.
class Credits {
public:
    static constexpr std::size_t kMax = 64;
    // False (dropped): not a counter, or kMax already wait.
    bool Add(std::uint32_t hash);
    // Each waiting counter still at 0 (or below) is set to 1; one above 0 is left as it is (already counted). A read
    // or write that fails keeps it for the next call (the game's queue was full). Returns the hashes written.
    std::vector<std::uint32_t> Apply(const ReadInt& read, const WriteInt& write);
    std::size_t Waiting() const { return waiting_.size(); }
    // The save left (title, load): its waiting credits are dropped, never written into the next save.
    void Clear() { waiting_.clear(); }

private:
    std::deque<std::uint32_t> waiting_;
};

// The counters are read again this often (a kill shows in the list within this; a load changes the whole set).
inline constexpr std::uint64_t kReadMs = 500;

// The module frame (present thread), every frame. `switch_on`: forms on (LICHII_COOP_ENEMY_FORMS, CoopEnemyForms::
// SwitchOn); off: nothing read, nothing written, nothing unlocked. `in_play`: a save is loaded and the game runs
// (main_base != 0 and the flags are readable); not: nothing unlocked, waiting credits dropped. `kinds`: the form kinds.
// `all_unlocked` (AllSwitchOn(LICHII_COOP_FORMS_ALL)): in play, every one of `kinds` is unlocked (Book::Read `all`);
// credits are still written as without it. Returns the lines to log (a kind unlocked or locked, a credit added); none
// most frames.
std::vector<std::string> Frame(bool switch_on, bool in_play, const std::vector<std::string_view>& kinds,
                               const ReadInt& read, const WriteInt& write, std::uint64_t now_ms, bool all_unlocked);

// For forms-ui-342 and the start rules (any thread).
bool Unlocked(std::string_view kind);
std::vector<std::string> UnlockedKinds();
// Goes up each time the unlocked set changes (a kill of a new kind, another save loaded, back to the title).
std::uint64_t Generation();
// For forms-sync-342 (any thread): another game landed a kill for us; `counter_hash` is CounterFor(the dead enemy's
// actor)->hash in that game. False: not a counter (dropped) or too many waiting.
bool Credit(std::uint32_t counter_hash);

}  // namespace CoopEnemyFormsUnlock
