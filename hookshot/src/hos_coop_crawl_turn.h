/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's crawl move step, on Hookshot (oot-remake-multiplayer, docs/play-online.md "Down but not out", rows 44
   and 337: a downed child crawls where the player steers).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0055 adds its row and this file (Hookshot's host/hos_coop_crawl_turn.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (36, 0x27d3640, (0xd503237f, 0xd10183ff, 0xfd001be8, 0xa903fbfd, 0xf90027f5, 0xa9054ff4)),
   Plain C. */
#ifndef HOS_COOP_CRAWL_TURN_H
#define HOS_COOP_CRAWL_TURN_H

/* main+0x27d3640: ExecutePlayerCrawl's move step (x0 the crawl node: its actor [[[x0+8]+8]+0x1f0], its state u32
   [x0+0x20]). Its enter (main+0x27d2bf0) writes the crawl's axis (f32 x3 at x0+0x6c) once, from the CrawlAnchor's
   facing: a tunnel is straight. In state 4 the step moves Link by the playing Tunnel_Move clip's root motion along that
   axis and turns his body to it every frame (main+0x2e78250: main+0x9352f0's move, main+0x9318e0's look matrix from
   the axis, main+0x930b60's turn of the body). The game reads no turn input. Phase 0 only: for the module's own downed
   child's crawl node in state 4, the module turns the axis toward the stick (camera-relative); the game's step always
   runs, so the game's own move and body turn follow the new axis. Every other node: nothing. */
#define HOS_COOP_WRAP_CRAWL_TURN 36u

#endif
