/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's scene set-up, on Hookshot (oot-remake-multiplayer, docs/local-coop.md "The other players' views": split
   screen's views, made the game's own way).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0052 adds its row and this file (Hookshot's host/hos_coop_local_layers.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (34, 0xc5aa20, (0xd503237f, 0xa9ba7bfd, 0xa9016ffc, 0xa90267fa, 0x910003fd, 0xa9035ff8)),
   Plain C. */
#ifndef HOS_COOP_LOCAL_LAYERS_H
#define HOS_COOP_LOCAL_LAYERS_H

/* main+0xc5aa20: a scene's ModelScene set-up (x0 the game's system object, x1 the descriptor main+0x336f5a0 filled:
   u32 +0x8 the number of layers (views), u32 +0xc the scene's index, 0 = Main, the layers at +0xd8, up to 16). The
   game's world set-up (main+0xe35a50) calls it once for Main with its one layer Main_3D_0, and once for UI_3D. Every
   layer in the list gets its draw steps, its camera's index and a view of the ModelScene made for that many views.
   Only for a split-screen start (LICHII_COOP_LOCAL_SPLIT=2..4) the module, at phase 0 for scene 0 with one layer,
   makes the other players' layers (the game's maker main+0x1174620, ids 1-3) and adds them to the list; every other
   call runs untouched. The module may call() game functions with this wrap's ctx (the game's context at the entry:
   nothing of the caller lives below its sp). */
#define HOS_COOP_WRAP_LOCAL_LAYERS 34u

#endif
