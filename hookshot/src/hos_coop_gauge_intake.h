/* SPDX-License-Identifier: GPL-3.0-or-later
   The heart gauge's intake of Link's life on Hookshot (oot-remake-multiplayer, reports/design-fix-496.md G1, row 496: a
   form's hits showed no heart loss; our patch 0074).

   The heart gauge of the HUD keeps its own words (+1876 life, +1884 max, +1872 / +1880 their shown floats) and takes
   PlayerStatus.Life (hash 0x31ab5580) and MaxLife (0xfbe01da1) in from the game data at two places: its own per-frame
   update main+0x17de20 (a virtual; it writes the pair in whenever it differs from its words, then drains or refills the
   shown life from there) and the refresh main+0x33bc100 (a heart pickup, a fairy, co-op's Refresher). Patch 0074's
   lift-time hooks (nx2/coop_gauge_lift.py) hand the pair, just read, to the module through the world hook (patch 0005,
   hos_coop_world.h, events 17 and 18) before the gauge uses it; the module may change both: while an enemy form is on
   it hands in the form's life and max, so the game's own gauge code draws, drains and flashes the form's hearts. The
   sites, in main of
   e0f3ccfaf50065ae (words checked):
   - main+0x17dfdc (ldrh w10, [x19, #0x780]: the merge point of the update's two lookup paths; w8 = Life, w9 = MaxLife)
   - main+0x33bc168 (add x21, x21, #0xe28: the refresh after both reads returned 1; Life at [x29+28], MaxLife at [x29+24])
   - main+0x33bc1a0 (mov w9, #0x3b49: the refresh's fill path after its own reread of MaxLife into [x29+24])
   Only the numbers live here; the hook text in the patch uses them as plain numbers (tests/hookshot/module_test.cpp
   checks they agree). Hookshot's host/hos_coop_gauge_intake.h is the same file. Plain C. */
#ifndef HOS_COOP_GAUGE_INTAKE_H
#define HOS_COOP_GAUGE_INTAKE_H
#include "hos_coop_world.h"

/* The heart gauge took Link's pair in: a = the address of an int32 holding the life, b = of one holding the max (our
   C's, in hookshot.exe's memory), on the game thread that runs the HUD. The module may write both; it answers 1.
   17: from the per-frame update (site main+0x17dfdc); only this one turns the module's form gauge on.
   18: from the refresh (sites main+0x33bc168, main+0x33bc1a0); answered the same, never turns it on (hooked alone it
   would bring row 475's refill loop back). */
#define HOS_COOP_WORLD_GAUGE_INTAKE 17u
#define HOS_COOP_WORLD_GAUGE_REFRESH_INTAKE 18u

#if HOS_COOP_WORLD_GAUGE_INTAKE < HOS_COOP_WORLD_NEXT_FIRST || HOS_COOP_WORLD_GAUGE_REFRESH_INTAKE > HOS_COOP_WORLD_NEXT_LAST
#error "hos_coop_gauge_intake.h: the gauge intake's event numbers are outside their range (hos_coop_world.h)"
#endif

#endif
