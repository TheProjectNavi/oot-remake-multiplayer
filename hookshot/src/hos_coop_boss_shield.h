/* SPDX-License-Identifier: GPL-3.0-or-later
   Twinrova's Mirror Shield query, on Hookshot (oot-remake-multiplayer, lichii/hook/coop_boss_shield.h, fix-twinrova-0140).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the ids are in
   the one wrap space of hos_coop_world.h). Patch 0083 adds its row and this file (Hookshot's host/hos_coop_boss_shield.h
   is the same file); on Longshot v4 patches-v4 0037 adds the site coop.wrap.bossShield. The module's hos_coop_wrap gets
   it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (13, 0x3062350, (0xd503237f, 0xd10103ff, 0xa9027bfd, 0xf9001bf3)),  # pacibsp; sub sp, #0x40; stp x29, x30; str x19
   Phase 0 always answers 0 (the game's function runs); phase 1 may change x0, the state it returns. Plain C. */
#ifndef HOS_COOP_BOSS_SHIELD_H
#define HOS_COOP_BOSS_SHIELD_H

/* main+0x3062350, the Mirror Shield state of an actor: its one caller is the calc of the AI query
   QueryKotakeKoumeGetBattleTargetMirrorShieldState (main+0x2a455e0, the call at +0x68), which Twinrova's battle
   manager (Enemy_KotakeKoumeBattleManager) asks for its target. x0 points at the target's link pointer P (P+8 the
   holder: [holder+0x40] the actor while u32 [holder+0x48] is P's u32 +0x10); the function takes the actor's
   EquipmentUser ([[actor+0x270]+0x200]), its slot 4 (the shield, a link at +0x20+0x18*4) and returns the shield's u32
   [[[shield+0x270]+0x3c8]+0x31c]; 0 with no shield. The battle state after a shield blast waits on it. In co-op the
   shield that charged and fired is the player's own, in their game: phase 1 answers that player's carried state when
   the target is their copy. */
#define HOS_COOP_WRAP_BOSS_SHIELD 13u

#endif
