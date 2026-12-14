/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's selected-item step, on Hookshot (oot-remake-multiplayer, design-carry-slot: another player's held item
   stays in their hands when I switch mine).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0066 adds its row and this file (Hookshot's host/hos_coop_item_step.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits only
   when the function's first words match. The row:
     (42, 0x30150a0, (0xd503237f, 0xd10383ff, 0xa9097bfd, 0xa90a67fa, 0xa90b5ff8, 0xa90c57f6)),
   Plain C. */
#ifndef HOS_COOP_ITEM_STEP_H
#define HOS_COOP_ITEM_STEP_H

/* main+0x30150a0: a Player's item object follows the save's selected item (x0 the item object, component+0x7c0:
   +0x10 its current item, +0x44 the item's code, +0x110 its actor). Every Player actor's per-frame item update
   (main+0x4b74b0 -> the selected-item step main+0x4b7690, which never reads its x0) calls it. With no forced item it
   reads the save's selected item (main+0x17b6e0), and when that differs from +0x10 it sets +0x10 and takes the old
   item's piece off (main+0x946150 -> main+0x2dfcdb0, the hand slot emptied); the same item: it wears the item's piece
   (main+0x3015fd0). It reads OUR save on every Player actor, so when I switched my item the other player's real
   Player lost its held piece on my screen. The module skips the call (return 1, x0 0) for the actors it dresses
   itself (CoopPuppet::Director::DressedByUs: a puppet, a donor, another player's real Player); never for our own
   Link or a local co-op player's. The skip also skips the function's two entry checks (main+0x573ee0 and
   main+0x5741f0) and the take-off main+0x5741f0 leads to (main+0x3015188..0x30151bc): a skipped Player's item object
   never follows any save and the Director stays the only one that dresses it. Every other call: one read and a
   compare per published actor, and the game's step runs. */
#define HOS_COOP_WRAP_ITEM_STEP 42u

#endif
