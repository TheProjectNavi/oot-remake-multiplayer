/* SPDX-License-Identifier: GPL-3.0-or-later
   The local co-op seats' Links' rigid bodies on Hookshot (oot-remake-multiplayer, its patch-v4 0030, row 521 seat case).

   The game's player-only areas (LocationArea, LocationArea_LonLonRanch, DungeonRoomArea, TemporarySaveArea,
   ForbidSetWarpPointArea) gate their map name, banner, dungeon room, autosave, temporary save and warp-point forbid on
   the AINB query QueryPhysicsIsAnyHitSensorCheckLayer (main+0x8307c0 of e0f3ccfaf50065ae): "does ANY body on layer
   Player touch me". A local co-op seat's Link is the game's own Player_<Age>, so a seat walking alone into Lon Lon Ranch
   moved everyone's map. Patch 0030's site coop.areaOwnLink (main+0x830988, the node's layer load) answers "no match"
   for a contact whose body is one of these words, for those five areas only (host/coop_bridge.c); every other area
   (exits, doors, camera, BGM) and every other body run as shipped.

   The module's export hos_coop_seat_bodies() gives HOS_COOP_SEAT_SLOTS * HOS_COOP_SEAT_BODY_SLOTS words (seat k's at
   (k-1) * HOS_COOP_SEAT_BODY_SLOTS: its Link's entity and sensor bodies; 0 = none), never our own Link's. The module
   writes them atomically each Director pass (lichii/hook/coop_native_guard.h, SetSeatBodies / Clear); Hookshot reads
   them with relaxed atomic loads and only compares them (never reads through one). The words live as long as the
   module (never unloaded). Hookshot's host/hos_coop_seat_bodies.h is the same file. Plain C. */
#ifndef HOS_COOP_SEAT_BODIES_H
#define HOS_COOP_SEAT_BODIES_H

#include <stdint.h>

#include "hos_coop_seat_links.h"   /* (HOS_COOP_SEAT_SLOTS) */

#define HOS_COOP_SEAT_BODY_SLOTS 32

typedef const uint64_t *(*hos_coop_seat_bodies_fn)(void);   /* the module's list of seat Links' bodies */

#endif
