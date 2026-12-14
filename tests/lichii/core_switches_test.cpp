// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include "coop_core_switches.h"

// defaults-sweep-0121: PUPPET, OBJECTS and SPAWN are on by default; only "0" or "off" turns one off.
TEST_CASE("core switches: on unless 0 or off") {
    using CoopCoreSwitches::OnUnlessOff;
    CHECK(OnUnlessOff(nullptr));   // unset: on (a game started without the kit's coop-options.ini)
    CHECK(OnUnlessOff(""));        // an empty value: the default
    CHECK(OnUnlessOff("1"));
    CHECK(OnUnlessOff("on"));
    CHECK_FALSE(OnUnlessOff("0"));
    CHECK_FALSE(OnUnlessOff("off"));
    CHECK_FALSE(OnUnlessOff("OFF"));
    static_assert(CoopCoreSwitches::OnUnlessOff(nullptr) && !CoopCoreSwitches::OnUnlessOff("0"));
}
