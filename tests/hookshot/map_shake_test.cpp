// SPDX-License-Identifier: GPL-3.0-or-later
// Row 521 phase 1 (hookshot/src/coop_map_shake.h): the HUD minimap shake detector. A value that comes back within 30
// frames is a shake; a steady walk or one change is not; said at most once per 10 s.
#include <doctest/doctest.h>

#include "coop_map_shake.h"

#include <cstdint>
#include <string>

using CoopMapShake::Detector;
using CoopMapShake::MakeSample;

TEST_CASE("map shake: the HUD words read (design-fix-521 1b/1d)") {
    CHECK(CoopMapShake::kHudMapIndex == 0x137c);
    CHECK(CoopMapShake::kHudVariant == 0x1384);
    CHECK(CoopMapShake::kHudName == 0x1420);
    CHECK(CoopMapShake::kHudFloor == 0x1368);
    CHECK(CoopMapShake::kWindow == 30);
}

TEST_CASE("map shake: a floor that flips back and forth is a shake (1d: the other player's room)") {
    Detector d;
    const auto f1 = MakeSample("BottomOfTheWell", 7, 0, -1);
    const auto f2 = MakeSample("BottomOfTheWell", 7, 0, 0);
    std::uint64_t t = 1000;
    CHECK_FALSE(d.Push(f1, t++));
    CHECK_FALSE(d.Push(f1, t++));
    CHECK_FALSE(d.Push(f2, t++));  // one change: not yet
    const auto s = d.Push(f1, t++);  // back: A -> B -> A
    REQUIRE(s);
    CHECK(s->a == f1);
    CHECK(s->b == f2);
    CHECK(s->a.Name() == "BottomOfTheWell");
    CHECK(s->a.floor == -1);
    CHECK(s->b.floor == 0);
    CHECK(s->flips == 2);
    // More flips within 10 s: not said again.
    for (int i = 0; i < 20; ++i) CHECK_FALSE(d.Push(i % 2 ? f1 : f2, t++));
    // After 10 s: said again, with the flips of the window.
    t += CoopMapShake::kSayEveryMs;
    CHECK_FALSE(d.Push(f1, t));  // f1 already last pushed? (i=19: f1) -> no change
    const auto again = d.Push(f2, t + 1);
    REQUIRE(again);
    CHECK(again->flips >= 20);
}

TEST_CASE("map shake: a name that flips is a shake (1c: the Location manager)") {
    Detector d;
    const auto a = MakeSample("HyruleField_Child", 1, 0, 0);
    const auto b = MakeSample("LonLonRanch_Child", 2, 0, 0);
    CHECK_FALSE(d.Push(a, 0));
    CHECK_FALSE(d.Push(b, 1));
    REQUIRE(d.Push(a, 2));
}

TEST_CASE("map shake: a steady walk, one change or a return after the window is not a shake") {
    Detector d;
    std::uint64_t t = 0;
    for (int floor = 0; floor < 5; ++floor) {
        for (int i = 0; i < 3; ++i) CHECK_FALSE(d.Push(MakeSample("ForestTemple", 3, 0, floor), t++));
    }
    Detector e;
    const auto a = MakeSample("ForestTemple", 3, 0, 0);
    const auto b = MakeSample("ForestTemple", 3, 0, 1);
    CHECK_FALSE(e.Push(a, 0));
    for (int i = 0; i < 40; ++i) CHECK_FALSE(e.Push(b, 1 + i));  // a's frame leaves the 30-frame window
    CHECK_FALSE(e.Push(a, 100));                                 // back, but too late: a walk back, not a shake
}

TEST_CASE("map shake: Reset (a new HUD screen) starts the window empty, a long name is cut, never overrun") {
    Detector d;
    const auto a = MakeSample("Market_Child", 4, 0, 0);
    const auto b = MakeSample("TempleOfTime_Child", 5, 0, 0);
    CHECK_FALSE(d.Push(a, 0));
    CHECK_FALSE(d.Push(b, 1));
    d.Reset();
    CHECK_FALSE(d.Push(a, 2));
    const std::string long_name(100, 'x');
    const auto s = MakeSample(long_name, 0, 0, 0);
    CHECK(s.Name().size() == CoopMapShake::kNameMax);
}
