/* SPDX-License-Identifier: GPL-3.0-or-later
   The lift's action-prompt word on Hookshot (oot-remake-multiplayer row 312; our patch 0062).

   The game's one action-button prompt is set and cleared by the Player step main+0x2e73160 from the action its
   picker gives each frame. Patch 0062 (nx2/coop_copy_prompt.py, the guard patch 0060 put on main+0x2e73d84) reads the
   module's word for every Player that is not another player's copy: CARRIED, our Link is carried by another player
   (no action prompt, as the game's Ruto carry shows none); NONE, the game's own prompt. The module's export
   hos_coop_lift_prompt_word() gives the word; it writes it atomically (lichii/hook/coop_lift_prompt.h) and Hookshot
   reads it with a relaxed atomic load. The word lives as long as the module (never unloaded). Hookshot's
   host/hos_coop_lift_prompt.h is the same file. Plain C. */
#ifndef HOS_COOP_LIFT_PROMPT_H
#define HOS_COOP_LIFT_PROMPT_H

#include <stdint.h>

#define HOS_COOP_LIFT_PROMPT_NONE 0u
#define HOS_COOP_LIFT_PROMPT_CARRIED 1u

typedef const uint32_t *(*hos_coop_lift_prompt_word_fn)(void);   /* the module's lift mode word */

#endif
