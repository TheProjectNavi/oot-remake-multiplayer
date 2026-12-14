/* SPDX-License-Identifier: GPL-3.0-or-later
   The local co-op seats' Links on Hookshot (oot-remake-multiplayer, its patch 0078, row 509).

   A local co-op seat's Link (docs/local-coop.md) is the game's own Player_<Age>, made by the module's puppet Director
   as player kMaxPlayers + k (k = 1-3). Like another player's real Player it runs the Player component's frame step,
   which writes the game's one PlayerStatus.CurrentPos (main+0x608224 of e0f3ccfaf50065ae); the game's boss-room
   check reads that value, so a seat's Link outside the room looped "Cannot exit right now." Patch 0078
   (nx2/coop_player_pos.py) skips that write for another player's Player: one named Coop..., one of patch 0053's
   copies, or one of these seats (host/coop_native_guard.c, hos_coop_seat_link).

   The module's export hos_coop_seat_links() gives HOS_COOP_SEAT_SLOTS words (slot k-1: seat k's Link's component
   table, [actor+0x270]; 0 = none), never our own Link's table. The module writes them atomically (lichii/hook/
   coop_native_guard.h, SetSeat / Clear); Hookshot reads them with relaxed atomic loads. The words live as long as the
   module (never unloaded). Hookshot's host/hos_coop_seat_links.h is the same file. Plain C. */
#ifndef HOS_COOP_SEAT_LINKS_H
#define HOS_COOP_SEAT_LINKS_H

#include <stdint.h>

#define HOS_COOP_SEAT_SLOTS 4

typedef const uint64_t *(*hos_coop_seat_links_fn)(void);   /* the module's list of seat Links' tables */

#endif
