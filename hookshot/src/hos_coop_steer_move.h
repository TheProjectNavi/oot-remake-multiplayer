/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's mover, on Hookshot (oot-remake-multiplayer, docs/play-online.md "Down but not out", rows 44 and 337: a
   downed Link held lying moves where the player steers).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0056 adds its row and this file (Hookshot's host/hos_coop_steer_move.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (37, 0x9352f0, (0xd503237f, 0xd100c3ff, 0xa9027bfd, 0x910083fd, 0x39794408, 0x2d400823)),
   Plain C. */
#ifndef HOS_COOP_STEER_MOVE_H
#define HOS_COOP_STEER_MOVE_H

/* main+0x9352f0: a character's wanted move (x0 the Player work, x1 the direction f32 x3, s0 the speed a frame). It
   stores the direction normalised (mover +448) and the speed x 60 (mover +472, capped at main+0x3e41004); the
   character moves by them. main+0x2e78250 (the crawl's move + body turn) calls it first; the game's own nodes call it
   too, also to stop (speed 0). Phase 0 only: while the module steers its own downed Link held lying (main+0x2e78250
   with its own direction block), every other call for that Link's work is skipped (return 1), so the game's stops,
   in any order in the frame, do not cancel the steer. Every other call: one compare, and the game's function runs. */
#define HOS_COOP_WRAP_STEER_MOVE 37u

#endif
