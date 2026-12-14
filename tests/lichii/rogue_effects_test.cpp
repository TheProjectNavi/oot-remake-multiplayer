// Tests for the Trial of Courage Effect Runner's pure rules (lichii/hook/coop_rogue_effects.cpp): timers, holds,
// the live cap, places, scaling, attribution by the hit record's attacker (N3 / N4) and the dev command.
#include <doctest/doctest.h>

#include <cmath>
#include <optional>

#include "coop_rogue_effects.h"

namespace re = CoopRogueEffects;

TEST_CASE("rogue effects: LiveCap is max(1, 12 / max(1, players - 1))") {
    CHECK(re::LiveCap(0) == 12);
    CHECK(re::LiveCap(1) == 12);
    CHECK(re::LiveCap(2) == 12);
    CHECK(re::LiveCap(3) == 6);
    CHECK(re::LiveCap(5) == 3);
    CHECK(re::LiveCap(13) == 1);
    CHECK(re::LiveCap(16) == 1);
}

TEST_CASE("rogue effects: the Runner fires at once, then every cooldown, holds keep the timer") {
    re::Runner r;
    CHECK_FALSE(r.On());
    CHECK_FALSE(r.Step(0, {}, 0, 12));  // nothing armed
    CHECK(r.Arm("nope", 1) == re::Runner::Armed::unknown);
    REQUIRE(r.Arm("bomb_bloom", 1) == re::Runner::Armed::ok);
    CHECK(r.On());
    auto f = r.Step(1000, {}, 0, 12);
    REQUIRE(f);
    CHECK(f->row->id == "bomb_bloom");
    CHECK(f->count == 1);
    CHECK(f->pct == 100);
    CHECK_FALSE(r.Step(5999, {}, 0, 12));  // L1: 5000 ms
    re::Hold menu;
    menu.menu = true;
    CHECK_FALSE(r.Step(6000, menu, 0, 12));  // held: no fire, the timer kept
    re::Hold down;
    down.downed = true;
    CHECK_FALSE(r.Step(6500, down, 0, 12));
    re::Hold form;
    form.in_form = true;
    CHECK_FALSE(r.Step(6500, form, 0, 12));
    CHECK(r.Step(7000, {}, 0, 12));  // free again: due at once (kept, not reset)
}

TEST_CASE("rogue effects: over the cap a fire is skipped and its timer kept ready, count cut to the room") {
    re::Runner r;
    REQUIRE(r.Arm("bomb_bloom", 5) == re::Runner::Armed::ok);  // L5: 3 bombs, 175 %
    CHECK_FALSE(r.Step(0, {}, 1, 1));                          // full
    auto f = r.Step(10, {}, 10, 12);                           // ready: room for 2
    REQUIRE(f);
    CHECK(f->count == 2);
    CHECK(f->pct == 175);
    CHECK(f->level == 5);
    CHECK_FALSE(r.Step(3009, {}, 0, 12));
    CHECK(r.Step(3010, {}, 0, 12));
}

TEST_CASE("rogue effects: a scene swap re-arms at a full cooldown, Disarm stops") {
    re::Runner r;
    REQUIRE(r.Arm("bomb_bloom", 9) == re::Runner::Armed::ok);
    CHECK(r.level() == 5);
    r.Rearm(100);
    CHECK_FALSE(r.Step(100, {}, 0, 12));
    CHECK_FALSE(r.Step(3099, {}, 0, 12));
    CHECK(r.Step(3100, {}, 0, 12));
    r.Disarm();
    CHECK_FALSE(r.On());
    CHECK_FALSE(r.Step(99999, {}, 0, 12));
}

TEST_CASE("rogue effects: places: 1.5 m in front of the nearest enemy within 12 m, else 2 m ahead of Link") {
    const re::Vec3 link{0, 0, 0};
    // no enemy near: 2 m along Link's forward (+z with no yaw)
    auto p = re::Places(link, std::nullopt, {}, 1);
    REQUIRE(p.size() == 1);
    CHECK(p[0][0] == doctest::Approx(0));
    CHECK(p[0][2] == doctest::Approx(2));
    // facing +x
    p = re::Places(link, std::atan2(1.0f, 0.0f), {}, 1);
    CHECK(p[0][0] == doctest::Approx(2));
    CHECK(p[0][2] == doctest::Approx(0).epsilon(0.001));
    // an enemy 13 m away does not count; one 10 m away does, the place 1.5 m toward Link
    const std::vector<re::Vec3> foes{{13, 0, 0}, {0, 1, 10}};
    p = re::Places(link, std::nullopt, foes, 1);
    CHECK(p[0][0] == doctest::Approx(0));
    CHECK(p[0][1] == doctest::Approx(1));
    CHECK(p[0][2] == doctest::Approx(8.5));
    const auto t = re::Targets(link, foes, 3);
    REQUIRE(t.size() == 3);
    CHECK(t[0] == 1);
    CHECK(t[2] == 1);
    CHECK(re::Targets(link, {}, 2) == std::vector<int>{-1, -1});
    // nearest first, the next actor at the next enemy
    const std::vector<re::Vec3> two{{0, 0, 6}, {0, 0, -3}};
    p = re::Places(link, std::nullopt, two, 2);
    CHECK(p[0][2] == doctest::Approx(-1.5));
    CHECK(p[1][2] == doctest::Approx(4.5));
    // an enemy on Link's own feet: behind it on Link's backward, never NaN
    p = re::Places(link, std::nullopt, {{0, 0, 0}}, 1);
    CHECK(std::isfinite(p[0][0]));
    CHECK(std::isfinite(p[0][2]));
}

TEST_CASE("rogue effects: Scaled rounds, keeps a positive sum at least 1, leaves 0 and below") {
    CHECK(re::Scaled(4, 100) == 4);
    CHECK(re::Scaled(4, 125) == 5);
    CHECK(re::Scaled(4, 175) == 7);
    CHECK(re::Scaled(1, 10) == 1);
    CHECK(re::Scaled(0, 175) == 0);
    CHECK(re::Scaled(-2, 175) == -2);
    CHECK(re::Scaled(2000000000, 175) == 2147483647);
}

TEST_CASE("rogue effects: attribution by the hit record's attacker (N3, N4)") {
    re::Attribution a;
    constexpr std::uint64_t bomb = 0x1000, enemy_life = 0x2000, link_life = 0x3000, octorok = 0x4000;
    a.Made(bomb, 7, 150);
    a.Made(0, 8, 100);  // (no actor: nothing)
    CHECK(a.Size() == 1);
    // our bomb on an enemy: the row's percent, counted for its fire
    auto j = a.Judge(enemy_life, bomb, 4, link_life, false);
    CHECK(j.why == re::Judged::Why::enemy_hit);
    CHECK(j.sum == 6);
    CHECK(j.fire == 7);
    // our bomb on our own Link: dropped (no self-damage) ...
    j = a.Judge(link_life, bomb, 8, link_life, false);
    CHECK(j.why == re::Judged::Why::self_dropped);
    CHECK(j.sum == 0);
    // ... unless PvP is on: the game's own hit
    j = a.Judge(link_life, bomb, 8, link_life, true);
    CHECK(j.why == re::Judged::Why::pvp);
    CHECK(j.sum == 8);
    // an enemy's hit on Link in the same frames: untouched (no window immunity)
    j = a.Judge(link_life, octorok, 8, link_life, false);
    CHECK(j.why == re::Judged::Why::not_ours);
    CHECK(j.sum == 8);
    // Link's sword on an enemy: untouched; an unreadable record (0): untouched
    CHECK(a.Judge(enemy_life, 0, 3, link_life, false).sum == 3);
    CHECK(a.Judge(enemy_life, octorok, 3, link_life, false).why == re::Judged::Why::not_ours);
    // no damage: nothing
    CHECK(a.Judge(enemy_life, bomb, 0, link_life, false).why == re::Judged::Why::not_ours);
    // our Link unknown (0): a bomb's hit is never taken for his
    CHECK(a.Judge(0, bomb, 4, 0, false).why == re::Judged::Why::enemy_hit);
    a.Gone(bomb);
    CHECK_FALSE(a.Holds(bomb));
    CHECK(a.Judge(enemy_life, bomb, 4, link_life, false).sum == 4);
    a.Made(bomb, 9, 100);
    a.Clear();
    CHECK(a.Size() == 0);
}

TEST_CASE("rogue effects: the dev command") {
    CHECK_FALSE(re::ParseCommand("hello"));
    CHECK_FALSE(re::ParseCommand("/roguex effect bomb_bloom"));
    CHECK_FALSE(re::ParseCommand(""));
    auto c = re::ParseCommand("/rogue");
    REQUIRE(c);
    CHECK(c->kind == re::Command::Kind::show);
    c = re::ParseCommand("/rogue effect bomb_bloom");
    REQUIRE(c);
    CHECK(c->kind == re::Command::Kind::effect);
    CHECK(c->id == "bomb_bloom");
    CHECK(c->level == 1);
    c = re::ParseCommand("  /rogue   effect  bomb_bloom 4 ");
    REQUIRE(c);
    CHECK(c->kind == re::Command::Kind::effect);
    CHECK(c->level == 4);
    CHECK(re::ParseCommand("/rogue effect bomb_bloom 6")->kind == re::Command::Kind::bad);
    CHECK(re::ParseCommand("/rogue effect bomb_bloom 0")->kind == re::Command::Kind::bad);
    CHECK(re::ParseCommand("/rogue effect bomb_bloom x")->kind == re::Command::Kind::bad);
    CHECK(re::ParseCommand("/rogue effect")->kind == re::Command::Kind::bad);
    CHECK(re::ParseCommand("/rogue effect a 1 2")->kind == re::Command::Kind::bad);
    CHECK(re::ParseCommand("/rogue jump")->kind == re::Command::Kind::bad);
    CHECK(re::ParseCommand("/rogue effect off")->kind == re::Command::Kind::off);
    CHECK(re::ParseCommand("/rogue off")->kind == re::Command::Kind::off);
    CHECK(re::Usage().find("bomb_bloom") != std::string::npos);
}
