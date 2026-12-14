// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// replay-handle-0122 (B #214): what a Life component took since a walker's last look, one rule for every walker
// (CoopObjects' NewHits, the PvP copy watch CoopPvpNative::CopyHitWatch, the scream note). Pure, no game reads.
//
// The game keeps no per-take counter. What its Life step keeps of a take is a copy of the WHOLE record it took
// (c_026.cpp L_710049db18: record +0x250..+0x2d7, 34 words, to Life+0x1b20..+0x1ba7; CoopHitReplay::kLifeTakenCopy).
// A take is told by that copy's content (Fingerprint), never by one word of it: the attack id alone (+0x2c4, copied
// to +0x1b94) stays the same across hits of one attack (contact damage reuses its id, review-b213-1 nit b). Our
// replays write no id of ours into the game: the Replayer keeps its own (TakenId: our replay its LIFE_STEP hook saw
// the step take).

#include <array>
#include <cstddef>
#include <cstdint>

namespace CoopHitReplay {

// No id of ours (Replayer::ReplayedId, TakenId: nothing written / nothing taken).
inline constexpr std::uint32_t kNoId = 0xffffffffu;

// The step's copy of the record it took last: the record's words +0x250..+0x2d7 (kRecKind up to its end).
inline constexpr std::size_t kTakenWords = (0x2d8 - 0x250) / 4;
using TakenCopy = std::array<std::uint32_t, kTakenWords>;

// FNV-1a (64-bit) over the copy's words, little-endian bytes: one number per record content.
constexpr std::uint64_t Fingerprint(const TakenCopy& words) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const std::uint32_t w : words) {
        for (int b = 0; b < 4; ++b) {
            h ^= (w >> (8 * b)) & 0xffu;
            h *= 0x100000001b3ull;
        }
    }
    return h;
}
// No print of ours (Replayer::Print: nothing written).
inline constexpr std::uint64_t kNoPrint = 0;

struct StepLook {
    std::uint64_t print = kNoPrint;  // Fingerprint of the step's copy of the record it took last (Life+0x1b20)
    std::uint32_t taken = kNoId;     // the Replayer's TakenId
};
struct StepMoves {
    bool replay = false;  // the step took a replay of ours since the last look
    bool own = false;     // it took a hit of our game's own (a new copy that is not our replay's)
};
// `our_print`: the print of our last replay's copy (Replayer::Print). A new copy equal to it, with a replay taken in
// the same span, is that replay (an own hit taken before it in the same span is not seen: the game keeps the last
// record only). Known limit: a hit of our own whose whole record equals the one taken before it (same attack kind,
// same id, the same hit place and attacker place bit for bit) is not seen as new. Two hits of one attack differ in
// those float places in practice (a hit knocks the victim back, the attacker moves).
constexpr StepMoves MovesSince(const StepLook& before, const StepLook& now, std::uint64_t our_print) {
    const bool replay = now.taken != kNoId && now.taken != before.taken;
    return StepMoves{replay, now.print != before.print && !(replay && now.print == our_print)};
}

} // namespace CoopHitReplay
