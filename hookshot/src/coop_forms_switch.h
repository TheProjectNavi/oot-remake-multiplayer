// SPDX-License-Identifier: GPL-3.0-or-later
//
// The enemy forms' switch in the Mods tab (forms-default-off-0140, owner 2026-12-09: "enemy transformations off by
// default, turned on in the mods tab"; docs/enemy-forms.md, docs/mods.md). The game writes a control mod
// mods/oot-remake-enemy-forms/mod.json, as the randomizer's (coop_rando.h): its row in the Mods tab is its switch
// "Enemy forms" (default off; Left / Right flip it) and A opens its page (design-form-kill-gate-on-0143 phase 1, owner
// 12-13 Q3 yes: the randomizer's row rule), which holds that toggle and "Unlock forms" (By kills / All open: the kill
// count gate, CoopEnemyForms::SetAllOpen). Both settings are shared, so in co-op
// the host's value is everyone's (locked on a guest's page); it needs no restart: each change reaches
// CoopEnemyForms::SetTabSwitch at once (lichii/hook/coop_enemy_forms.h SwitchOn), and a form that is on when it goes off
// goes back to Link (Leave::switch_off). Written only by a module built with the forms (CoopEnemyForms::kBuilt).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace CoopMods {
class Loader;
}

namespace CoopFormsSwitch {

inline constexpr const char* kId = "oot-remake-enemy-forms";  // the folder's name and the mod's id
inline constexpr const char* kKey = "on";
// design-form-buttons-0143: the player's own "Forms button" (a choice, never shared: each player's, never sent,
// coop_mods.h; not locked on a guest's page): "stick_l" (default) or "stick_r", CoopEnemyForms::OpenerOf.
inline constexpr const char* kButtonKey = "button";
inline constexpr const char* kUnlockKey = "unlock";  // "kills" (the kill count gate) or "all" (every form open)

// The control mod's mod.json (English only: the tab shows it as written).
inline std::string ManifestText() {
    return R"json({
  "id": "oot-remake-enemy-forms",
  "name": "Enemy forms",
  "version": "1",
  "author": "the co-op mod",
  "description": "Experimental. Play as the enemies you beat: hold the forms button (Forms button below: the left stick in by default, keyboard Ctrl) to pick one. Off by default. In co-op the host's switch is everyone's.",
  "coop": "everyone",
  "settings": [
    {"key": "on", "name": "Enemy forms", "type": "toggle", "shared": true,
     "help": "Experimental. On: hold the forms button to turn into an enemy you have beaten. In co-op the host's switch is everyone's."},
    {"key": "button", "name": "Forms button", "type": "choice",
     "choices": [{"value": "stick_l", "name": "Left stick (hold)"}, {"value": "stick_r", "name": "Right stick (hold)"}],
     "default": "stick_l",
     "help": "Hold it half a second to pick a form. Keyboard: the key of that stick press (Longshot's defaults: Ctrl / C). With Longshot's Sprint row on, the pad's left stick press is Sprint: pick Right stick."},
    {"key": "unlock", "name": "Unlock forms", "type": "choice", "shared": true, "default": "kills",
     "choices": [{"value": "kills", "name": "By kills"}, {"value": "all", "name": "All open"}],
     "help": "By kills: a form opens when you have beaten that enemy enough times. The form list shows your count. All open: every form from the start. Your counts are the save's own and do not change with this. In co-op the host's choice is everyone's."}
  ]
}
)json";
}

// Whether a setting's value turns the forms on ("1": the toggle's on).
inline bool On(const std::string& value) {
    return value == "1";
}

// Whether an "unlock" value opens every form ("all"); "kills" (or anything else) is the kill count gate.
inline bool AllOpen(const std::string& value) {
    return value == "all";
}

// design-form-kill-gate-on-0143 phase 3 (owner 12-13 Q1 yes): "By kills" is the default, but a player who already had
// Enemy forms on (0.14.0 to 0.14.2: every form open) keeps "All open": true when the player's own saved values have no
// "unlock" yet and "on" is "1". Start then saves "all" once (from then on "unlock" is saved and this is false). The
// host's values never count here (Loader::Saved is the player's own).
inline bool KeepAllOpen(const std::optional<std::string>& saved_unlock, const std::optional<std::string>& saved_on) {
    return !saved_unlock && saved_on && On(*saved_on);
}

// The module's start, right after Loader::Start: writes the control mod's mod.json when its text differs (then
// Refresh), pins its row on (its own setting is the switch, as the randomizer's: row 470), and hands the value to
// CoopEnemyForms::SetTabSwitch (and the Forms button to CoopEnemyForms::SetOpener, one log line) now and at each change
// (Loader::OnSetting: the player's Set, the host's value coming or going), and the "unlock" value the same way to
// CoopEnemyForms::SetAllOpen. "on" and "unlock" are KeepOwn (a host's value is never saved as this player's own).
// `log`: one line for the game's log.
void Start(CoopMods::Loader& loader, const std::function<void(const std::string&)>& log);

// design-form-buttons-0143 phase 4: the Forms button row's help names the real controls (patch 0093 / v4 0054's
// hos_coop_binding, hos_coop_binding.h). What the help needs of them:
struct Binds {
    bool sprint_on = false;
    int sprint_auto = 0;             // HOS_COOP_BIND_SPRINT_AUTO
    int sprint_pad[2] = {-1, -1};    // Sprint's gamepad inputs (HOS_PAD_* positions, -1 none)
    int ls_pad[2] = {-1, -1};        // the left stick press's (the Switch's LS)
    int rs_pad[2] = {-1, -1};
    int ls_key[2] = {0, 0};          // its keys (Windows virtual-key codes, 0 none)
    int rs_key[2] = {0, 0};
    int b_key[2] = {0, 0};
};
using BindingFn = int (*)(int set, int button, int slot);
// The controls through `binding`; nullopt without it (an older game: the fixed help).
std::optional<Binds> ReadBinds(BindingFn binding);
// A key / a gamepad input as the player reads it ("Ctrl", "C", "Right mouse button"; "right stick press").
std::string KeyText(int vk);
std::string PadText(int position);
// The row's help: empty without the controls (the manifest's fixed help stays, in the player's language); else what
// opens the strip on each choice, Sprint's hold on the left stick press when it has it, and a warning when Sprint's
// layout moved B's key onto `talk_key` (push to talk, a virtual-key code; 0 none). English (the controls' names are).
std::string ButtonHelp(const std::optional<Binds>& binds, std::uint32_t talk_key);
// Voice's push-to-talk key now (0: voice off), set once by the module (coop_hookshot.cpp); none: no warning.
using TalkKeyFn = std::uint32_t (*)();
void SetTalkKey(TalkKeyFn fn);
// ButtonHelp with the game's hos_coop_binding (CoopHostSym::Find) and SetTalkKey's key, now.
std::string ButtonHelpNow();

}  // namespace CoopFormsSwitch
