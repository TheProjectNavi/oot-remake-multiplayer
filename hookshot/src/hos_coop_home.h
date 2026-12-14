/* SPDX-License-Identifier: GPL-3.0-or-later
   The co-op module's one home on Longshot 4 (oot-remake-multiplayer, design-longshot4-install section 3). patches-v4
   0027 adds this file (Longshot's host/hos_coop_home.h is the same file) and host/coop_bridge.c hos_coop_boot calls it.

   The builder plays a profile's game from <version>/builds/<name>/ (docs/dev/reference/build.md "Play: the version
   folder and the profile"): builds/default, or builds/<stamp> for a profile with accepted code mods, a NEW folder the
   builder makes on a Mods-tab restart (profiles.md "The build: the mods stamp"). A module copied beside one game folder
   would silently be missing in the next, so the module, coop.ini and the kit's files live in <version>/squadala/
   (the kit's scripts/longshot-install.ps1 Install-SquadalaModule), two folders above the game program, whichever
   game folder plays. A game not in a builds/<name>/ folder (a developer's game folder) has no home: no co-op.

   Plain C, no allocation: the path in UTF-8, either separator (the one before "builds" is the one written). */
#ifndef HOS_COOP_HOME_H
#define HOS_COOP_HOME_H

#include <stddef.h>
#include <string.h>

#define HOS_COOP_HOME_NAME "squadala"

/* exe: the game program's full path. Writes "<version><sep>squadala" (NUL-terminated) into out, cap bytes; returns
   its length, or 0 when exe is not <version>/builds/<name>/<program> or out is too small (out then holds ""). */
static inline size_t hos_coop_home(const char *exe, char *out, size_t cap) {
    if (cap) out[0] = 0;
    if (!exe) return 0;
    size_t seps[3];
    int found = 0;
    for (size_t n = strlen(exe); n > 0 && found < 3;) {
        --n;
        if (exe[n] == '/' || exe[n] == '\\') seps[found++] = n;
    }
    if (found < 3) return 0;
    /* seps[0]: before the program, seps[1]: before <name>, seps[2]: before "builds" */
    if (seps[1] - seps[2] - 1 != 6 || memcmp(exe + seps[2] + 1, "builds", 6) != 0) return 0;
    if (seps[0] - seps[1] - 1 == 0 || seps[2] == 0) return 0;
    const size_t len = seps[2] + 1 + sizeof HOS_COOP_HOME_NAME - 1;
    if (len + 1 > cap) return 0;
    memcpy(out, exe, seps[2] + 1);
    memcpy(out + seps[2] + 1, HOS_COOP_HOME_NAME, sizeof HOS_COOP_HOME_NAME);
    return len;
}

#endif
