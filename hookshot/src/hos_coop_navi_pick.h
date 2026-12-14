/* SPDX-License-Identifier: GPL-3.0-or-later
   Navi's own pick, on Hookshot (oot-remake-multiplayer, fix-navi-swap-0140-2: owner 0140-13, Navi did not fly on to
   another target while another player stood near).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0086 adds its row and this file (Hookshot's host/hos_coop_navi_pick.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (48, 0xbc3e0, (0xd503237f, 0xa9bc7bfd, 0xa9015ff8, 0xa90257f6, 0xa9034ff4, 0x910003fd)),
   Plain C. */
#ifndef HOS_COOP_NAVI_PICK_H
#define HOS_COOP_NAVI_PICK_H

/* main+0xbc3e0: an attention receiver's n-th target of one category, as an ActorLink (x0 the receiver, x1 -> the u32
   category, x2 the link to set, w3 n; returns 1 when it set the link). For category 1 (the lock-on list) it takes the
   entry [[receiver+0x80] + 8n] when n < the count u32 receiver+0x78 and that entry's record (entry[0]) has bit 0 of
   its u16 +0x20 (valid). Navi's update (main+0x497ea0) refills her target link (manager+0xa68) with it every frame at
   main+0x498070, n = 0. For that call only (return address main+0x498074, category 1, n 0), when entry 0 is another
   player's body that the player's ZL lock does not hold, the module raises w3 at phase 0 to the first later valid
   entry that is not such a body (none: w3 stays 0). The function always runs (answer 0). Every other caller, a held ZL
   lock, and every solo game get the game's own call. */
#define HOS_COOP_WRAP_NAVI_PICK 48u

#endif
