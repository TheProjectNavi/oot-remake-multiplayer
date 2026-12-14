/* SPDX-License-Identifier: GPL-3.0-or-later
   The skeletons' world build, on Hookshot (oot-remake-multiplayer, lichii/hook/coop_pose.h ApplyAtWorldBuild,
   design-anim-sync-p4-r3).

   Five wrapped game functions more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the ids are in
   the one wrap space of hos_coop_world.h), one id on all five. Patch 0082 adds their rows and this file (Hookshot's
   host/hos_coop_pose_world.h is the same file); on Longshot v4 patches-v4 0033 adds the entry sites coop.poseWorld1..5
   beside Longshot's own actors.pose* sites on the same entries. The module's hos_coop_wrap gets them; Hookshot announces
   the id in HOS_COOP_WORLD_HELLO's bits. The rows (the functions' first six words, read from the game's main):
     (12, 0x14e0720, (0xa941a009, 0x52a1800b, 0xb940012a, 0x6a2a017f, 0x540002c1, 0xf9401c2a)),
     (12, 0x14e0960, (0xa941a009, 0x79409403, 0x52a1800b, 0xb940012a, 0x6a2a017f, 0x540002c1)),
     (12, 0x14e0a80, (0xd503237f, 0xd10203ff, 0xa9047bfd, 0xf9002bf7, 0xa90657f6, 0xa9074ff4)),
     (12, 0x14e0d00, (0xd503237f, 0xd10283ff, 0xa9057bfd, 0xa90667fa, 0xa9075ff8, 0xa90857f6)),
     (12, 0x14e0ff0, (0xd503237f, 0xd10183ff, 0xa9037bfd, 0xf90023f5, 0xa9054ff4, 0x9100c3fd)),
   Phase 0 always answers 0 (the game's function runs); phase 1 does nothing. Plain C. */
#ifndef HOS_COOP_POSE_WORLD_H
#define HOS_COOP_POSE_WORLD_H

/* nn::g3d's skeleton world calc, five variants (scale mode / per-bone callback), each reached only through the member
   table at main+0x487aae0 (stride 0x10: function, adjust), never by a direct call: main+0x14e0720, +0x14e0960,
   +0x14e0a80, +0x14e0d00, +0x14e0ff0. x0 the skeleton object: +0x18 its bones' local transforms (0x60 a bone, final at
   the entry: the AS has written them), +0x20 its world matrices (0x40 a bone, made here from the locals), u16 +0x48 its
   bone count. The module writes the posed bones of another player's copy into the locals at the entry (phase 0), so the
   world the game draws is built from them, whatever the copy's own AS wrote before. */
#define HOS_COOP_WRAP_POSE_WORLD 12u

#endif
