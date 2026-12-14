// SPDX-License-Identifier: GPL-3.0-or-later
// The game's own settings, read from the GAME (design-longshot4-install appendix A3 (4), patches-v4 0028). On Longshot 4
// nobody but the game reads or writes settings.toml (v4 docs/dev/reference/profiles.md: "the host and the renderer read
// the settings from the game, never from the file"): the bridge hands the game's game_setting_line (game/game.h,
// longshot-game options.rs, the run's --set layer over the file) through HosCoopApi.host_sym. A v3 game (0.13.6) has
// none: Fn() is nullptr there and the caller keeps its v3 read of longshot_options.ini until I6 removes the v3 build.
// Keys are the game's own (v4 host-sys settings_abi.rs's table, the old ini keys: "menu_language", "game_language").
#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "coop_host_sym.h"

namespace CoopGameSetting {

using LineFn = int (*)(const char* key, char* out, std::size_t cap);

// key's line as the run has it, through fn; nothing when fn is nullptr or the game has no line for it.
inline std::optional<std::string> LineWith(LineFn fn, const char* key) {
    if (fn == nullptr || key == nullptr) return std::nullopt;
    char out[256] = {};
    if (fn(key, out, sizeof out) == 0) return std::nullopt;
    return std::string(out);
}
// The game's game_setting_line (host_sym "game_setting_line"); nullptr on a game without it (v3).
inline LineFn Fn() { return reinterpret_cast<LineFn>(CoopHostSym::Find("game_setting_line")); }
inline std::optional<std::string> Line(const char* key) { return LineWith(Fn(), key); }

}  // namespace CoopGameSetting
