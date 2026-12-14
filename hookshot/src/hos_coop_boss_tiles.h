/* SPDX-License-Identifier: GPL-3.0-or-later
   Ganondorf's floor tiles, on Hookshot (oot-remake-multiplayer, lichii/hook/coop_boss_orders.h, design-boss-sync-adult2 P3).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the ids are in
   the one wrap space of hos_coop_world.h). Patch 0081 adds its row and this file (Hookshot's host/hos_coop_boss_tiles.h
   is the same file); on Longshot v4 patches-v4 0031 adds the site coop.wrap.bossTile. The module's hos_coop_wrap gets
   it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (11, 0x2718ee0, (0xd503237f, 0xa9be7bfd, 0xa9014ff4, 0x910003fd)),  # pacibsp; stp x29, x30; stp x20, x19; mov x29, sp
   Phase 0 may return 1 (skip); the module then sets x0 to 1, what the function always returns. Plain C. */
#ifndef HOS_COOP_BOSS_TILES_H
#define HOS_COOP_BOSS_TILES_H

/* main+0x2718ee0, the message handler of the AI node ExecuteInsideGanonCastleBrokenFloorAI (vtable main+0x49a6db8,
   slot 39; called through the node's receiver main+0x27190a0): a floor tile of Ganondorf's room takes his MetaAI's
   (ExecuteDungeonBossGanondorfMetaAI) messages here. x0 the tile's node, x1 the message: +4 the type, +0x10 the payload.
   0x57ce0001 (mark, at his enter): node+0x4c = 1, the payload's u32 to the tile. 0x57ce0000 (fall): only while
   node+0x4c <= 1, reads nothing of the message but its type; the tile falls after its timer. Returns 1. */
#define HOS_COOP_WRAP_BOSS_TILE 11u

#endif
