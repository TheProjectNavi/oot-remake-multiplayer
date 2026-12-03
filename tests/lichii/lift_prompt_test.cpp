// SPDX-License-Identifier: GPL-3.0-or-later
// Row 312 (patch 0062): the lift's mode word and the guard's rule (lichii/hook/coop_lift_prompt.h). The guard's C
// itself runs frame by frame in tools/hookshot/tests/test_lift_prompt.py with the same frames.
#include <doctest/doctest.h>

#include <cstdint>

#include "coop_lift_prompt.h"

using CoopLiftPrompt::Mode;

TEST_CASE("lift prompt: the mode of the lift") {
    CHECK(CoopLiftPrompt::ModeOf(false) == Mode::none);
    CHECK(CoopLiftPrompt::ModeOf(true) == Mode::carried);
    static_assert(static_cast<std::uint32_t>(Mode::none) == 0 && static_cast<std::uint32_t>(Mode::carried) == 1);
}

TEST_CASE("lift prompt: the word Hookshot reads") {
    const std::uint32_t* word = CoopLiftPrompt::Word();
    REQUIRE(word != nullptr);
    CoopLiftPrompt::Set(Mode::carried);
    CHECK(*word == 1);
    CHECK(CoopLiftPrompt::Get() == Mode::carried);
    CoopLiftPrompt::Set(Mode::none);
    CHECK(*word == 0);
    CHECK(CoopLiftPrompt::Word() == word);  // one word for the module's life
}

TEST_CASE("lift prompt: a carried Link goes to the clear, anything else is the game's") {
    // the same frames as test_lift_prompt.py's harness
    CHECK(CoopLiftPrompt::Guard(Mode::none, 0x18).action == 0x18);
    CHECK_FALSE(CoopLiftPrompt::Guard(Mode::none, 0x18).no_flags);
    CHECK(CoopLiftPrompt::Guard(Mode::none, 0).action == 0);
    const auto carried = CoopLiftPrompt::Guard(Mode::carried, 0x18);
    CHECK(carried.action == 0);
    CHECK(carried.no_flags);
    CHECK(CoopLiftPrompt::Guard(Mode::carried, 0).action == 0);
    CHECK(CoopLiftPrompt::Guard(static_cast<Mode>(2), 7).action == 7);  // an unknown word: the game's
}
