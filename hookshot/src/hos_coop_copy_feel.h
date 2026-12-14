/* SPDX-License-Identifier: GPL-3.0-or-later
   The copy context's feel requests on Hookshot (oot-remake-multiplayer, reports/design-copy-feel-guards-0142.md phase 1:
   count only; its patch 0092, after 0089's copy context).

   The Player's code asks the ONE pad, camera and HUD of this game for rumble, a camera shake and a HUD notice with no
   "is this the viewer's Player" test. Three more game functions go into the one wrap table (patch 0005's
   nx2/coop_world_wraps.py install; rows in nx2/coop_copy_feel.py, ids in the one wrap space of hos_coop_world.h).
   host/coop_world.c sends them to 0089's filter hos_coop_copy_ctx_wrap (host/coop_native_guard.c), which calls the
   module's write (hos_coop_copy_ctx.h) at phase 0 only while a copy context note is open somewhere (the "open" word):
   solo, or with no other player's actor in its update, a call costs a load or two. The module counts a request made
   inside another player's update (by note kind) and logs each caller once. Phase 1: the answer is always 0, every
   function runs as shipped.

   Read on main e0f3ccfa (coord-multiplayer reports/build-copy-feel-guards-0142-p0.md; the "nothing" answer is the one
   each function gives on its own early-out path, for phase 2):
   - 53 rumble request main+0xa44760: x0 -> a request on the caller's stack {u8 0; +8 the preset's name ("Small",
     "Middle", "PlayerLandWater", "PlayerGuard", "PlayerHitFallen", ...); +0x10 the caller's object; +0x18 f32 0, 1;
     +0x20 0, -1}; returns a handle in x0:x1, 0:0 when rumble is off (main+0xa448f8). 85 callers, 8 in the Player's
     action step main+0x4aaa80.
   - 54 camera shake request main+0x2b8d190: x0 the camera manager, x1 -> the shake (amplitude f32 +0x10..+0x18, time
     +0x2c, ...); returns w0, -1 for no shake (main+0x2b8d354). Callers: the effect asset executor main+0x1087d0, two
     event nodes (main+0x28df640, main+0x294fc30) and main+0x3017e00; its neighbour main+0x2b8ea40 ("Camera_",
     "OneTimeShake") rumbles the pad too.
   - 55 HUD notice request main+0x4b4180: x0 -> a queue of 8 (refcount +4; byte +1 = on), w1 the notice (1..34), x2 a
     text (64 bytes at most); the HUD singleton main+0x4c7e098 (patch 0060's prompt's); returns w0, 0 for nothing
     (main+0x4b427c: the head's off test, before the pacibsp). 36 callers, 8 in the action step main+0x4adb08..b7c
     (one per bit of a button mask, ids from the Player's +0x6a0.., text "").
   Plain C; Hookshot's host/hos_coop_copy_feel.h is the same file (tests/hookshot/module_test.cpp checks it). */
#ifndef HOS_COOP_COPY_FEEL_H
#define HOS_COOP_COPY_FEEL_H

#define HOS_COOP_WRAP_FEEL_RUMBLE 53u   /* main+0xa44760: a rumble preset for the pad */
#define HOS_COOP_WRAP_FEEL_SHAKE 54u    /* main+0x2b8d190: a camera shake */
#define HOS_COOP_WRAP_FEEL_NOTICE 55u   /* main+0x4b4180: a HUD notice */
#define HOS_COOP_WRAP_FEEL_FIRST HOS_COOP_WRAP_FEEL_RUMBLE
#define HOS_COOP_WRAP_FEEL_LAST HOS_COOP_WRAP_FEEL_NOTICE

#endif
