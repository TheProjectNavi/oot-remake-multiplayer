// SPDX-License-Identifier: GPL-3.0-or-later
// fix-minimap-save-0140: when the HUD minimap's MapIn is played by the fallback (coop_map_page.cpp MapInFallback).
// Pure logic, unit-tested (tests/hookshot/mapin_fallback_test.cpp).
//
// The game shows the HUD minimap by playing UIMapMenuScreen's MapIn with main+0x33dea80 (x0 = the screen): MapIn
// (+0x2b0) played forward at speed 1, its frame count kept at +0x2e4, the screen's vtable +0x28 called with 2. It is
// run only from main+0x3287c20, once main+0x328a760 has armed it (byte +0x672 of its object) and while no event runs
// ([[main+0x4e94840]+0x68] null). The arming is done by main+0xe73910 (a UI screen's state 2). On the owner's Continue
// loads in co-op with "World never pauses" the arming never comes (owner test 0140-13: event session 0x0 at the 3 s
// mark, N_InOut_00 still at own alpha 0), while a New Game plays MapIn. The fallback before this (2f51fbc6a) only
// stopped MapIn at its last frame and wrote N_InOut_00's alpha: the game set that alpha back to 0 (game 1 probe #2)
// or the pane was never drawn (game 2), so no minimap. Now the fallback runs the game's own MapIn routine, as
// main+0x3287c20 would once armed, under the same rule: only while no event runs.
#pragma once

#include <atomic>
#include <cstdint>

namespace CoopMapInFallback {

// fix-minimap-dodongo-0140: main+0x33dea80 is NEVER called on the HUD screen any more, on any thread. It is not the
// HUD's routine: its object keeps floats at +0x2e0/+0x2e4 (main+0x33de834..0x33de8b4), the HUD screen an anim pointer
// at +0x2e0 (main+0xf70d84). Its store of MapIn's frame count to +0x2e4 (6.0f = 0x40c00000) broke that pointer's high
// half; the HUD's dungeon map set-up (mode 2: main+0x33e222c -> main+0xb28380 -> main+0xf70d60) then crashed in
// main+0x2d2d90 (owner 0140-14, Dodongo's Cavern, both games: x0 0x40c000008cfd4630, x20 the HUD screen).
// fix-minimap-load-0141: Act::play now means only "logged": N_InOut_00 is left as the game has it (a load with no
// minimap until an entrance cutscene looks the same). The Handoff carries only the repair (PlanFor).
constexpr std::uint64_t kNotTheHudsMapIn = 0x33dea80;   // main+: named only for the tests; never called
// fix-minimap-load-0141: a pane's drawn alpha (+0x78) is written only by the layout's alpha calc, which runs for a pane
// only while its dirty word (pane+0) has bit 5. The game's own-alpha setter main+0x2d8ac0 (x0 pane, s0 alpha) is the
// one place that sets it: if [pane+0x74] == alpha it returns; else it stores the alpha and, if [pane+4] has bit 5 and
// [pane+0] has not, ORs bit 5 into [pane+0] and tail-calls main+0x15257d0 (dump c_016.cpp f_71002d8ac0). The fallback
// wrote +0x74 raw before: never drawn (+0x78 stayed 0), and the game's own later MapIn found "no change" and never
// marked it dirty either (owner 12-10, Dodongo's Cavern reloads). Every own-alpha change goes through the setter now,
// on the HUD screen's own update (Handoff), never a raw write.
constexpr std::uint64_t kOwnAlphaSetter = 0x2d8ac0;
constexpr std::uint32_t kDirtyAlphaBit = 0x20;   // pane+0 (dirty) and pane+4 (the bit's enable), as the setter reads them

// The repair asked of the HUD's update: N_InOut_00 own above 0 but drawn 0 for 3 s (a raw write of an older dll left it
// so): the setter with 0 then 1, the first changes the value so it marks the pane dirty. Nothing when it is drawn, its
// own alpha is 0 (the game has no minimap there yet: never forced) or a read is not a number.
struct Plan {
    int n = 0;
    float alpha[2] = {};
};
inline Plan PlanFor(float own, float drawn) {
    Plan p;
    if (own != own || drawn != drawn) return p;   // (NaN)
    if (own > 0.0f && drawn <= 0.0f) p.n = 2, p.alpha[0] = 0.0f, p.alpha[1] = 1.0f;
    return p;
}
constexpr std::uint64_t kWaitMs = 3000;           // N_InOut_00 at own alpha 0 this long after the load
constexpr std::uint64_t kLookMs = 1000;           // the look after the play
constexpr std::uint64_t kEventGraceMs = 1000;     // no event this long after one before the play (review CHANGE 2)

struct Input {
    bool in_force = false;     // "World never pauses" in force (a session): else nothing (solo, co-op idle, option off)
    bool hud_up = false;       // the HUD runs, no menu, no map page, the minimap was found
    bool hud_class = false;    // the HUD screen's vtable is UIMapMenuScreen's (main+kHudVtable): the game casts it
                               // before main+0x33dea80; patch 0018 knows a screen by its address alone (#340)
    bool readable = false;     // N_InOut_00's own alpha was read (finite)
    float own = 0.0f;          // N_InOut_00's own alpha
    bool event_runs = false;   // the game's event session is set: the game would not play MapIn now
    std::uint64_t now = 0;     // ms
};

enum class Act { none, play };

class Gate {
public:
    // Once per frame. Act::play at most once per load (Reset at each load / new HUD screen).
    Act Step(const Input& in) {
        if (done_ || !in.in_force) return Act::none;
        if (!in.hud_up || !in.hud_class) {   // (another class at the HUD's address: not our screen)
            zero_since_ = 0;
            return Act::none;
        }
        if (!in.readable) return Act::none;
        if (in.own > 0.0f) {   // (the game showed it itself: nothing to do this load)
            done_ = true;
            return Act::none;
        }
        if (zero_since_ == 0) zero_since_ = in.now;
        if (in.event_runs) {   // (as the game: MapIn waits for the event's end)
            event_seen_ = true;
            event_last_ = in.now;
            return Act::none;
        }
        if (in.now - zero_since_ < kWaitMs) return Act::none;
        // After an event the game's own arming may play MapIn a few frames later (an entrance cutscene on a load):
        // wait kEventGraceMs with no event, so MapIn is not played twice (a restarted fade, a second vtable+0x28(2)).
        if (event_seen_ && in.now - event_last_ < kEventGraceMs) return Act::none;
        done_ = true;
        return Act::play;
    }
    void Reset() { *this = Gate{}; }
    void Restart() { zero_since_ = 0; }   // (another HUD screen: its own wait)
    bool Done() const { return done_; }
    std::uint64_t ZeroSince() const { return zero_since_; }

private:
    bool done_ = false;
    std::uint64_t zero_since_ = 0;
    bool event_seen_ = false;
    std::uint64_t event_last_ = 0;   // ms: the last frame an event ran
};

// fix-crash-dodongo-0140: the play is handed to the HUD screen's own update. main+0x33dea80 plays MapIn with
// main+0x2ce030, which unlinks and relinks the animation in its layout's list of playing animations ([[anim+0x18]+0x28]
// +0x78). The HUD's own update walks and relinks that list on its thread (ModuleSystemWorker*, e.g. main+0x2d2d90 from
// the HUD update main+0x33e12c0). Run from Frame's thread (sead::MainThread) the two raced: the list broke and the HUD's
// next update read through a bad link (owner test 0140-14, Dodongo's Cavern: both games, 0xc0000005 on
// ModuleSystemWorker1, x20 = the HUD screen, right after the fallback's play). The game plays MapIn only from its HUD
// update (main+0x3287c20); so does the fallback now. Frame's thread asks (Ask), the HUD screen's update takes it (Take)
// and plays there. An ask not taken in kAskMs (the HUD does not update: a menu, a load) is dropped.
constexpr std::uint64_t kAskMs = 1000;

class Handoff {
public:
    // Frame's thread: the HUD screen at `screen` should repair its pane `pane` (N_InOut_00 found in it).
    void Ask(std::uint64_t screen, std::uint64_t now, std::uint64_t pane = 0) {
        at_.store(now, std::memory_order_relaxed);
        pane_.store(pane, std::memory_order_relaxed);
        screen_.store(screen, std::memory_order_release);
    }
    // (read after a Take that returned true; the release store of the screen orders it)
    std::uint64_t Pane() const { return pane_.load(std::memory_order_relaxed); }
    // Frame's thread: a load or the title: nothing asked any more.
    void Drop() { screen_.store(0, std::memory_order_release); }
    bool Pending() const { return screen_.load(std::memory_order_acquire) != 0; }
    // The update of the screen at `screen` (its own thread): true once, for the screen asked, within kAskMs.
    bool Take(std::uint64_t screen, std::uint64_t now) {
        std::uint64_t want = screen_.load(std::memory_order_acquire);
        if (want == 0 || want != screen) return false;
        if (!screen_.compare_exchange_strong(want, 0, std::memory_order_acq_rel)) return false;
        const std::uint64_t at = at_.load(std::memory_order_relaxed);
        return now >= at && now - at <= kAskMs;
    }

private:
    std::atomic<std::uint64_t> screen_{0};
    std::atomic<std::uint64_t> at_{0};
    std::atomic<std::uint64_t> pane_{0};
};

}  // namespace CoopMapInFallback
