/* SPDX-License-Identifier: GPL-3.0-or-later
   (oot-remake-multiplayer's patch 0093 / patches-v4 0054, coop-binding-read; design-form-buttons-0143 phase 4) The
   player's controls as Longshot has them, read only, for the co-op module's Mods > Enemy forms > Forms button help: which
   key and gamepad input press each stick, whether Sprint's row is on and what Sprint's layout moved. Longshot 3 exports
   it from the exe (host/nn_hid.c, over hos_binding); Longshot 4 hands it through HosCoopApi.host_sym (host/coop_bridge.c,
   over game_binding and game_binds_read). The module finds it by name (hookshot/src/coop_host_sym.h) and shows its fixed
   help when the game has none. The same file is hookshot/src/hos_coop_binding.h. */
#pragma once

/* set: HOS_COOP_BIND_PAD: control `button`'s gamepad input in `slot` (0 or 1): a HOS_PAD_* position, -1 none;
   HOS_COOP_BIND_KEY: its key, a Windows virtual-key code, 0 none. `button`: the Switch's (HOS_SW_*: B 1, the left stick's
   press 4, the right stick's 5), then HOS_KEY_* (Sprint 31). HOS_COOP_BIND_SPRINT_AUTO: what Sprint's layout moved
   (HOS_SPRINT_AUTO_*: bit 2, B's key went from Shift to V); HOS_COOP_BIND_SPRINT_ON: 1 while Longshot's Sprint row is on
   (button and slot unused). Anything else: -1 for a gamepad input, else 0. Any thread. */
enum { HOS_COOP_BIND_PAD = 0, HOS_COOP_BIND_KEY = 1, HOS_COOP_BIND_SPRINT_AUTO = 2, HOS_COOP_BIND_SPRINT_ON = 3 };
enum { HOS_COOP_BIND_SW_B = 1, HOS_COOP_BIND_SW_LS = 4, HOS_COOP_BIND_SW_RS = 5, HOS_COOP_BIND_SPRINT = 31 };
enum { HOS_COOP_BIND_PAD_LSTICK = 7, HOS_COOP_BIND_PAD_RSTICK = 8, HOS_COOP_BIND_AUTO_B = 2 };

#ifdef __cplusplus
extern "C" {
#endif
typedef int (*hos_coop_binding_fn)(int set, int button, int slot);
int hos_coop_binding(int set, int button, int slot);
#ifdef __cplusplus
}
#endif
