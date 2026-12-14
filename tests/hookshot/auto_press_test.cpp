// SPDX-License-Identifier: GPL-3.0-or-later
// Co-op's presses for the player on the game's menu (hookshot/src/coop_auto_press.h).
#include <doctest/doctest.h>

#include <cstdint>

#include "coop_auto_press.h"

using namespace CoopAutoPress;

TEST_CASE("auto press: the player's input is held for the whole run, and only then") {
    CHECK_FALSE(Running(0, 5000));            // (no presses)
    CHECK(Running(1000, 1000));               // (from their first ms)
    CHECK(Running(1000, 1000 + kAtMs[0]));    // (a pulse)
    CHECK(Running(1000, 1000 + 1500));        // (between pulses: a hover or click then moved the focus)
    CHECK(Running(1000, 1000 + kEndMs - 1));
    CHECK_FALSE(Running(1000, 1000 + kEndMs));
    CHECK_FALSE(Running(5000, 4000));         // (a clock before the start: not running)
}

TEST_CASE("auto press: the game gets only the pulses, never the player's buttons") {
    constexpr std::uint64_t kA = 1;
    int pulses = 0;
    std::uint64_t last = 0;
    for (std::uint64_t e = 0; e < kEndMs; ++e) {
        const std::uint64_t pad = Pad(e, kA);
        CHECK((pad == 0 || pad == kA));
        if (pad && !last) ++pulses;
        last = pad;
    }
    CHECK(pulses == static_cast<int>(kAtMs.size()));
    CHECK(Pad(kAtMs[0] - 1, kA) == 0);
    CHECK(Pad(kAtMs[0], kA) == kA);
    CHECK(Pad(kAtMs[0] + kHoldMs, kA) == 0);   // (let go: the next A is a new press)
    for (const std::uint64_t at : kAtMs) CHECK(at + kHoldMs <= kEndMs);   // (every pulse inside the run)
}

// ---- CoopNavLock (coop_nav_lock.h): the one rule every run that presses the game's menu for the player follows ----
#include <string>

#include "coop_nav_lock.h"

TEST_CASE("nav lock: the game gets only the run's buttons and no stick, whatever the player does") {
    for (const std::uint64_t step : {std::uint64_t{0}, std::uint64_t{1}, std::uint64_t{0x400}}) {
        std::int32_t stick[4] = {32767, -32768, 1200, -5};
        CHECK(CoopNavLock::Locked(step, stick) == step);
        for (const std::int32_t s : stick) CHECK(s == 0);
    }
    CHECK(CoopNavLock::Locked(7, nullptr) == 7);   // (no sticks given: no crash)
}

TEST_CASE("nav lock: on with its run, off with its end, presses held are counted once") {
    using CoopNavLock::Edge;
    CoopNavLock::Track t;
    bool held = true;
    CHECK(t.Note(false, 0, 100, &held).kind == Edge::kNone);   // (no run: never on)
    CHECK_FALSE(held);
    CHECK_FALSE(t.Held(100));
    CHECK(t.Note(true, 0x2, 1000, &held).kind == Edge::kOn);   // (B already held as it began: not a press)
    CHECK(held);
    CHECK(t.Held(1000));
    t.Note(true, 0x2 | 0x1, 1016, &held);   // A pressed
    t.Note(true, 0x2 | 0x1, 1032, &held);   // held: still one
    t.Note(true, 0x0, 1048, &held);
    t.Note(true, 0x1 | 0x400, 1064, &held);   // A again and L
    CHECK(held);
    const Edge off = t.Note(false, 0x1, 1080, &held);
    CHECK(off.kind == Edge::kOff);
    CHECK(off.ms == 80);
    CHECK(off.dropped == 3);
    CHECK_FALSE(held);
    CHECK_FALSE(t.Held(1080));   // (the mouse back the same read)
    CHECK(t.Note(false, 0x1, 1096, &held).kind == Edge::kNone);   // (off is said once)
}

TEST_CASE("nav lock: never stuck: the 30 s cap ends it, even with no pad read, a new run locks again") {
    using CoopNavLock::Edge;
    CoopNavLock::Track t;
    bool held = false;
    t.Note(true, 0, 5000, &held);
    CHECK(t.Held(5000 + CoopNavLock::kCapMs));
    CHECK_FALSE(t.Held(5000 + CoopNavLock::kCapMs + 1));   // (no Note since: the mouse is free anyway)
    const Edge cap = t.Note(true, 0x1, 5000 + CoopNavLock::kCapMs + 1, &held);
    CHECK(cap.kind == Edge::kCapped);
    CHECK_FALSE(held);
    CHECK(t.Note(true, 0x1, 5000 + CoopNavLock::kCapMs + 100, &held).kind == Edge::kNone);   // (stays off while it runs)
    CHECK_FALSE(held);
    CHECK(t.Note(false, 0, 40000, &held).kind == Edge::kNone);   // (its end: nothing more to say)
    CHECK(t.Note(true, 0, 41000, &held).kind == Edge::kOn);      // (the next run: on again)
    CHECK(held);
}

TEST_CASE("nav lock: the log lines, and the menu mouse held while any run's lock is on") {
    using CoopNavLock::Edge;
    std::string said;
    const auto log = [&](const std::string& line) { said = line; };
    CHECK_FALSE(CoopNavLock::AnyHeld(1000));
    CHECK(CoopNavLock::Step(CoopNavLock::kToTitle, true, 0, 1000, log));
    CHECK(said == "coop: nav lock: on (to-title)");
    CHECK(CoopNavLock::AnyHeld(1016));
    said.clear();
    CHECK(CoopNavLock::Step(CoopNavLock::kToTitle, true, 0x1, 1016, log));
    CHECK(said.empty());   // (once per run)
    CHECK_FALSE(CoopNavLock::Step(CoopNavLock::kToTitle, false, 0, 1500, log));
    CHECK(said == "coop: nav lock: off after 500 ms, 1 player presses dropped (to-title)");
    CHECK_FALSE(CoopNavLock::AnyHeld(1516));   // (one read after its end: the mouse is the player's)
    for (int r = 0; r < CoopNavLock::kRuns; ++r) {
        const auto run = static_cast<CoopNavLock::Run>(r);
        CHECK(CoopNavLock::Step(run, true, 0, 2000, log));
        CHECK(CoopNavLock::AnyHeld(2000));
        CHECK_FALSE(CoopNavLock::Step(run, false, 0, 2016, log));
        CHECK_FALSE(CoopNavLock::AnyHeld(2016));
    }
}

TEST_CASE("nav lock: the seats are held for the title's load and the way back only, never past the cap") {
    const auto log = [](const std::string&) {};
    CHECK_FALSE(CoopNavLock::SeatsHeld(3000));   // (solo / co-op idle: no run, seats as today)
    for (const auto run : {CoopNavLock::kPlayers, CoopNavLock::kCharacters}) {   // (F6 / the hop: player 1's own)
        CHECK(CoopNavLock::Step(run, true, 0, 3000, log));
        CHECK(CoopNavLock::AnyHeld(3000));
        CHECK_FALSE(CoopNavLock::SeatsHeld(3000));
        CHECK_FALSE(CoopNavLock::Step(run, false, 0, 3016, log));
    }
    for (const auto run : {CoopNavLock::kTitleLoad, CoopNavLock::kToTitle}) {
        CHECK(CoopNavLock::Step(run, true, 0, 4000, log));
        CHECK(CoopNavLock::SeatsHeld(4000));
        CHECK(CoopNavLock::SeatsHeld(4000 + CoopNavLock::kCapMs));
        CHECK_FALSE(CoopNavLock::SeatsHeld(4000 + CoopNavLock::kCapMs + 1));   // (never stuck: no Note since, still off)
        CHECK_FALSE(CoopNavLock::Step(run, false, 0, 4100, log));              // (the run ended: off at the next read)
        CHECK_FALSE(CoopNavLock::SeatsHeld(4100));
    }
}

// The way back to the title (coop_pause_tab_module.cpp OnPad) as it uses the rule: kNoStep (its event-held wait, or not
// running) gives the player the pad; every pressing phase gives the steps only.
TEST_CASE("nav lock: back to the title: an event's wait passes the player's pad, its presses pass none") {
    constexpr std::uint64_t kNoStep = ~0ull, kPlus = 0x400, kPlayerA = 0x1;
    CoopNavLock::Track t;
    const auto read = [&](std::uint64_t steps, std::uint64_t player, std::int32_t* stick, std::uint64_t now) {
        bool held = false;
        t.Note(steps != kNoStep, player, now, &held);
        if (steps == kNoStep) return player;   // (the pad as it came)
        return held ? CoopNavLock::Locked(steps, stick) : steps | player;
    };
    std::int32_t stick[4] = {9000, 9000, 9000, 9000};
    CHECK(read(kNoStep, kPlayerA, stick, 0) == kPlayerA);   // (held: an event runs: a talk waits for the A)
    CHECK(stick[0] == 9000);
    CHECK(read(kPlus, kPlayerA, stick, 100) == kPlus);       // (its taps only)
    CHECK(stick[0] == 0);
    CHECK(read(0, kPlayerA, stick, 200) == 0);               // (between taps: nothing)
    CHECK(t.Held(200));
    CHECK(read(kNoStep, kPlayerA, stick, 300) == kPlayerA);  // (given up or done: the player's at once)
    CHECK_FALSE(t.Held(300));
}
