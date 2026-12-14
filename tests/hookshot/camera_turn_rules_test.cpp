// SPDX-License-Identifier: GPL-3.0-or-later
// The host's rules for a co-op module's turn of the player camera on Longshot v4 (patch-v4 0024,
// host/hos_coop_turn_rules.h; v3's patch 0040 coop_turns): hookshot/src's copy, the same file as the patch's.
#include <doctest/doctest.h>

#include <cmath>
#include <initializer_list>
#include <limits>

#include "hos_coop_turn_rules.h"

namespace {
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}  // namespace

TEST_CASE("hookshot v4: the module's camera angles are written by v3's rules (patch-v4 0024)") {
    float yaw = 190.0f, pitch = 10.0f;
    REQUIRE(hos_coop_turn_apply(3, &yaw, &pitch, -85.0f, 89.0f) == 1);
    CHECK(Near(yaw, -170.0f));
    CHECK(Near(pitch, 10.0f));
    yaw = -190.0f, pitch = 120.0f;
    REQUIRE(hos_coop_turn_apply(4, &yaw, &pitch, -85.0f, 89.0f) == 1);
    CHECK(Near(yaw, 170.0f));
    CHECK(Near(pitch, 89.0f));
    yaw = 725.0f, pitch = -120.0f;
    REQUIRE(hos_coop_turn_apply(4, &yaw, &pitch, -85.0f, 89.0f) == 1);
    CHECK(Near(yaw, 5.0f));
    CHECK(Near(pitch, -85.0f));
    // Any state but 3 and 4 (another camera owns the view), or an angle that is not a number: nothing written.
    for (const int state : {-1, 0, 1, 2, 5, 9}) {
        yaw = 190.0f, pitch = 10.0f;
        CHECK(hos_coop_turn_apply(state, &yaw, &pitch, -85.0f, 89.0f) == 0);
        CHECK(Near(yaw, 190.0f));
    }
    const float nan = std::numeric_limits<float>::quiet_NaN();
    yaw = nan, pitch = 10.0f;
    CHECK(hos_coop_turn_apply(3, &yaw, &pitch, -85.0f, 89.0f) == 0);
    yaw = 0.0f, pitch = std::numeric_limits<float>::infinity();
    CHECK(hos_coop_turn_apply(3, &yaw, &pitch, -85.0f, 89.0f) == 0);
    // A NaN limit keeps none (as the mouse look's apply).
    yaw = 0.0f, pitch = 120.0f;
    CHECK(hos_coop_turn_apply(3, &yaw, &pitch, nan, nan) == 1);
    CHECK(Near(pitch, 120.0f));
}

TEST_CASE("hookshot v4: a camera's angles as the game keeps them (patch-v4 0024, the wake's check)") {
    CHECK(hos_coop_turn_camera_ok(-85.0f, 89.0f, 10.0f, 30.0f));
    CHECK(hos_coop_turn_camera_ok(-90.0f, 90.0f, 0.0f, -360.0f));
    CHECK_FALSE(hos_coop_turn_camera_ok(89.0f, -85.0f, 10.0f, 30.0f));   // (limits out of order)
    CHECK_FALSE(hos_coop_turn_camera_ok(-95.0f, 89.0f, 10.0f, 30.0f));
    CHECK_FALSE(hos_coop_turn_camera_ok(-85.0f, 91.0f, 10.0f, 30.0f));
    CHECK_FALSE(hos_coop_turn_camera_ok(-85.0f, 89.0f, 10.0f, 361.0f));
    CHECK_FALSE(hos_coop_turn_camera_ok(-85.0f, 89.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f));
}
