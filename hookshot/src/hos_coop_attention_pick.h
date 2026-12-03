/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's attention pick, on Hookshot (oot-remake-multiplayer, docs/play-online.md "Down but not out", row 337:
   a downed child gets the game's own crawl).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0051 adds its row and this file (Hookshot's host/hos_coop_attention_pick.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (33, 0x206d80, (0xd503237f, 0xd10203ff, 0xa9027bfd, 0xa9036ffc, 0xa90467fa, 0xa9055ff8)),
   Plain C. */
#ifndef HOS_COOP_ATTENTION_PICK_H
#define HOS_COOP_ATTENTION_PICK_H

/* main+0x206d80: an attention receiver's pick (x0 the receiver, [actor+0x270]+0x158; x1 a mask of ActionTypes, 0 =
   any; w2, w3 -1 = no other filter). Returns the picked entry (a pointer to the receiver's list slot: entry[0] -> the
   target record, u16 +0x20 bit 0 valid, u32 +0x34 ActionType), or 0. The game takes the first record whose ActionType
   is not 0 in category 0 of the receiver's sorted list only. Both the do-action writer (main+0x203b70) and the crawl's
   enter (ExecutePlayerCrawl, main+0x27d2bf0, through main+0x2dc6980) call it with (receiver, 0, -1, -1). The module
   answers, for its own downed child's receiver and those arguments only, the list's valid Crawl (ActionType 14)
   record, our CrawlAnchor's, when one is there: so another target sorted before it (a Talk, the other player) or
   another category no longer hides it, and the game offers its own crawl. Every other call runs the game's pick. */
#define HOS_COOP_WRAP_ATTENTION_PICK 33u

#endif
