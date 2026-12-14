// SPDX-License-Identifier: GPL-3.0-or-later
//
// Trial of Courage (code prefix rogue), phase P0a (design-rogue-arsenal "Phase P0a"): the Effect Runner in the game.
// Hidden: nothing here runs unless LICHII_COOP_ROGUE_DEV=1 and the chat's /rogue effect <id> [level] armed a row
// (solo too: the chat box takes the command with no session). Mode off: the Runner is never constructed, the Life
// step's hook is one atomic load, /rogue is ordinary chat.
//
// - The make block (design fact 1-2): each fire's actors are asked of the copy director (CoopSpawn::Director::SetRogue,
//   the game's own create, solo too) as the game's own Item_Bomb (Copy::real, never a stand-in), placed by
//   CoopRogueEffects::Places; once made, its act is explode: the director sets its life to 0 (the game's own explosion).
// - Attribution (N3 / N4): the Life step's sum whose record's attacker is one of those bombs: on an enemy it takes the
//   row's percent and is counted for its fire; on our own Link it is dropped (unless PvP is on).
// - Logs (coop: family): 'coop: rogue: effect bomb_bloom fired, hit <n>' (per fire, once its bombs are gone), 'rogue: self hit dropped <a>',
//   'rogue: effect off'; hits near a fire that name another attacker are named once each (the N3 check).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace CoopRogueEffectsGame {

// LICHII_COOP_ROGUE_DEV=1 (read once).
bool DevOn();

// Any thread (the chat box): /rogue with the dev switch on: done here, its answer is the line returned. Nothing:
// not ours (the switch is off, or the text is not /rogue), it goes on as chat.
std::optional<std::string> OnChat(std::string_view text);

// The module frame (present thread), every frame, co-op on or off. main_base 0: no game. `players`: this game's
// party (1 solo). Returns at once while no row is armed and none of our bombs is left.
void Frame(std::uint64_t main_base, const std::optional<std::string>& scene, bool event, bool menu, std::size_t players,
           std::uint64_t now_ms);

// The game's Life step (any thread), after Difficulty's: what the game takes of `sum` on Life component `life`.
// `attacker()` reads the hit record's attacker actor (CoopHitReplay::ResolveLifeAttacker); only called while armed.
std::int32_t LifeStep(std::uint64_t life, std::int32_t sum, const std::function<std::uint64_t()>& attacker);

}  // namespace CoopRogueEffectsGame
