/* SPDX-License-Identifier: GPL-3.0-or-later
   The game's pause of one actor, on Hookshot (oot-remake-multiplayer, design-pause-run-v2: in a session with the
   host's "World runs" option, an event stops only its own cast; the actors that are not in it keep running).

   Two wrapped game functions more in the one wrap table (patch 0005's nx2/coop_world_wraps.py WRAPS; the ids are in
   the one wrap space of hos_coop_world.h). Patch 0067 adds their rows and this file (Hookshot's
   host/hos_coop_event_pause.h is the same file). The module's hos_coop_wrap gets them; Hookshot announces them in
   HOS_COOP_WORLD_HELLO's bits only when the functions' first words match. The rows:
     (43, 0xa6740, (0xd503237f, 0xa9bc7bfd, 0xa9015ff8, 0xa90257f6, 0xa9034ff4, 0x910003fd)),
     (44, 0xa66a0, (0xb9403008, 0x52800029, 0x1ac12129, 0x0a482928, 0x7200151f, 0x54000401)),
   Plain C. */
#ifndef HOS_COOP_EVENT_PAUSE_H
#define HOS_COOP_EVENT_PAUSE_H

/* main+0xa6740 (f_800c6740): pause one actor (x0 the actor, w1 the pause kind 0-5). State (+0x2c) 2..6 only; sets
   bit (kind + 10) of +0x30 by cas, queues the actor to its manager on its first pause bit (main+0xb3db0), calls its
   vtable +0x100 ("on pause", kind); returns 0 when the bit was already held (nothing written). The event manager's
   non-member walk (main+0xf46e20) pauses every actor in no event with kind 0 here (call at main+0xf47184). For an
   actor in no event, kind 0, in a session with the option in force (no scene load, no kept event), the module skips
   the call at phase 0 (return 1) and answers 0 at phase 1: the function's own "held" answer, nothing written. The
   un-pause (main+0x3f2e10) returns at once on a clear bit, so the event's release of that actor does nothing. Every
   other call: one atomic read, and the game's function runs. */
#define HOS_COOP_WRAP_EVENT_PAUSE 43u
/* main+0xa66a0 (f_800c66a0): its quick form (same arguments). An actor in state 4 whose component asks for it gets a
   deferred request (3 | kind << 2 in the low 6 bits of +0x4ac, applied by the actor manager later); else it falls
   into main+0xa6740. Wrapped too, so a refused pause is never posted as a deferred request. */
#define HOS_COOP_WRAP_EVENT_PAUSE_QUICK 44u

#endif
