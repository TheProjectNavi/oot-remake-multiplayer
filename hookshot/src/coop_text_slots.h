// SPDX-License-Identifier: GPL-3.0-or-later
// Row 411 (owner, rc9: a player's name tag "glitched out into a bunch of random stuff" for a moment): which of a text
// box's own text slots a new text of ours may be written into.
//
// A game text box keeps only the pointer and the length of our text (docs/game-ui.md: f_80459680, +0xf0 / +0x124),
// and the picture that reads it is built 1 to 3 frames after the game's step, more while a frame stalls (rc9's own
// log: 150 to 225 ms stalls in play, "coop: sampler: N stalls in 5 s ... longest 210.9 ms"). A text written over the
// slot the box points at, or over one it pointed at a moment ago, is read half old, half new, with the old length:
// the tail of another name, a cut UTF-8 mark (" …", " ♪") or bytes of another text drawn as glyphs. So each box has
// N slots of its own; a new text goes into one the box has not shown for kReuseSteps steps AND kReuseMs (the
// banner's fixed slots' rule, give-revive-0130, now for every text box of ours that is re-set while shown: the name
// tags, the party HUD's lines, the map's player names); none free: the old text stays a step longer.
//
// When the box may have gone (a new screen or layout found), Leave() keeps the slot it showed waiting as one just
// left: a screen found again a moment later (the same screen, or its last frames still drawn) never has its text
// written under it (before row 411 the name tags forgot every slot's age there and wrote slot 0 at once).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace CoopTextSlots {

inline constexpr std::uint64_t kReuseSteps = 4;   // the game's steps (frames) since the box stopped showing a slot
inline constexpr std::uint64_t kReuseMs = 250;    // ... and milliseconds (over rc9's longest stalls, 225 ms)

template <std::size_t N>
class Rotation {
public:
    static_assert(N >= 2, "a box needs a slot to show and one to write");
    static constexpr std::size_t kNone = N;

    // The slot the box shows (kNone: none of ours).
    std::size_t shown() const { return shown_; }

    // A slot to write a new text into: never the shown one; one never shown, or one the box stopped showing at least
    // kReuseSteps steps and kReuseMs ago (now_ms 0: no clock, the steps alone). The next after the shown one first.
    std::optional<std::size_t> Free(std::uint64_t step, std::uint64_t now_ms) const {
        const std::size_t from = shown_ < N ? shown_ : N - 1;   // (none shown: slot 0 first)
        for (std::size_t n = 1; n <= N; ++n) {
            const std::size_t c = (from + n) % N;
            if (c == shown_) continue;
            const Left& l = left_[c];
            if (!l.ever) return c;
            if (step >= l.step + kReuseSteps && (now_ms == 0 || now_ms >= l.ms + kReuseMs)) return c;
        }
        return std::nullopt;
    }

    // The box now shows slot k (written and set): the slot it showed until now waits.
    void Shows(std::size_t k, std::uint64_t step, std::uint64_t now_ms) {
        Leave(step, now_ms);
        if (k < N) shown_ = k;
    }

    // The box may no longer point at ours (its screen or layout went, or the game set its own text): the slot it
    // showed waits as one just left; none is shown.
    void Leave(std::uint64_t step, std::uint64_t now_ms) {
        if (shown_ < N) left_[shown_] = {true, step, now_ms};
        shown_ = kNone;
    }

private:
    struct Left {
        bool ever = false;   // shown once (false: free at once)
        std::uint64_t step = 0, ms = 0;
    };
    std::size_t shown_ = kNone;
    std::array<Left, N> left_{};
};

}  // namespace CoopTextSlots
