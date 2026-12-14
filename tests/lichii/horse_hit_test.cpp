// SPDX-License-Identifier: GPL-3.0-or-later
// anim-sync-all P3 (lichii/hook/coop_horse_hit.h): which hits on another player's horse copy go out, and what the
// horse's player replays.

#include <doctest/doctest.h>

#include <cstring>
#include <limits>

#include "coop_horse_hit.h"

using namespace CoopHorseHit;
namespace proto = coop::protocol;

namespace {
Caught HitOn(std::uint8_t owner) {
    Caught c;
    c.owner = owner;
    c.ours = true;
    c.amount = 4;
    for (std::size_t i = 0; i < c.record.size(); ++i) c.record[i] = 0x100u + static_cast<std::uint32_t>(i);
    const float at[3] = {1.0f, 2.0f, 3.0f};
    const float from[3] = {0.5f, 2.0f, 2.5f};
    std::memcpy(&c.record[kWordPlace], at, sizeof at);
    std::memcpy(&c.record[kWordFrom], from, sizeof from);
    return c;
}
}  // namespace

TEST_CASE("horse hit: our hit on a free horse goes to her player, record as DAMAGE's tail") {
    const auto [why, m] = Make(HitOn(2), 1, proto::kRideFree, false, 7);
    REQUIRE(why == Why::sent);
    REQUIRE(m);
    CHECK(m->owner == 2);
    CHECK(m->player_number == proto::kPlayerSelf);
    CHECK(m->seq == 7);
    CHECK(m->amount == 4);
    CHECK(m->record[0] == 0);
    CHECK(m->record[1] == 0);
    CHECK(m->record[kWordPresent] == 0);
    CHECK(m->record[4] == 0x104u);  // the attack kind as it was
    CHECK(m->at == proto::Vec3{1.0f, 2.0f, 3.0f});
    CHECK(m->from == proto::Vec3{0.5f, 2.0f, 2.5f});
}

TEST_CASE("horse hit: not ours, no horse out, our own copy, or a ridden horse with PvP off: nothing goes") {
    Caught enemy = HitOn(2);
    enemy.ours = false;
    CHECK(Make(enemy, 1, proto::kRideFree, true, 1).first == Why::not_ours);
    CHECK(Make(HitOn(2), 1, 0, true, 1).first == Why::not_out);
    CHECK(Make(HitOn(1), 1, proto::kRideFree, true, 1).first == Why::no_player);
    CHECK(Make(HitOn(2), 0, proto::kRideFree, true, 1).first == Why::no_player);
    // Q1: a ridden horse can throw her rider: only with PvP on.
    CHECK(Make(HitOn(2), 1, proto::kRideRiding, false, 1).first == Why::ridden_pvp);
    CHECK(Make(HitOn(2), 1, proto::kRideRiding, true, 1).first == Why::sent);
    Caught nan = HitOn(2);
    const float bad = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(&nan.record[kWordPlace], &bad, sizeof bad);
    CHECK(Make(nan, 1, proto::kRideFree, true, 1).first == Why::no_place);
}

TEST_CASE("horse hit: one message per attack, a new swing or a counted touch goes again") {
    OncePerAttack once;
    CHECK(once.First(2, 0x2b3, 4));
    CHECK_FALSE(once.First(2, 0x2b3, 0));  // the same swing touching again, counted nothing
    CHECK(once.First(2, 0x2b3, 4));        // counted: the game's own count
    CHECK(once.First(2, 0x2b5, 0));        // a new attack
    CHECK(once.First(3, 0x2b5, 0));        // another horse
}

TEST_CASE("horse hit: the owner replays a hit for her own horse only, while one is out") {
    proto::HorseHit m;
    m.player_number = 1;
    m.owner = 2;
    m.amount = 4;
    m.at = {1, 2, 3};
    m.from = {0, 2, 2};
    m.record[kWordStrength] = 0x0302;
    const auto r = Accept(m, 2, 0xabc);
    REQUIRE(r);
    CHECK(r->horse == 0xabc);
    CHECK(r->hitter == 1);
    CHECK(r->amount == 4);
    CHECK(r->strength == 0x0302u);
    CHECK(r->at == std::array<float, 3>{1, 2, 3});
    CHECK_FALSE(Accept(m, 2, 0));  // no horse of ours out: a late hit is dropped
    CHECK_FALSE(Accept(m, 3, 0xabc));  // another player's horse
    proto::HorseHit own = m;
    own.player_number = 2;
    CHECK_FALSE(Accept(own, 2, 0xabc));
}

TEST_CASE("horse hit: the horse copies' Lives are held alive and their hits noted, a table of their own") {
    TheLives().Publish({0x1000});
    CHECK(TheLives().Holds(0x1000));
    CHECK_FALSE(CoopPvpNative::TheCopyLives().Holds(0x1000));
    // A hit takes at most the life less one; a step with no hit gives the full life back.
    CHECK(TheLives().Step(0x1000, 20, 0) == 0);
    CHECK(TheLives().Step(0x1000, 20, 50) == 19);
    CHECK(TheLives().Step(0x1000, 1, 0) == -19);
    TheLives().Reset();
    CHECK_FALSE(TheLives().Holds(0x1000));
    CHECK(OnByEnv(nullptr));
    CHECK_FALSE(OnByEnv("0"));
}
