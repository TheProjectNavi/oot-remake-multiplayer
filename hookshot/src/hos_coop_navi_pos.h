/* SPDX-License-Identifier: GPL-3.0-or-later
   Navi's fly-to point, on Hookshot (oot-remake-multiplayer, reports/design-fix-494.md option C: row 494, Navi over
   another player's body instead of beside its face).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0075 adds its row and this file (Hookshot's host/hos_coop_navi_pos.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (47, 0x467340, (0xd503237f, 0xd10303ff, 0x6d043bef, 0x6d0533ed, 0x6d062beb, 0x6d0723e9)),
   Plain C. */
#ifndef HOS_COOP_NAVI_POS_H
#define HOS_COOP_NAVI_POS_H

/* main+0x467340: the point Navi flies to for one of her target slots (x0 the slot, 0x130 bytes; called by her AI query
   QueryTargetGetTargetInfoForNavi main+0x2aefd40 for its Pos output, and twice by main+0xdf4ab0). For an actor
   slot (u8 slot+0x12a == 2) it branches on the target's affiliation u8 slot+0xdf: 3 (Player) -> her wait place
   beside the shoulder, from the slot actor's root (as for our own Link); else the Navi manager's place (the target's
   NaviPos + CenterPosOffset). At phase 0, when the slot holds ANOTHER player's body (a `_Pvp` copy, a native twin:
   the Player's affiliation), the module stores 1 (Enemy) at slot+0xdf; at phase 1 it puts 3 back if the byte still
   reads 1. The function always runs (answer 0). Our own Link, every other target, and every solo game get the game's
   own point. */
#define HOS_COOP_WRAP_NAVI_POS 47u

#endif
