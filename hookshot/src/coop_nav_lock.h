// SPDX-License-Identifier: GPL-3.0-or-later
// Co-op's runs that press the game's menu buttons for the player (one rule for all of them, so a new run cannot forget
// it): the title's Continue / newest save / Load after a join (coop_title.cpp OnPad, CoopAutoPress), the way back to
// the title (coop_pause_tab_module.cpp ToTitleStep), F6/F1's run to our - menu tabs (CoopPlayersOpen) and the hop to
// the Characters tab (CharactersHop). While one runs the game gets only the run's own buttons: the player's buttons,
// keys (they come as pad bits), both sticks and Longshot's menu mouse (hos_coop_menu_mouse_held, patch 0030) do
// nothing in the game. The lock ends with its run's end or give-up, and never lasts past kCapMs of the game's clock
// (then the player has everything again, logged), so it can never be stuck on.
//
// Logic only (tests/hookshot/auto_press_test.cpp). Each run's owner calls Note() at every pad read of its own thread;
// Held() / AnyHeld() any thread.
#pragma once

#include <atomic>
#include <bitset>
#include <cstdint>
#include <string>

namespace CoopNavLock {

enum Run : int { kTitleLoad = 0, kToTitle = 1, kPlayers = 2, kCharacters = 3, kRuns = 4 };
inline constexpr const char* kRunNames[kRuns] = {"title-load", "to-title", "players", "characters"};
inline constexpr std::uint64_t kCapMs = 30000;   // (a lock older than this, game clock: off)

// The rule: the game gets the run's own buttons (step) only, and no stick at all.
inline std::uint64_t Locked(std::uint64_t step, std::int32_t* stick) {
    if (stick != nullptr) stick[0] = stick[1] = stick[2] = stick[3] = 0;
    return step;
}

// What changed at a Note, for the log (Line).
struct Edge {
    enum Kind { kNone, kOn, kOff, kCapped } kind = kNone;
    std::uint64_t ms = 0;        // (kOff / kCapped: how long it held)
    std::uint32_t dropped = 0;   // (kOff / kCapped: the player's presses the game did not get)
};

// One run's lock.
class Track {
public:
    // At each pad read of the run's thread: on while the run presses (or is about to, certain); player: the player's
    // own buttons this read. *held: the player's input is held now (false once capped, until the run ends).
    Edge Note(bool on, std::uint64_t player, std::uint64_t now_ms, bool* held) {
        Edge e;
        if (held != nullptr) *held = false;
        const std::uint64_t s = since_.load();
        if (!on) {
            capped_ = false;
            if (s == 0) return e;
            since_ = 0;
            e.kind = Edge::kOff, e.ms = Age(s, now_ms), e.dropped = dropped_;
            return e;
        }
        if (capped_) return e;
        if (s == 0) {
            since_ = now_ms + 1;            // (+1: a clock at 0 is still on)
            dropped_ = 0, last_ = player;   // (a button already held when it began is not a press)
            if (held != nullptr) *held = true;
            e.kind = Edge::kOn;
            return e;
        }
        if (Age(s, now_ms) > kCapMs) {
            since_ = 0, capped_ = true;
            e.kind = Edge::kCapped, e.ms = Age(s, now_ms), e.dropped = dropped_;
            return e;
        }
        dropped_ += static_cast<std::uint32_t>(std::bitset<64>(player & ~last_).count());
        last_ = player;
        if (held != nullptr) *held = true;
        return e;
    }
    // Any thread (the menu mouse): the lock is on now (never past the cap, even with no Note since).
    bool Held(std::uint64_t now_ms) const {
        const std::uint64_t s = since_.load();
        return s != 0 && Age(s, now_ms) <= kCapMs;
    }

private:
    static std::uint64_t Age(std::uint64_t since_plus1, std::uint64_t now_ms) {
        const std::uint64_t t0 = since_plus1 - 1;
        return now_ms > t0 ? now_ms - t0 : 0;
    }
    std::atomic<std::uint64_t> since_{0};   // (game clock ms + 1; 0: off)
    std::atomic<bool> capped_{false};
    std::uint64_t last_ = 0;
    std::uint32_t dropped_ = 0;
};

// The module's locks, one per run.
inline Track g_tracks[kRuns];

inline Track& Of(Run r) {
    return g_tracks[r];
}

// Longshot's menu mouse is held (hos_coop_menu_mouse_held) while any run's lock is on.
inline bool AnyHeld(std::uint64_t now_ms) {
    for (const Track& t : g_tracks) {
        if (t.Held(now_ms)) return true;
    }
    return false;
}

// The local co-op seats' pads (Npad No.2-4, Longshot patch 0091 / patches-v4 0053 via hos_coop_seats_held) are held
// only for the whole-game runs: the title's load after a join and the way back to the title. F6/F1's run and the hop to
// the Characters tab stay player 1's own (the pause menu is player 1's; the seats' Links keep playing in the no-pause
// world). Held() obeys the cap, so the seats are never held past kCapMs even with no Note.
inline bool SeatsHeld(std::uint64_t now_ms) {
    return Of(kTitleLoad).Held(now_ms) || Of(kToTitle).Held(now_ms);
}

// The log line of an edge, "" for none: once on, once off, per run.
inline std::string Line(Run r, const Edge& e);

// A run's pad read: its lock noted, the edge logged (log(line)); true while the player's input is held.
template <class Log>
bool Step(Run r, bool on, std::uint64_t player, std::uint64_t now_ms, Log&& log) {
    bool held = false;
    const Edge e = Of(r).Note(on, player, now_ms, &held);
    if (e.kind != Edge::kNone) log(Line(r, e));
    return held;
}

inline std::string Line(Run r, const Edge& e) {
    const std::string name = kRunNames[r];
    switch (e.kind) {
    case Edge::kOn: return "coop: nav lock: on (" + name + ")";
    case Edge::kOff:
        return "coop: nav lock: off after " + std::to_string(e.ms) + " ms, " + std::to_string(e.dropped) +
               " player presses dropped (" + name + ")";
    case Edge::kCapped:
        return "coop: nav lock: off after " + std::to_string(e.ms) + " ms, " + std::to_string(e.dropped) +
               " player presses dropped (" + name + ": the " + std::to_string(kCapMs / 1000) +
               " s cap; the run goes on with the player's pad)";
    case Edge::kNone: break;
    }
    return {};
}

}  // namespace CoopNavLock
