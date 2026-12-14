// SPDX-License-Identifier: GPL-3.0-or-later
//
// The three core co-op switches: the other players as Link (LICHII_COOP_PUPPET), shared enemies and objects
// (LICHII_COOP_OBJECTS) and shared spawns (LICHII_COOP_SPAWN). On by default (OWNER 2026-11-29: "everything that
// works on as default", defaults-sweep-0121): before, each was on only when the kit's coop-options.ini set it to 1,
// so a game started without that file (a game folder copied out of its kit, a Nucleus Co-op copy without the ini)
// had none of them. "0" or "off" turns one off (coop-options.ini, the kit's launcher or the player's own variable).
// Solo and co-op idle: nothing changes against the kit, which has always started every game with these at 1.
#pragma once

#include <cstdlib>
#include <string_view>

namespace CoopCoreSwitches {

// A switch's text (empty when unset): on unless "0", "off", "OFF" or "Off". Empty is the default: on.
constexpr bool OnUnlessOff(std::string_view v) {
    return v != "0" && v != "off" && v != "OFF" && v != "Off";
}
// The same for a getenv value (nullptr when unset).
constexpr bool OnUnlessOff(const char* value) {
    return value == nullptr || OnUnlessOff(std::string_view(value));
}

inline bool EnvOnUnlessOff(const char* name) {
    return OnUnlessOff(std::getenv(name));  // NOLINT(concurrency-mt-unsafe): read once at start, as every switch
}

// The other players as Link (the emulator's code cave, coop_svc.cpp; Hookshot's puppet config).
inline bool Puppets() { return EnvOnUnlessOff("LICHII_COOP_PUPPET"); }
// Shared enemies, townspeople, pots, crates and rocks (coop_objects.cpp).
inline bool Objects() { return EnvOnUnlessOff("LICHII_COOP_OBJECTS"); }
// Objects a player makes (seeds, nuts, bombs, arrows) shown in the other games (coop_spawn.cpp).
inline bool Spawn() { return EnvOnUnlessOff("LICHII_COOP_SPAWN"); }

}  // namespace CoopCoreSwitches
