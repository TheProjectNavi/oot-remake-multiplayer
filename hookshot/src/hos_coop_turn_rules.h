/* SPDX-License-Identifier: GPL-3.0-or-later
   The rules the host keeps for a module's turn of the player camera (oot-remake-multiplayer, patch-v4 0024; v3's patches
   0040 and 0043, host/mouse_native.c coop_turns and hos_coop_camera_wake): host/coop_bridge.c's hos_coop_camera_turn
   and hos_coop_camera_wake use them on Longshot v4, where the mouse camera moved to the game side (game-core's
   camera::mouse). Plain C, no game memory: our repository's unit test (tests/hookshot/camera_turn_rules_test.cpp)
   compiles the same file (hookshot/src): keep them equal (tests/hookshot/module_test.cpp checks it). */
#ifndef HOS_COOP_TURN_RULES_H
#define HOS_COOP_TURN_RULES_H
#include <math.h>

/* The camera's states in which its angles are the player's (+0x204): 3 it follows Link by itself, 4 the player turns it */
#define HOS_COOP_TURN_FOLLOWS 3
#define HOS_COOP_TURN_PLAYER 4

/* A yaw in degrees wrapped into -180..180 (v3's: fmodf, then one step) */
static inline float hos_coop_turn_wrap(float yaw) {
    yaw = fmodf(yaw, 360.0f);
    if (yaw > 180.0f) yaw -= 360.0f;
    if (yaw < -180.0f) yaw += 360.0f;
    return yaw;
}

/* The module's angles as the camera takes them: 1 with *yaw wrapped and *pitch kept within lo..hi (a NaN limit keeps
   none); 0 (nothing to write) in any state but 3 and 4, or when either angle is not a number */
static inline int hos_coop_turn_apply(int state, float *yaw, float *pitch, float lo, float hi) {
    if ((state != HOS_COOP_TURN_FOLLOWS && state != HOS_COOP_TURN_PLAYER) || !isfinite(*yaw) || !isfinite(*pitch))
        return 0;
    *yaw = hos_coop_turn_wrap(*yaw);
    if (*pitch < lo) *pitch = lo;
    if (*pitch > hi) *pitch = hi;
    return 1;
}

/* A camera's angles as the game keeps them (game-core camera::mouse looks_like_camera): its limits in order within
   +-90, its angles finite, its yaw within +-360. 1 when they are */
static inline int hos_coop_turn_camera_ok(float lo, float hi, float pitch, float yaw) {
    return isfinite(lo) && isfinite(hi) && lo < hi && lo >= -90.0f && hi <= 90.0f && isfinite(pitch) &&
           isfinite(yaw) && fabsf(yaw) <= 360.0f;
}

#endif
