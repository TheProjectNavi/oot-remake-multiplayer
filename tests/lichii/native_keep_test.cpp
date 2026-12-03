// SPDX-License-Identifier: GPL-3.0-or-later
//
// Row 405 (coop_native_keep.h): another player's real Player kept on their place in small ground steps, never a
// hidden drift that ends in a one-frame teleport.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "coop_native_keep.h"

using namespace CoopNativeKeep;

namespace {
constexpr float kFar = 1.5f;  // the Director's kNativeFarM
}

TEST_CASE("native keep: inside the dead band nothing is done") {
    const Keep k = Step({0, 0, 0}, {kDeadM * 0.9f, 0, 0}, 16.7, kFar);
    CHECK(k.kind == Kind::none);
}

TEST_CASE("native keep: the first frame (no dt) never nudges") {
    const Keep k = Step({0, 0, 0}, {1.0f, 0, 0}, 0.0, kFar);
    CHECK(k.kind == Kind::none);
}

TEST_CASE("native keep: past the far distance it is put there at once, as before") {
    const Keep k = Step({0, 0, 0}, {2.0f, 0.5f, 0}, 16.7, kFar);
    CHECK(k.kind == Kind::snap);
    CHECK(k.to[0] == doctest::Approx(2.0f));
    CHECK(k.to[1] == doctest::Approx(0.5f));
    CHECK(k.gap == doctest::Approx(std::sqrt(4.25f)));
}

TEST_CASE("native keep: a nudge moves on the ground plane only, toward the place, never past the dead band") {
    const Keep k = Step({0, 1.0f, 0}, {0.6f, 3.0f /* other floor height: the game's */, 0.8f}, 16.7, 5.0f);
    REQUIRE(k.kind == Kind::nudge);
    CHECK(k.to[1] == doctest::Approx(1.0f));  // height left to its own Player code
    const float moved = std::hypot(k.to[0], k.to[2]);
    CHECK(moved > 0.0f);
    CHECK(moved <= kNudgeMaxMps * 0.0167f + 1e-5f);
    CHECK(k.to[0] / k.to[2] == doctest::Approx(0.6f / 0.8f));  // straight toward it
    CHECK(1.0f - moved >= kDeadM - 1e-5f);                     // the gap was 1.0 m: it stays outside the band
}

TEST_CASE("native keep: a body that falls behind a run is pulled along in invisible steps, never snapped") {
    // Their player runs 7 m/s; the real Player covers 20 % less (a slower game, merged stick frames): before row
    // 405 that put it 1.5 m behind in ~1 s and then teleported it forward. Now it ends a little behind, in even
    // steps, with no put-back at all.
    Vec3 body{0, 0, 0};
    Vec3 them{0, 0, 0};
    const double dt = 1000.0 / 60.0;
    float worst_step = 0.0f, worst_gap = 0.0f;
    int snaps = 0;
    for (int f = 0; f < 600; ++f) {
        them[0] += 7.0f * static_cast<float>(dt) / 1000.0f;
        const Vec3 before = body;
        body[0] += 0.8f * 7.0f * static_cast<float>(dt) / 1000.0f;  // the game's own move from the stick
        const Keep k = Step(body, them, dt, kFar);
        if (k.kind == Kind::snap) ++snaps;
        if (k.kind != Kind::none) body = k.to;
        worst_step = std::max(worst_step, std::fabs(body[0] - before[0]));
        worst_gap = std::max(worst_gap, them[0] - body[0]);
    }
    CHECK(snaps == 0);
    CHECK(worst_gap < 1.0f);
    // A frame's step: the run's own plus at most kNudgeMaxMps: never a jump.
    CHECK(worst_step <= (0.8f * 7.0f + kNudgeMaxMps) * static_cast<float>(dt) / 1000.0f + 1e-4f);
}

TEST_CASE("native keep: a hitch counts as at most kMaxStepMs") {
    const Keep k = Step({0, 0, 0}, {1.4f, 0, 0}, 1000.0, kFar);
    REQUIRE(k.kind == Kind::nudge);
    CHECK(k.to[0] <= kNudgeMaxMps * static_cast<float>(kMaxStepMs) / 1000.0f + 1e-5f);
}

TEST_CASE("native keep: a place that is not a number does nothing") {
    CHECK(Step({0, 0, 0}, {NAN, 0, 0}, 16.7, kFar).kind == Kind::none);
    CHECK(Step({INFINITY, 0, 0}, {0, 0, 0}, 16.7, kFar).kind == Kind::none);
}

TEST_CASE("native keep: the meter's line every 5 s while anything was done, none while quiet") {
    Meter m;
    Keep nudge;
    nudge.kind = Kind::nudge;
    nudge.gap = 0.42f;
    Keep snap;
    snap.kind = Kind::snap;
    snap.gap = 1.7f;
    CHECK_FALSE(m.Step(nudge, 1000).has_value());
    CHECK_FALSE(m.Step(snap, 2000).has_value());
    const auto line = m.Step(Keep{}, 6000);
    REQUIRE(line.has_value());
    CHECK(line->find("1 of 3 frames nudged (ground gap max 0.42 m)") != std::string::npos);
    CHECK(line->find("1 put there at once (max 1.70 m)") != std::string::npos);
    CHECK_FALSE(m.Step(Keep{}, 12000).has_value());  // a quiet 5 s: no line
}

namespace {
// Row 432: the game's loop as it runs. Each frame the director reads the real Player (`at`), our write (nudge or
// put-back) lands, then the Player's own code moves it by its player's stick. The stick plays `lead` frames before
// the show delay's place (`want`) has it. Their player runs 4 s at 6 m/s, stands 4 s, again. `own_lead`: the
// rc9..rc13 extra (2ddb9cb69): the nudge went on by the Player's own velocity from its last two reads x dt.
struct LoopResult {
    int snaps = 0;
    float worst_gap = 0.0f;
};
LoopResult RunLoop(bool own_lead) {
    const double dt = 1000.0 / 60.0;
    const int lead = 6;  // 100 ms
    std::vector<float> stick(lead + 1, 0.0f);
    Vec3 body{0, 0, 0};
    Vec3 want{0, 0, 0};
    std::optional<Vec3> last;
    LoopResult r;
    for (int f = 0; f < 3600; ++f) {
        const float now_speed = (f / 240) % 2 == 0 ? 6.0f : 0.0f;
        stick.push_back(now_speed);
        const float shown_speed = stick.front();
        stick.erase(stick.begin());
        want[0] += shown_speed * static_cast<float>(dt) / 1000.0f;
        const Vec3 at = body;
        Keep k = Step(at, want, dt, kFar);
        if (own_lead && last && k.kind == Kind::nudge) {
            k.to[0] += (at[0] - (*last)[0]);  // own velocity x dt = its last frame's move
            k.to[2] += (at[2] - (*last)[2]);
        }
        last = at;
        if (k.kind == Kind::snap) ++r.snaps;
        if (k.kind != Kind::none) body = k.to;                         // our write lands first
        body[0] += now_speed * static_cast<float>(dt) / 1000.0f;       // then the Player's own move
        r.worst_gap = std::max(r.worst_gap, std::fabs(want[0] - body[0]));
    }
    return r;
}
}  // namespace

TEST_CASE("native keep: row 432: a running real Player is never put back (the nudge is no second move)") {
    const LoopResult kept = RunLoop(false);
    CHECK(kept.snaps == 0);
    CHECK(kept.worst_gap < 1.0f);
    // The rc9..rc13 own-velocity lead on the nudge moved the Player twice a frame: it ran off and was put back.
    const LoopResult old = RunLoop(true);
    CHECK(old.snaps > 0);
    CHECK(old.worst_gap > kFar);
}

TEST_CASE("native keep: JUMP: the player's air commands, never a landing or a ground command") {
    for (const char* name : {"Jump", "JumpNearCriff", "JumpSand", "Fall", "CliffHoldFall", "BackFlip", "SideStep",
                             "CutJumpSt", "CutJumpEd", "ClimbJump"}) {
        CAPTURE(name);
        CHECK(AirCommand(name));
    }
    for (const char* name : {"", "Wait", "Move", "Turn", "Brake", "Land", "LandDamage", "SideStepLand", "CutJumpLand",
                             "LiftUp", "LiftWait", "LiftPut", "LiftThrow", "Rolling"}) {
        CAPTURE(name);
        CHECK_FALSE(AirCommand(name));
    }
}

TEST_CASE("native keep: JUMP: in the air with its player's air command, out on the ground on their height") {
    // A jump from the first frame, whatever the height gap; holding or not (only a holder is live through one).
    CHECK(InAir(false, true, true, 0.0f, 0.0f));
    CHECK(InAir(false, true, false, 0.0f, 0.0f));
    // A slope or a stair (the body 0.3 to 0.5 m off their height on a ground command): never, the ground keep's.
    CHECK_FALSE(InAir(false, false, true, 0.5f, 3.0f));
    CHECK_FALSE(InAir(false, false, true, -0.5f, -3.0f));
    // Far off their height while it holds (a command not on the list, up or down); never when it holds nothing.
    CHECK(InAir(false, false, true, kAirFarM + 0.05f, 0.0f));
    CHECK(InAir(false, false, true, -kAirFarM - 0.05f, 0.0f));
    CHECK_FALSE(InAir(false, false, false, 2.0f, 0.0f));
    // Out: a ground command, on their height, their place no longer rising or falling.
    CHECK(InAir(true, false, true, 0.0f, -kAirEndMps - 0.5f));  // still coming down
    CHECK(InAir(true, false, true, kAirEndM + 0.05f, 0.0f));    // not on their height yet
    CHECK_FALSE(InAir(true, false, true, 0.02f, 0.2f));
    CHECK_FALSE(InAir(true, false, false, 0.02f, 0.0f));
    // A height that is not a number: never.
    CHECK_FALSE(InAir(true, true, true, std::nanf(""), 0.0f));
}

TEST_CASE("native keep: JUMP: the meter counts the frames in the air") {
    Meter m;
    CHECK_FALSE(m.Step(Keep{}, 1000));
    m.Air(0.8f);
    m.Air(-0.3f);
    const auto line = m.Step(Keep{}, 1000 + Meter::kReportMs);
    REQUIRE(line);
    CHECK(line->find("2 in the air with its player (height gap max 0.80 m)") != std::string::npos);
}

// carry-fable-6 (owner rc0130-cand 897ffd877: "Jumping updates the puppet position on the held player's screen.
// Moving around does not"): a player's holder is put on its player's place every frame, on the ground too.
TEST_CASE("native keep: PLAYER CARRY: its holder is put on its player's whole place on the ground too") {
    CHECK(WholePut(false, true));   // walking with a player held: before, no put at all
    CHECK(WholePut(true, true));
    CHECK(WholePut(true, false));   // JUMP, as before
    CHECK_FALSE(WholePut(false, false));  // an object's holder on the ground: the ground keep
    Meter m;
    CHECK_FALSE(m.Step(Keep{}, 1000));
    m.Carry(0.12f);
    m.Carry(8.3f);
    const auto line = m.Step(Keep{}, 1000 + Meter::kReportMs);
    REQUIRE(line);
    CHECK(line->find("2 of 2 frames put on their place and facing while its Lifter holds a player "
                     "(it was off by max 8.30 m)") != std::string::npos);
    // No carry: the line is as it was.
    m.Air(0.8f);
    const auto plain = m.Step(Keep{}, 1000 + 2 * Meter::kReportMs);
    REQUIRE(plain);
    CHECK(plain->find("Lifter holds a player") == std::string::npos);
}
