// SPDX-License-Identifier: GPL-3.0-or-later
//
// The enemy forms' switch in the Mods tab (coop_forms_switch.h).

#include "coop_forms_switch.h"

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

#include "coop_enemy_forms.h"
#include "coop_host_sym.h"
#include "coop_mod_library.h"
#include "coop_mods.h"
#include "hos_coop_binding.h"

namespace CoopFormsSwitch {

void Start(CoopMods::Loader& loader, const std::function<void(const std::string&)>& log) {
    const auto say = [&log](const std::string& line) {
        if (log) log("enemy forms: " + line);
    };
    const std::filesystem::path folder = loader.Root() / kId;
    const std::filesystem::path file = folder / CoopMods::kManifestFile;
    const std::string text = ManifestText();
    std::string have;
    if (std::ifstream in(file, std::ios::binary); in) {
        have.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (have != text) {
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) {
            say("could not write " + CoopMods::ToUtf8(file) + ": no Enemy forms row in the Mods tab, forms stay off");
            return;
        }
        loader.Refresh();
    }
    // The host's value counts only while in his game: never saved as this player's own (off unless the player opts in).
    loader.KeepOwn(kId, kKey);
    loader.KeepOwn(kId, kUnlockKey);
    if (loader.PinOn(kId)) {
        say("its row in the Mods tab was off: switched on (its own Enemy forms setting is the switch)");
    }
    const bool on = On(loader.Value(kId, kKey));
    CoopEnemyForms::SetTabSwitch(on);
    say(std::string("Mods > Enemy forms is ") + (on ? "on" : "off") + " at the start");
    // design-form-buttons-0143: the player's own forms button (not shared: the host's never replaces it).
    const CoopEnemyForms::Opener opener = CoopEnemyForms::OpenerOf(loader.Value(kId, kButtonKey));
    CoopEnemyForms::SetOpener(opener);
    say("forms button: " + std::string(CoopEnemyForms::OpenerName(opener)));
    // (phase 4: the controls the row's help names, once: "an older game" when the exe has no hos_coop_binding)
    if (const std::string help = ButtonHelpNow(); !help.empty()) {
        say("Forms button help: " + help);
    } else {
        say("Forms button help: the fixed text (this game has no hos_coop_binding: patch 0093 / v4 0054)");
    }
    if (KeepAllOpen(loader.Saved(kId, kUnlockKey), loader.Saved(kId, kKey))) {
        // (phase 3: By kills is the default now; a player who had the forms on keeps what they had: written once)
        std::string problem;
        if (loader.Set(kId, kUnlockKey, "all", &problem)) {
            say("Unlock forms: you had Enemy forms on, so it stays All open (saved once; By kills is the new default)");
        } else {
            say("Unlock forms: could not keep All open for a player who had Enemy forms on: " + problem);
        }
    }
    const bool all = AllOpen(loader.Value(kId, kUnlockKey));
    CoopEnemyForms::SetAllOpen(all);
    say(std::string("Mods > Enemy forms > Unlock forms is ") + (all ? "all" : "kills") + " at the start");
    loader.OnSetting([log](const std::string& id, const std::string& key, const std::string& value) {
        if (id != kId) return;
        if (key == kButtonKey) {
            const CoopEnemyForms::Opener o = CoopEnemyForms::OpenerOf(value);
            CoopEnemyForms::SetOpener(o);
            if (log) log("enemy forms: forms button: " + std::string(CoopEnemyForms::OpenerName(o)));
        } else if (key == kKey) {
            CoopEnemyForms::SetTabSwitch(On(value));
            if (log) log(std::string("enemy forms: Mods > Enemy forms is ") + (On(value) ? "on" : "off") + " now");
        } else if (key == kUnlockKey) {
            CoopEnemyForms::SetAllOpen(AllOpen(value));
            if (log) {
                log(std::string("enemy forms: Mods > Enemy forms > Unlock forms is ") + (AllOpen(value) ? "all" : "kills") +
                    " now");
            }
        }
    });
}

std::optional<Binds> ReadBinds(BindingFn binding) {
    if (binding == nullptr) return std::nullopt;
    Binds b;
    b.sprint_on = binding(HOS_COOP_BIND_SPRINT_ON, 0, 0) != 0;
    b.sprint_auto = binding(HOS_COOP_BIND_SPRINT_AUTO, 0, 0);
    for (int slot = 0; slot < 2; ++slot) {
        b.sprint_pad[slot] = binding(HOS_COOP_BIND_PAD, HOS_COOP_BIND_SPRINT, slot);
        b.ls_pad[slot] = binding(HOS_COOP_BIND_PAD, HOS_COOP_BIND_SW_LS, slot);
        b.rs_pad[slot] = binding(HOS_COOP_BIND_PAD, HOS_COOP_BIND_SW_RS, slot);
        b.ls_key[slot] = binding(HOS_COOP_BIND_KEY, HOS_COOP_BIND_SW_LS, slot);
        b.rs_key[slot] = binding(HOS_COOP_BIND_KEY, HOS_COOP_BIND_SW_RS, slot);
        b.b_key[slot] = binding(HOS_COOP_BIND_KEY, HOS_COOP_BIND_SW_B, slot);
    }
    return b;
}

std::string KeyText(int vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
    if (vk >= 0x70 && vk <= 0x87) return "F" + std::to_string(vk - 0x6F);
    if (vk >= 0x60 && vk <= 0x69) return "Num " + std::to_string(vk - 0x60);
    switch (vk) {
    case 0x01: return "Left mouse button";
    case 0x02: return "Right mouse button";
    case 0x04: return "Middle mouse button";
    case 0x05: return "Mouse button 4";
    case 0x06: return "Mouse button 5";
    case 0x08: return "Backspace";
    case 0x09: return "Tab";
    case 0x0D: return "Enter";
    case 0x10: return "Shift";
    case 0x11: return "Ctrl";
    case 0x12: return "Alt";
    case 0x14: return "Caps Lock";
    case 0x1B: return "Esc";
    case 0x20: return "Space";
    case 0x21: return "Page Up";
    case 0x22: return "Page Down";
    case 0x23: return "End";
    case 0x24: return "Home";
    case 0x25: return "Left";
    case 0x26: return "Up";
    case 0x27: return "Right";
    case 0x28: return "Down";
    case 0x2D: return "Insert";
    case 0x2E: return "Delete";
    case 0xA0: return "Left Shift";
    case 0xA1: return "Right Shift";
    case 0xA2: return "Left Ctrl";
    case 0xA3: return "Right Ctrl";
    case 0xA4: return "Left Alt";
    case 0xA5: return "Right Alt";
    case 0xBA: return ";";
    case 0xBB: return "=";
    case 0xBC: return ",";
    case 0xBD: return "-";
    case 0xBE: return ".";
    case 0xBF: return "/";
    case 0xC0: return "`";
    case 0xDB: return "[";
    case 0xDC: return "\\";
    case 0xDD: return "]";
    case 0xDE: return "'";
    default: break;
    }
    char hex[16];
    std::snprintf(hex, sizeof hex, "key 0x%02X", static_cast<unsigned>(vk) & 0xFFu);
    return hex;
}

std::string PadText(int position) {
    // (HOS_PAD_* positions: the bottom face button first, A on an Xbox pad, cross on a DualSense)
    static const char* const kNames[] = {"bottom face button", "right face button", "left face button", "top face button",
                                         "Back", "Guide", "Start", "left stick press", "right stick press",
                                         "left bumper", "right bumper", "D-pad Up", "D-pad Down", "D-pad Left",
                                         "D-pad Right", "left trigger", "right trigger", "right paddle 1",
                                         "left paddle 1", "right paddle 2", "left paddle 2"};
    if (position < 0 || position >= static_cast<int>(sizeof kNames / sizeof kNames[0])) return {};
    return kNames[position];
}

namespace {
// "Ctrl", "Ctrl or Q", "no key" (slot 0 first).
std::string Keys(const int (&k)[2]) {
    std::vector<std::string> names;
    for (const int vk : k) {
        if (vk > 0) names.push_back(KeyText(vk));
    }
    if (names.empty()) return "no key";
    return names.size() == 1 ? names[0] : names[0] + " or " + names[1];
}
std::string Pads(const int (&p)[2]) {
    std::vector<std::string> names;
    for (const int pos : p) {
        if (const std::string n = PadText(pos); !n.empty()) names.push_back(n);
    }
    if (names.empty()) return "nothing";
    return names.size() == 1 ? names[0] : names[0] + " or " + names[1];
}
bool Holds(const int (&p)[2], int position) {
    return p[0] == position || p[1] == position;
}
}  // namespace

std::string ButtonHelp(const std::optional<Binds>& binds, std::uint32_t talk_key) {
    if (!binds) return {};
    const Binds& b = *binds;
    std::string out = "Hold it half a second to pick a form.";
    // (Sprint's row on: Sprint takes the pad's left stick press, design 2 row 3; the stick's own control then has none)
    const bool sprint_ls = b.sprint_on && Holds(b.sprint_pad, HOS_COOP_BIND_PAD_LSTICK);
    if (sprint_ls) out += " Longshot's Sprint has the pad's left stick press: pick Right stick.";
    out += " Keys: left stick " + Keys(b.ls_key) + ", right stick " + Keys(b.rs_key) + ".";
    // (the pad only when it is not the sticks' own presses: a player who moved them, or Sprint's moved one)
    const bool ls_own = b.ls_pad[0] == HOS_COOP_BIND_PAD_LSTICK && b.ls_pad[1] < 0;
    const bool rs_own = b.rs_pad[0] == HOS_COOP_BIND_PAD_RSTICK && b.rs_pad[1] < 0;
    if (!ls_own && !(sprint_ls && b.ls_pad[0] < 0 && b.ls_pad[1] < 0)) out += " Pad: left stick " + Pads(b.ls_pad) + ".";
    if (!rs_own) out += " Pad: right stick " + Pads(b.rs_pad) + ".";
    // (Sprint's layout moved B from Shift to V; V is push to talk by default: one key, two things)
    if ((b.sprint_auto & HOS_COOP_BIND_AUTO_B) != 0 && talk_key != 0 &&
        (b.b_key[0] == static_cast<int>(talk_key) || b.b_key[1] == static_cast<int>(talk_key))) {
        out += " Warning: Sprint moved B to " + KeyText(static_cast<int>(talk_key)) +
               ", the push-to-talk key: change one in Longshot's Controls.";
    }
    return out;
}

namespace {
std::atomic<TalkKeyFn> g_talk_key{nullptr};
}  // namespace

void SetTalkKey(TalkKeyFn fn) {
    g_talk_key.store(fn, std::memory_order_release);
}

std::string ButtonHelpNow() {
    const auto binding = reinterpret_cast<BindingFn>(CoopHostSym::Find("hos_coop_binding"));
    if (binding == nullptr) return {};
    const TalkKeyFn talk = g_talk_key.load(std::memory_order_acquire);
    return ButtonHelp(ReadBinds(binding), talk != nullptr ? talk() : 0u);
}

}  // namespace CoopFormsSwitch
