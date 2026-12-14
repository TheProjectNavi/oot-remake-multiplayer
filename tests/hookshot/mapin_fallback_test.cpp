// SPDX-License-Identifier: GPL-3.0-or-later
// fix-minimap-save-0140 (hookshot/src/coop_mapin_fallback.h): when the HUD minimap fallback runs the game's own MapIn
// routine. Once per load, only in force, only after 3 s at alpha 0 with the HUD up, never while an event runs, never
// when the game showed the minimap itself.
#include <doctest/doctest.h>

#include "coop_mapin_fallback.h"

#include <cstdint>
#include <limits>

using CoopMapInFallback::Act;
using CoopMapInFallback::Gate;
using CoopMapInFallback::Input;

namespace {
Input Hidden(std::uint64_t now) {
    Input in;
    in.in_force = true;
    in.hud_up = true;
    in.hud_class = true;
    in.readable = true;
    in.own = 0.0f;
    in.now = now;
    return in;
}
}  // namespace

TEST_CASE("mapin fallback: the game's MapIn routine (main+0x33dea80) after 3 s at alpha 0, once") {
    CHECK(CoopMapInFallback::kNotTheHudsMapIn == 0x33dea80);   // (never called: fix-minimap-dodongo-0140)
    Gate g;
    CHECK(g.Step(Hidden(1000)) == Act::none);
    CHECK(g.Step(Hidden(3999)) == Act::none);
    CHECK(g.Step(Hidden(4000)) == Act::play);
    CHECK(g.Done());
    CHECK(g.Step(Hidden(9000)) == Act::none);   // once per load
    g.Reset();
    CHECK_FALSE(g.Done());
    CHECK(g.Step(Hidden(10000)) == Act::none);   // the next load waits again
    CHECK(g.Step(Hidden(13000)) == Act::play);
}

TEST_CASE("mapin fallback: solo, co-op idle and the option off never play (the idle path unchanged)") {
    Gate g;
    for (std::uint64_t t = 0; t < 20000; t += 100) {
        Input in = Hidden(t);
        in.in_force = false;
        CHECK(g.Step(in) == Act::none);
    }
    CHECK_FALSE(g.Done());
}

TEST_CASE("mapin fallback: while an event runs it waits, as the game does (main+0x3287c20)") {
    Gate g;
    Input in = Hidden(1000);
    CHECK(g.Step(in) == Act::none);
    in.now = 5000;
    in.event_runs = true;
    CHECK(g.Step(in) == Act::none);
    CHECK_FALSE(g.Done());
    in.now = 6000;
    in.event_runs = false;
    CHECK(g.Step(in) == Act::play);
}

TEST_CASE("mapin fallback: the game showed the minimap itself (New Game): nothing this load") {
    Gate g;
    Input in = Hidden(1000);
    in.own = 0.5f;
    CHECK(g.Step(in) == Act::none);
    CHECK(g.Done());
    CHECK(g.Step(Hidden(9000)) == Act::none);
}

TEST_CASE("mapin fallback: a menu or the map page restarts the 3 s, another HUD screen too") {
    Gate g;
    CHECK(g.Step(Hidden(1000)) == Act::none);
    Input menu = Hidden(3500);
    menu.hud_up = false;
    CHECK(g.Step(menu) == Act::none);
    CHECK(g.Step(Hidden(3600)) == Act::none);   // the wait starts again here
    CHECK(g.Step(Hidden(6599)) == Act::none);
    CHECK(g.Step(Hidden(6600)) == Act::play);
    Gate h;
    CHECK(h.Step(Hidden(1000)) == Act::none);
    h.Restart();
    CHECK(h.Step(Hidden(3500)) == Act::none);
    CHECK(h.Step(Hidden(6500)) == Act::play);
}

TEST_CASE("mapin fallback: an unreadable pane does nothing") {
    Gate g;
    Input in = Hidden(1000);
    in.readable = false;
    CHECK(g.Step(in) == Act::none);
    in.now = 9000;
    CHECK(g.Step(in) == Act::none);
    CHECK_FALSE(g.Done());
}

TEST_CASE("mapin fallback: another class at the HUD screen's address is never called (#340, review CHANGE 1)") {
    Gate g;
    for (std::uint64_t t = 0; t < 20000; t += 100) {
        Input in = Hidden(t);
        in.hud_class = false;
        CHECK(g.Step(in) == Act::none);
    }
    CHECK_FALSE(g.Done());
    // the HUD's class again: its own 3 s from there
    CHECK(g.Step(Hidden(20000)) == Act::none);
    CHECK(g.Step(Hidden(22999)) == Act::none);
    CHECK(g.Step(Hidden(23000)) == Act::play);
    // the class goes wrong just at the mark: no play, the wait starts again
    Gate h;
    CHECK(h.Step(Hidden(1000)) == Act::none);
    Input other = Hidden(4000);
    other.hud_class = false;
    CHECK(h.Step(other) == Act::none);
    CHECK_FALSE(h.Done());
    CHECK(h.Step(Hidden(4100)) == Act::none);
    CHECK(h.Step(Hidden(7100)) == Act::play);
}

TEST_CASE("mapin fallback: after a long event, 1 s with no event before the play (no double MapIn, review CHANGE 2)") {
    CHECK(CoopMapInFallback::kEventGraceMs == 1000);
    Gate g;
    Input in = Hidden(1000);
    in.event_runs = true;   // an entrance cutscene from the start of the load, longer than the 3 s wait
    for (std::uint64_t t = 1000; t <= 8000; t += 100) {
        in.now = t;
        CHECK(g.Step(in) == Act::none);
    }
    // the event ends at 8100: the game's own arming may play MapIn now; the fallback waits
    CHECK(g.Step(Hidden(8100)) == Act::none);
    CHECK(g.Step(Hidden(8500)) == Act::none);
    CHECK(g.Step(Hidden(8999)) == Act::none);
    CHECK(g.Step(Hidden(9000)) == Act::play);
    // the game played MapIn itself in the grace: nothing
    Gate h;
    Input e = Hidden(1000);
    e.event_runs = true;
    e.now = 5000;
    CHECK(h.Step(e) == Act::none);
    CHECK(h.Step(Hidden(5100)) == Act::none);
    Input shown = Hidden(5200);
    shown.own = 0.3f;
    CHECK(h.Step(shown) == Act::none);
    CHECK(h.Done());
    CHECK(h.Step(Hidden(9000)) == Act::none);
    // a short event inside the wait also holds the play 1 s past its end
    Gate k;
    CHECK(k.Step(Hidden(1000)) == Act::none);
    Input s = Hidden(3800);
    s.event_runs = true;
    CHECK(k.Step(s) == Act::none);
    CHECK(k.Step(Hidden(4000)) == Act::none);
    CHECK(k.Step(Hidden(4799)) == Act::none);
    CHECK(k.Step(Hidden(4800)) == Act::play);
}

TEST_CASE("mapin fallback: no event at all plays at the 3 s mark (no grace)") {
    Gate g;
    CHECK(g.Step(Hidden(1000)) == Act::none);
    CHECK(g.Step(Hidden(4000)) == Act::play);
}

// fix-crash-dodongo-0140: the play is never run on Frame's thread; the HUD screen's own update takes the ask once.
TEST_CASE("mapin fallback: the hand-off to the HUD screen's update") {
    using CoopMapInFallback::Handoff;
    using CoopMapInFallback::kAskMs;
    CHECK(kAskMs == 1000);
    Handoff h;
    CHECK_FALSE(h.Pending());
    CHECK_FALSE(h.Take(0x1000, 5));                // nothing asked: no update plays
    h.Ask(0x1000, 100);
    CHECK(h.Pending());
    CHECK_FALSE(h.Take(0x2000, 101));              // another screen's update: not that one
    CHECK(h.Pending());
    CHECK(h.Take(0x1000, 116));                     // the HUD's next update plays it
    CHECK_FALSE(h.Pending());
    CHECK_FALSE(h.Take(0x1000, 133));              // once
    h.Ask(0x1000, 200);
    CHECK_FALSE(h.Take(0x1000, 200 + kAskMs + 1));  // the HUD did not update for a second: dropped, not played late
    CHECK_FALSE(h.Pending());
    CHECK(h.Take(0x1000, 300) == false);
    h.Ask(0x1000, 400);
    h.Drop();                                       // a load: the ask of the old screen is gone
    CHECK_FALSE(h.Pending());
    CHECK_FALSE(h.Take(0x1000, 401));
    h.Ask(0x1000, 500);
    CHECK(h.Take(0x1000, 500 + kAskMs));            // (at the limit: still taken)
}

// fix-minimap-load-0141: nothing is forced (a load with no minimap until an entrance cutscene looks the same as one the
// game never shows); only a never-drawn N_InOut_00 (own above 0, drawn 0) is repaired, through the game's setter.
TEST_CASE("mapin fallback: the HUD's update is handed the pane to repair (fix-minimap-load-0141)") {
    using CoopMapInFallback::Handoff;
    CHECK(CoopMapInFallback::kOwnAlphaSetter == 0x2d8ac0);
    CHECK(CoopMapInFallback::kOwnAlphaSetter != CoopMapInFallback::kNotTheHudsMapIn);
    CHECK(CoopMapInFallback::kDirtyAlphaBit == 0x20);
    Handoff h;
    h.Ask(0x1000, 100, 0xabc0);
    CHECK_FALSE(h.Take(0x2000, 110));
    CHECK(h.Take(0x1000, 110));
    CHECK(h.Pane() == 0xabc0);
}

TEST_CASE("mapin fallback: the repair's setter calls never show a minimap the game has not (fix-minimap-load-0141)") {
    using CoopMapInFallback::PlanFor;
    auto r = PlanFor(1.0f, 0.0f);   // own 1 never drawn (an old raw write): 0 then 1, the first marks it dirty
    CHECK(r.n == 2);
    CHECK(r.alpha[0] == 0.0f);
    CHECK(r.alpha[1] == 1.0f);
    CHECK(PlanFor(1.0f, 1.0f).n == 0);   // drawn: nothing
    CHECK(PlanFor(0.4f, 0.4f).n == 0);   // the game's own fade: nothing
    CHECK(PlanFor(0.0f, 0.0f).n == 0);   // own 0: the game has no minimap here (yet): never forced
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(PlanFor(nan, 0.0f).n == 0);
    CHECK(PlanFor(1.0f, nan).n == 0);
}
