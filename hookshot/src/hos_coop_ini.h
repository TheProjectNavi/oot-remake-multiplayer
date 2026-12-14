/* SPDX-License-Identifier: GPL-3.0-or-later
   The co-op settings file a game reads (coop.ini) on Longshot 4 (oot-remake-multiplayer, design-longshot4-install
   appendix A3 (5)). patches-v4 0028 adds this file (Longshot's host/hos_coop_ini.h is the same file as
   hookshot/src/hos_coop_ini.h) and host/coop_bridge.c hos_coop_boot calls it.

   The builder sets LONGSHOT_PROFILE for every game it plays (docs/dev/reference/profiles.md "The profile folder"). Local
   co-op plays two profiles from one game folder (and so one module home), so a profile may carry its own
   <profile>/squadala/coop.ini (the kit writes profileB's): that one first when it is there, else the module home's
   <version>/squadala/coop.ini (hos_coop_home.h). No other fallback. The module reads and writes the chosen file only
   (HosCoopApi.host_sym "hos_coop_ini_path").

   Plain C, no allocation: paths in UTF-8; sep is the separator written ('\\' on Windows, '/' elsewhere). */
#ifndef HOS_COOP_INI_H
#define HOS_COOP_INI_H

#include <stddef.h>
#include <string.h>

#define HOS_COOP_INI_NAME "coop.ini"
#define HOS_COOP_INI_PROFILE_DIR "squadala"

/* profile: LONGSHOT_PROFILE (NULL or "" when not set); home: the module home (hos_coop_home's answer); exists(path): 1
   when path is a file. Writes the chosen coop.ini's path (NUL-terminated) into out, cap bytes; returns its length, or 0
   when there is no home or out is too small (out then holds ""). */
static inline size_t hos_coop_ini_pick(const char *profile, const char *home, char sep, int (*exists)(const char *path),
                                       char *out, size_t cap) {
    if (cap) out[0] = 0;
    if (!home || !*home) return 0;   /* (no module home: no co-op, whatever the profile has) */
    if (profile && *profile && exists) {
        size_t n = strlen(profile);
        while (n > 1 && (profile[n - 1] == '/' || profile[n - 1] == '\\')) --n;   /* (a trailing separator dropped) */
        const size_t len = n + 1 + sizeof HOS_COOP_INI_PROFILE_DIR - 1 + 1 + sizeof HOS_COOP_INI_NAME - 1;
        if (len + 1 <= cap) {
            memcpy(out, profile, n);
            out[n] = sep;
            memcpy(out + n + 1, HOS_COOP_INI_PROFILE_DIR, sizeof HOS_COOP_INI_PROFILE_DIR - 1);
            out[n + sizeof HOS_COOP_INI_PROFILE_DIR] = sep;
            memcpy(out + n + 1 + sizeof HOS_COOP_INI_PROFILE_DIR, HOS_COOP_INI_NAME, sizeof HOS_COOP_INI_NAME);
            if (exists(out)) return len;
        }
        if (cap) out[0] = 0;
    }
    const size_t h = strlen(home);
    const size_t len = h + 1 + sizeof HOS_COOP_INI_NAME - 1;
    if (len + 1 > cap) return 0;
    memcpy(out, home, h);
    out[h] = sep;
    memcpy(out + h + 1, HOS_COOP_INI_NAME, sizeof HOS_COOP_INI_NAME);
    return len;
}

#endif
