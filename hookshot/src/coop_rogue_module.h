// SPDX-License-Identifier: GPL-3.0-or-later
//
// Trial of Courage, the module's glue (reports/design-rogue-core.md, phase P0: kit proof). Hidden: only with
// LICHII_COOP_TRIAL_DEV=1, no menu row; without it nothing here runs and every chat line goes on as before.
//
// Dev chat commands (solo, P0):
//   /trial kit            our autosave asked (<= 6 s), the story slot hashed into its marker, the game to its title,
//                         the trial folder emptied and the run file (the story slot + the kit) written, THEN mounted,
//                         Continue pressed; 60 frames after the load: "rogue: run file in: <n> kit values, hearts <h>".
//   /trial arena [scene]  the game's map change to the arena (BarinadeStage unless named), its first start point;
//                         "rogue: arena <scene> age <child|adult> in".
//   /trial back           the game to its title, the story folder mounted again, the story slot hashed and compared:
//                         "rogue: kit restored <n> files, <d> differ"; the marker deleted; Continue pressed.
#pragma once

#include <string>

namespace CoopRogueModule {

// LICHII_COOP_TRIAL_DEV=1 (read once).
bool DevOn();
// The chat box's line (any thread): true when it was a /trial command, then done here and not sent as chat.
// Always false without the dev switch.
bool OnChat(const std::string& text);
// Each game frame (Hookshot's frame site), also with no session. Nothing to do: returns at once.
void Frame();

}  // namespace CoopRogueModule
