/* SPDX-License-Identifier: GPL-3.0-or-later
   The HUD minimap's move up or down on a picture narrower than 16:9 (oot-remake-multiplayer, local co-op: each game's
   window is about 8:9, patch 0047). Patch 0068 adds this file (Hookshot's host/hos_coop_minimap_move.h is the same file)
   and calls it in host/hos_wide_ui.c hos_wide_ui_placed.

   On a narrower picture the HUD is drawn smaller (k = ratio / 1.5) and what sits at the canvas's top or bottom moves out
   to the picture's top or bottom by ui_ey = 1080 (1/k - 1). Across, the minimap's groups (the map, N_InOut_00 /
   Pa_KeySmall_00, and its icons' group N_MapIcon_00: live_map_anchor) always take the one move ui_ex, "independent of
   their visibility or bounds". Up and down they took the plan's plany, decided at each present from the bounds of what
   is in each group (visit_y; extents_y counts every child's origin, drawn or not). The icons' group holds the panes the
   game places by code each frame (the player's arrow and view cone, the exits), so its decision changed from one present
   to the next: at 8:9 (k 0.593) its icons were drawn at the map, then 1080 (1 - k) = 440 px of the 2160 picture above it,
   back and forth (owner, local co-op 0.13.0 test: "the minimap on both screens is rapidly blinking").

   Now both groups take one move up and down too: down by ui_ey, where the minimap sits (the canvas's bottom right; the
   placed minimap's transform in hos_gameplay_hud_screen already counts on -ey). A group made from a parent already moved
   (pushed) takes none, as across. Plain C. */
#ifndef HOS_COOP_MINIMAP_MOVE_H
#define HOS_COOP_MINIMAP_MOVE_H

/* The move up (y up, canvas units) of a pane placed: pushed, its parent was already moved up or down (it moves with it);
   map_anchor, one of the minimap's groups (live_map_anchor); ey, the HUD's move out up and down (ui_ey, 0 at 16:9 and
   wider); plany, the plan's move for the pane. */
static inline float hos_coop_minimap_up(int pushed, int map_anchor, float ey, float plany) {
    return pushed ? 0.0f : map_anchor ? -ey : plany;
}

#endif
