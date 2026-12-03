/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's AS slot play, on Hookshot (oot-remake-multiplayer, docs/play-online.md "Down but not out", row 44: a
   downed Link held lying stays lying).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0059 adds its row and this file (Hookshot's host/hos_coop_pose_slot.h is
   the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (40, 0x2028f0, (0xd503237f, 0xd102c3ff, 0x6d0523e9, 0xa9067bfd, 0xa90767fa, 0xa9085ff8)),
   Plain C. */
#ifndef HOS_COOP_POSE_SLOT_H
#define HOS_COOP_POSE_SLOT_H

/* main+0x2028f0: play an AS command on one slot of an AS controller (x0 the controller, [[[actor+0x270]+0x40]+0x18]
   +0x18; x1 points at the command's char*; w2 the slot, checked against [x0+0x18], the slot count; s0 / s1 and
   w3..x7 the rest). Returns a bool (w0 = w24 & 1): 1 when played. Every AS play ends here: patch 0049's request
   main+0x2022a0 (at +0x2f4, and through main+0x202610 for all slots), 0057's main+0xace1b0 (at +0x320), and the
   Player's own state steps, which call it straight with the Player's controller and their own slot
   (main+0x2681830, main+0x2681970, main+0x2681a20, main+0x267fb60 end in `b main+0x2028f0`). Those never pass
   0049's or 0057's request, so a downed Link held lying was drawn upright every frame and the module's skip never
   ran (rc17f: 0 skips; 'LockOnWait' on a child, 'DamageS' on an adult). The module answers 1 (as played) for its
   own downed Link held in a lying pose (its controller), slot 0, any command but the pose (and a horse's), as for
   0049. Every other call runs the game's play. */
#define HOS_COOP_WRAP_POSE_SLOT 40u

#endif
