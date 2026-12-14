/* SPDX-License-Identifier: GPL-3.0-or-later
   The native copies' world guard on Hookshot (oot-remake-multiplayer, docs/native-player.md "Guard plan" G1; our
   patch 0053, row 11).

   Another player's real Player_<Age> (a native copy, coop_native_player_game.h) has the Player component
   ([actor+0x270]+0x358, slot 107). Five queries of the game take any actor that touches them with that component for
   the player: a copy pressed floor switches, rolled pots and counted for fall heights in the viewer's game. Patch 0053
   (nx2/coop_native_guard.py) guards those five loads (Lifter.unless): the load gives 0 when its base (x8, the touching
   actor's component table) is one the module lists, so the game takes its own "not the player" branch. The sites, in
   main of e0f3ccfaf50065ae (word checked; base x8):
     main+0x2aad4d4 f941ad08 ldr x8,[x8,#0x358]  QueryPhysicsContactPlayer
     main+0x2a0be38 f941ad08 ldr x8,[x8,#0x358]  QueryGetContactPlayerFallHeight / Actor
     main+0x2a2c054 f941ad08 ldr x8,[x8,#0x358]  QueryIsContactPlayerEquipBoots
     main+0x2ac967c f941ad08 ldr x8,[x8,#0x358]  QueryPotContactRollingPlayer
     main+0x2ae9cfc f941ad09 ldr x9,[x8,#0x358]  QueryStepSwitchIsOnAffectObject / AmosStatue
   The module's export hos_coop_native_copies() gives HOS_COOP_NATIVE_GUARD_SLOTS words, one per player 1-16 (slot
   n-1): that player's copy's component table, 0 = none. The module writes them atomically (lichii/hook/
   coop_native_guard.h); Hookshot reads them with relaxed atomic loads. The words live as long as the module (never
   unloaded). Hookshot's host/hos_coop_native_guard.h is the same file. Plain C. */
#ifndef HOS_COOP_NATIVE_GUARD_H
#define HOS_COOP_NATIVE_GUARD_H

#include <stdint.h>

#define HOS_COOP_NATIVE_GUARD_SLOTS 16

typedef const uint64_t *(*hos_coop_native_copies_fn)(void);   /* the module's list of copy tables */

#endif
