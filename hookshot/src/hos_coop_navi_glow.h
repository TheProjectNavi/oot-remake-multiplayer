/* SPDX-License-Identifier: GPL-3.0-or-later
   Each player's Navi glow colour on Hookshot (oot-remake-multiplayer, docs/puppet.md "Fairy": row 316, her halo).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0054 adds its row and this file (Hookshot's host/hos_coop_navi_glow.h is
   the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (35, 0x105f60, (0xd503237f, 0xd10143ff, 0xa9017bfd, 0xa9025ff8, 0xa90357f6, 0xa9044ff4)),
   Plain C. */
#ifndef HOS_COOP_NAVI_GLOW_H
#define HOS_COOP_NAVI_GLOW_H

/* main+0x105f60: xlink2's ELink user override, (x0 the asset executor, x1 its event + 0xb8, w2 the event's override
   bits). Every effect's emit runs it (main+0x10e7c4, before the param fix-up main+0x11b4f0), and the event's own
   re-applies (main+0xcac334/0xcac374, main+0x3736f78). Bit 0 copies the three floats at x1 into the executor's colour
   multiplier (+0xf0..+0xf8), which the fix-up and every frame's calc (main+0x108d70) multiply into the asset's
   Red/Green/Blue and write to the vfx3 EmitterSet's colour (+0x320, main+0x1087a0). The executor's event is at its
   +0x18, the event's owner (the actor's ELink user, [[[actor + 0x270] + 0x68] + 0x70]) at the event's +0x28.
   Phase 0 only: for a Navi user (our Npc_Navi, a puppet's fairy) whose player chose a glow, and only when the game
   set no colour of its own (bit 0 clear), the module writes the glow's three floats at x1 and sets bit 0 of w2. The
   game's function always runs. */
#define HOS_COOP_WRAP_NAVI_GLOW 35u

#endif
