// SPDX-License-Identifier: GPL-3.0-or-later
//
// Enemy forms (row 342, docs/enemy-forms.md), the game's side. The rules are in coop_enemy_forms.h; this file hands
// them the game, solo as in a session (nothing here needs Host or Join):
// - the pad hook (the game's input thread) watches D-pad Down (DownButton) and, while a form is on, keeps the pad from
//   Link (only the pause buttons and the camera stick reach the game) and gives the stick, B/Y, A and R to the driver;
// - the module frame (present thread) runs the Session: the form copy is asked from the copy director
//   (CoopSpawn::Director::SetForms, the game's own create of the chosen kind's CoopForm_<Enemy> at Link's place) and
//   dropped (the director's delete) when the player is back to Link;
// - the caller (calc thread, CoopCallerOrders::kEnemyForms) finds our Link, reads his life and do action, hides him
//   (the actor's shown bit and his gear pieces, as coop_char_colours.h), puts him on the form's place each frame with
//   the game's physics-aware setter (CoopPuppet::addr::kSetMatrix), sets the form's fight brain verb (kDrivenBrainVerb:
//   its own fight AI asks, so it names a node), and asks the driver's moves through the game's request action verb
//   (CoopBossNative::addr::kRequestActionVerb) with that node;
// - the action verb wrap (hookshot, any game thread) learns the form's own AI node and, once the form is driven,
//   answers its own AI's other asks as taken (the world's falls, landings, hit reactions and death still run).
// Any part missing (no form actor in the pack, the create refused, no node, no camera, the cave off) leaves plain Link.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "coop_boss_native.h"
#include "coop_enemy_forms.h"

namespace CoopEnemyFormsGame {

// The brain verb the form is held in: LandBattle, the game's BrainVerb enum number 12 (CoopEnemyForms::kFightBrainVerb;
// its romfs SchedulerParam names it by murmur3, enemy_forms.py FIGHT_BRAIN_VERB 860217336, which the BSA never holds:
// forcing that number crashed every form, rc17f/rc17j). Its fight AI (Enemy_<X>_LandBattle) asks moves through
// ExecuteBSAInvokeActionVerbWithArgs, so it names the node our moves are asked with; each of its own asks is answered
// as taken and never runs. The pack makes a kind only when the enemy's own brain root has this case
// (enemy_forms.check_form). (Not EventAIAndHidden: its only AI, AI.Global EnemyCommon.Brain.EventAIAndHidden.module,
// asks no move at all, 0.13.0 rc2.) Set again every kBrainReaskMs until a node is known.
inline constexpr std::int32_t kDrivenBrainVerb = CoopEnemyForms::kFightBrainVerb;
inline constexpr std::uint64_t kBrainReaskMs = 1000;

// The pad's buttons as the hook gets them (hookshot/src/coop_pause_tab.h kPad*, coop_dbno.h pad::).
namespace pad {
inline constexpr std::uint64_t a = 1ull << 0;
inline constexpr std::uint64_t b = 1ull << 1;
inline constexpr std::uint64_t y = 1ull << 3;      // the sword (coop_dbno.h pad::revive's note)
inline constexpr std::uint64_t r = 1ull << 7;      // (hookshot/src/coop_pause_tab.h kPadR)
inline constexpr std::uint64_t plus = 1ull << 10;
inline constexpr std::uint64_t minus = 1ull << 11;
inline constexpr std::uint64_t down = 1ull << 15;  // D-pad Down
inline constexpr std::uint64_t stick_l_dirs = 0xFull << 16;
inline constexpr std::uint64_t stick_r_dirs = 0xFull << 20;
inline constexpr float kStickMax = 32767.0f;       // (the play-test bridge's MoveHold::Apply scale)
}  // namespace pad

// LICHII_COOP_ENEMY_FORMS as the forms read it (on unless "0"; read once). Always false while CoopEnemyForms::kBuilt
// is false (forms-off-0131: out of 0.13.0).
bool SwitchOn() noexcept;
// LICHII_COOP_FORMS_ALL as the kill gate reads it (CoopEnemyFormsUnlock::AllSwitchOn: off unless "1"/"on"; read once).
// Always false while CoopEnemyForms::kBuilt is false.
bool AllUnlocked() noexcept;

// The swap strip (coop_enemy_forms_ui.h) on the game's banner. StripCanShow (present thread, every frame): the
// game's banner works (CoopNativeUi up); while it does not, hold D-pad Down toggles the chosen kind as in P1 and no
// strip opens (never a strip nobody sees). StripLine: the open strip's banner line (none: closed), each slot's word
// through `word` (the module's i18n, CoopI18n::Tr: a word with a row in the menu's language shows translated, English
// otherwise; nullptr: English). A kind's slot shows the game's own name of it in `game_code` (the game's language,
// CoopI18n::GameLanguage; coop_enemy_forms_ui.h GameName, from the pack's coop_form_names.txt) when the pack has
// one, its word otherwise; `fits` (nullptr: anything fits) leaves neighbours out of a line too wide for the banner.
// (Named pointer types: MSVC 19.44 cannot parse an inline function-pointer parameter with a default followed by a
// `= {}` parameter; it reads the declaration as a variable and fails with C2065 'word' / C2275.)
using StripWordFn = std::string (*)(std::string_view);
using StripFitsFn = bool (*)(std::string_view);
void StripCanShow(bool can) noexcept;
std::optional<std::string> StripLine(StripWordFn word = nullptr, std::string_view game_code = {},
                                     StripFitsFn fits = nullptr) noexcept;

// The pad hook (the game's input thread), after down but not out: what the game gets.
std::uint64_t OnPad(std::uint64_t buttons, std::int32_t stick[4], std::uint64_t now_ms) noexcept;

// The kind the next form is made as (coop_enemy_forms_kinds.h kKinds; any thread, e.g. the swap strip's pick): its
// form actor's name. False: not a kind (nothing changes). A form already on stays what it is until it ends; a kind
// the installed pack has no actor for is refused at the next start (NoStart::not_in_pack), as the default is.
bool ChooseKind(std::string_view actor) noexcept;
// The chosen kind's form actor (row 0, the Stalchild, until ChooseKind picks another).
std::string_view ChosenKind() noexcept;

// The module frame (present thread), every frame, co-op on or off. main_base 0: no game.
// `adult`: the player reading's age (none: not read); its life comes from CoopObjects::OurLinkLife (a session's walk).
void Frame(std::uint64_t main_base, const std::optional<std::string>& scene, bool event, bool menu,
           std::optional<bool> adult, std::uint64_t now_ms);

// The action verb wrap (any game thread): true when the request was the form's own AI's and is answered `*answer`
// without the game (the form is driven by the pad).
bool IsForm(std::uint64_t bsa) noexcept;
// `brain`: the BSA's brain verb at the ask (kBsaBrainVerb; none: not read): its node is learnt only from an ask in
// kDrivenBrainVerb (CoopEnemyForms::LearnsNodeIn: Wolfos' own first verb SpringOutAppear asks Appear 95, rc17j).
bool OnRequest(std::uint64_t bsa, const CoopBossNative::Request& request, bool own, std::uint64_t* answer,
               std::optional<std::int32_t> brain);
// The brain verb wrap (any game thread): true when the change is the form's own brain's (not our caller's) and is
// refused while the form is in kDrivenBrainVerb (its brain would go to Wait or ReturnToHome: no ask of ours, no
// node). The form leaves at any event (Leave::event), so the game's event verb is not needed.
// `now`: the BSA's brain verb before the change (kBsaBrainVerb): its own changes before it is in kDrivenBrainVerb
// always run (CoopEnemyForms::RefuseOwnBrainVerb, rc17f/rc17j).
bool OnBrainVerb(std::uint64_t bsa, bool own, std::int32_t now) noexcept;

}  // namespace CoopEnemyFormsGame
