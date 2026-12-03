/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's second AS play request, on Hookshot (oot-remake-multiplayer, docs/play-online.md "Down but not out",
   row 44: a downed Link held lying stays lying).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0057 adds its row and this file (Hookshot's host/hos_coop_pose_play2.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (38, 0xace1b0, (0xd503237f, 0xd10203ff, 0xa9047bfd, 0xa9055ff8, 0xa90657f6, 0xa9074ff4)),
   Plain C. */
#ifndef HOS_COOP_POSE_PLAY2_H
#define HOS_COOP_POSE_PLAY2_H

/* main+0xace1b0: the game's other AS play request (x0 the same request as patch 0049's main+0x2022a0: +0 actor (it
   reads [actor+0x270]), +8 char* command, +0x10 s32 slot, +0x14 rate, +0x18 f32, +0x20 u8 skip-if-same, +0x21 u8,
   +0x28 node). Returns a bool (w0 = w20 & 1): 1 when played, and 1 without playing when skip-if-same is set and the
   slot already plays that command (main+0xace2c8 .. +0xace2e0 compare the names, both go to main+0xace32c = mov w20,
   #1). 37 call sites; the Player's own locomotion plays through it (its 'Move' blend, f_71026a0ac0, and the adult's
   'DamageS'), not through main+0x2022a0, so 0049 alone never saw them (rc17d: 0 skips, a downed Link drawn upright).
   The module answers 1 (as played) exactly as for 0049: its own downed Link held in a lying pose, slot 0, any command
   but the pose (and a horse's). Every other call runs the game's play. */
#define HOS_COOP_WRAP_POSE_PLAY_2 38u

#endif
