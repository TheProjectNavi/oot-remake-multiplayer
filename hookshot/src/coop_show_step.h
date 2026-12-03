// SPDX-License-Identifier: GPL-3.0-or-later
// Row 379 (one-frame flash): how our panes are shown and hidden, shared by the party HUD (coop_party_hud.cpp), the
// map icons (coop_map_icons.cpp), the name tags (coop_native_tags.cpp FadeShow) and the pause menu's - page
// (coop_pause_tab_module.cpp: the Players rows' hearts, lines, title, note, help, column, buttons).
//
// The game's layout calc (main+0x1526240) skips a hidden pane and everything under it, and our frame hook runs after
// that calc and before the draw (docs/native-puppets.md). So a pane shown in the hook is drawn that frame with what its
// LAST visible calc left (place, size, animation, alpha). A pane therefore never goes from shown straight to hidden:
// its own alpha goes to 0 first while it is still visible (the calc keeps alpha 0), and it is hidden at the next step.
// Shown again, its one stale frame is that alpha 0 (nothing drawn); the next calc has its new place and alpha.
// `shown`: -1 unknown, 0 hidden, 1 shown, 2 fading (visible, own alpha 0, hidden at the next step).
#pragma once

#include <cmath>
#include <optional>

namespace CoopShowStep {

enum class ShowStep { kNone, kShow, kFadeOut, kHide };

inline ShowStep NextShow(int shown, bool want) {
    if (want) return shown == 1 ? ShowStep::kNone : ShowStep::kShow;   // (2: still visible, shown again at once)
    if (shown == 0) return ShowStep::kNone;
    return shown == 2 ? ShowStep::kHide : ShowStep::kFadeOut;          // (-1 too: it may be visible)
}

// One pane's fade state for Step.
struct Fade {
    int shown = -1;      // -1 unknown, 0 hidden, 1 shown, 2 fading
    float own = 1.0f;    // its own alpha before the fade, put back once hidden
    bool Fading() const { return shown == 2; }
};

// One show/hide step of a pane through the game's own calls, as NextShow says. `ops` gives:
//   bool shown()            the pane's visible bit (+0xa8 bit 0) now
//   std::optional<float> own()   its own alpha (+0x74), nullopt when unreadable
//   bool alpha(float)       sets its own alpha (main+0x2d8ac0, marked dirty)
//   bool show(bool)         sets its visible bit (the game's call)
// A hide: own alpha 0 while still visible, hidden at the next step (own alpha put back). A pane already hidden (by the
// game too) is not faded. Shown while fading: own alpha back at once. Call it every step until fade.Fading() is false.
template <class Ops>
void Step(Ops& ops, Fade& fade, bool want) {
    switch (NextShow(fade.shown, want)) {
    case ShowStep::kNone:
        return;
    case ShowStep::kShow:
        if (fade.shown == 2) {   // still fading: its own alpha back (and shown, if the game hid it meanwhile)
            if (!ops.alpha(fade.own)) return;
            if (ops.shown() || ops.show(true)) fade.shown = 1;
            return;
        }
        // review-b212-2: never trust the state before it. A fade cut short (its Fade reset mid-fade: a page or
        // screen forgotten, a step skipped) left the pane at own alpha 0; shown as it is, it would stay unseen for
        // good. Its alpha back first (the one before the fade, else 1). Safe for the stale frame: that frame is drawn
        // from the last calc, which had alpha 0, whatever is written now.
        if (const std::optional<float> now = ops.own(); now && *now == 0.0f) {
            ops.alpha(fade.own > 0.0f && std::isfinite(fade.own) ? fade.own : 1.0f);
        }
        if (ops.show(true)) fade.shown = 1;
        return;
    case ShowStep::kFadeOut: {
        if (!ops.shown()) {   // hidden already (by the game, or never shown): nothing lit to fade
            fade.shown = 0;
            return;
        }
        const std::optional<float> own = ops.own();
        if (own && std::isfinite(*own) && *own > 0.0f && ops.alpha(0.0f)) {
            fade.own = *own;
            fade.shown = 2;
            return;
        }
        if (ops.show(false)) fade.shown = 0;   // (its own alpha 0 already, or not set: hidden at once)
        return;
    }
    case ShowStep::kHide:
        ops.show(false);
        ops.alpha(fade.own);   // (hidden: no calc keeps it until the next show, whose stale frame is the stored 0)
        fade.shown = 0;
        return;
    }
}

}  // namespace CoopShowStep
