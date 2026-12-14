// SPDX-License-Identifier: GPL-3.0-or-later
// design-menu-ux 3.4.1: a menu row's colour, one small number every renderer reads the same way (the native - menu
// page's list, later the v4 window's `page` row field `tint`). 0: the game's own colour; 1..16: a player's colour
// (their number: CoopPuppet::NameColor, as the chat banner and the name tags colour them); kDim: the game's colour
// faded (a notice, the time beside a name); kGold: the help's gold (the chat's "New" row).
// Logic only: tests/hookshot/chat_history_test.cpp.
#pragma once

#include <cstdint>

namespace CoopMenuTint {

inline constexpr std::uint8_t kNone = 0;
inline constexpr std::uint8_t kPlayerFirst = 1, kPlayerLast = 16;
inline constexpr std::uint8_t kDim = 17;
inline constexpr std::uint8_t kGold = 18;

inline constexpr bool IsPlayer(std::uint8_t t) { return t >= kPlayerFirst && t <= kPlayerLast; }
// A player's number as a tint (a number past 16 has no tint: the game's colour).
inline constexpr std::uint8_t Player(int number) {
    return number >= kPlayerFirst && number <= kPlayerLast ? static_cast<std::uint8_t>(number) : kNone;
}

// kGold's colour: the game look's highlight (coop_draw.h kHighlight 255,206,82, the co-op window's room notices).
inline constexpr std::uint32_t kGoldRgb = 0xFFCE52;
// kDim: the game's own colour at this alpha (coop_party_hud.h kDimAlpha, a player not connected).
inline constexpr float kDimAlpha = 150.0f / 255.0f;

}  // namespace CoopMenuTint
