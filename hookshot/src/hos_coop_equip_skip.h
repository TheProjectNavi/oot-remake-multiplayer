/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's equip from the save, on Hookshot (oot-remake-multiplayer, gear-refused-0130: another player's sword and
   shield keep their own colours).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0058 adds its row and this file (Hookshot's host/hos_coop_equip_skip.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (39, 0x2df6c80, (0xd503237f, 0xd10503ff, 0xa90e7bfd, 0xa90f6ffc, 0xa91067fa, 0xa9115ff8)),
   Plain C. */
#ifndef HOS_COOP_EQUIP_SKIP_H
#define HOS_COOP_EQUIP_SKIP_H

/* main+0x2df6c80: the game's equip from the save (x0 an EquipmentUser: +0x18 its actor; w1 the slot kind). It reads
   PlayerStatus.Equip<slot> and wears that piece (main+0x2df7b20). An EquipmentUser's own setup (vtable 0x84b69698
   slot 10, main+0x2df6290) calls it for slots 0, 6..10 and 13..16 once the setup is ready, which is 0..N frames
   after the actor is made: on a co-op copy of Link that came after the module's first equip in about 1 create in 14
   (rc17 logs), and OUR save's sword and shield replaced the other player's coloured copies. The module skips the call
   (return 1, x0 0; its callers do not read it) for the actors it dresses itself (CoopPuppet::Director::DressedByUs: a
   puppet, a donor, another player's real Player); never for our own Link or a local co-op player's. Every other call:
   one read and a compare per published actor, and the game's equip runs. */
#define HOS_COOP_WRAP_EQUIP_SKIP 39u

#endif
