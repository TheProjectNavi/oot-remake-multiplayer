/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's PlayerCamera switcher, on Hookshot (oot-remake-multiplayer, docs/play-online.md "Down but not out": a
   downed Link gets the game's low Crawl view, and the camera does not shake).

   One wrapped game function more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the id is in the
   one wrap space of hos_coop_world.h). Patch 0064 adds its row and this file (Hookshot's host/hos_coop_crawl_camera.h
   is the same file). The module's hos_coop_wrap gets it; Hookshot announces it in HOS_COOP_WORLD_HELLO's bits. The row:
     (41, 0x27bf960, (0xd503237f, 0xd10683ff, 0x6d1133ed, 0x6d122beb, 0x6d1323e9, 0xa9147bfd)),
   Plain C. */
#ifndef HOS_COOP_CRAWL_CAMERA_H
#define HOS_COOP_CRAWL_CAMERA_H

/* main+0x27bf960: ExecutePlayerCameraSwitcher's update (x0 the node; slot 30 of its vtable). Its owner's camera state
   is [[[[[x0+8]+8]+0x1f0]+0x270]+0x360] (x21 / x22); at main+0x27bfba8 it reads that state's u64 flags at +0x7d0 and
   picks camera type 4, 'Crawl', while bit 20 is set (after bits 12, 29 and 19). The game rebuilds that word every
   frame, so the module's bit, written from its present thread, was in the word at the switcher's read in some frames
   and not in others: the view flipped between Crawl and the normal camera every frame or two while a player was down
   (owner-final3: "the camera shakes like crazy"; 2618 of 2619 frames found the bit cleared again). At phase 0, for the
   PlayerCamera whose word the module wants (its own downed Link's), the module sets bit 20 in that word on the game's
   thread, right before the switcher reads it; the game's function always runs. Every other call: one load. */
#define HOS_COOP_WRAP_CRAWL_CAMERA 41u

#endif
