// SPDX-License-Identifier: GPL-3.0-or-later
// The real second Player's input on the wire (docs/native-player.md, step 2; PLAYER_INPUT, protocol type 550).
//
// coop_player_input.h's Wraps keep what the local Link read each game frame (TakeLocal) and give another
// player's Link its frames (Receive). This file is what goes between them, with no game and no network code:
//   - Sender: the local frames, numbered (the sequence), each sent in two messages in a row (the samples
//     channel drops some), at most kMaxFrames a message;
//   - Receiver: per player, the frames not given yet (by the sequence), so a repeated frame never presses a
//     button twice;
//   - the move stick is pushed against the sender's camera: ViewOf reads a camera's ground directions from its
//     matrix, Restick puts the stick into ours (the same direction in the world, no handedness assumed);
//   - only the move stick is sent and given (ForCopy): no button, and never the camera stick (our camera's).
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "coop/protocol/messages.hpp"
#include "coop_player_input.h"

namespace CoopNativeInput {

namespace proto = coop::protocol;
using CoopPlayerInput::Frame;

// Right (x, z) then forward (x, z), each of length 1 on the ground; all zero: no camera.
using View = std::array<float, 4>;

// A camera's ground directions from its world-to-clip matrix (row-major, clip = m * p, as CoopCamera hands it):
// the picture's right is the way clip x grows (row 0), forward the way clip w grows (row 3). Nothing for a
// camera looking straight down or a broken matrix.
inline std::optional<View> ViewOf(const std::array<float, 16>& m) {
    const float rx = m[0], rz = m[2], fx = m[12], fz = m[14];
    const float rl = std::sqrt(rx * rx + rz * rz), fl = std::sqrt(fx * fx + fz * fz);
    if (!std::isfinite(rl) || !std::isfinite(fl) || rl < 1e-6f || fl < 1e-6f) return std::nullopt;
    return View{rx / rl, rz / rl, fx / fl, fz / fl};
}

inline bool HasView(const View& v) { return v[0] != 0.0f || v[1] != 0.0f || v[2] != 0.0f || v[3] != 0.0f; }

// The move stick (x right, y up) pushed against `theirs`, as the same ground direction against `ours`. Either
// view missing (or the two axes of ours in a line): the stick as it came. The length is kept, at most 1.
inline void Restick(Frame& f, const View& theirs, const View& ours) {
    if (!HasView(theirs) || !HasView(ours)) return;
    const float sx = f.sticks[0], sy = f.sticks[1];
    const float wx = sx * theirs[0] + sy * theirs[2];
    const float wz = sx * theirs[1] + sy * theirs[3];
    // a * right + b * forward = w (ours)
    const float det = ours[0] * ours[3] - ours[2] * ours[1];
    if (std::fabs(det) < 1e-4f) return;
    float a = (wx * ours[3] - ours[2] * wz) / det;
    float b = (ours[0] * wz - wx * ours[1]) / det;
    const float len = std::sqrt(a * a + b * b), want = std::sqrt(sx * sx + sy * sy);
    if (len > 1e-6f) {
        const float k = std::fmin(want, 1.0f) / len;
        a *= k;
        b *= k;
    }
    f.sticks[0] = std::fmax(-1.0f, std::fmin(1.0f, a));
    f.sticks[1] = std::fmax(-1.0f, std::fmin(1.0f, b));
}

// What another player's Link may get of a frame: its move stick only (CoopPlayerInput::MovementOnly): no button
// (a door, a talk, the Ocarina, an item of this game's save), and never the camera stick (our camera's).
inline Frame ForCopy(const Frame& f) { return CoopPlayerInput::MovementOnly(f); }

// The sending game. The present thread.
class Sender {
public:
    static constexpr std::size_t kMaxFrames = 24;  // a message: the last one's frames and the new ones, at most

    void Reset() {
        previous_.clear();
        fresh_.clear();
        next_ = 0;
    }
    // The local Link's frames since the last call (Wraps::TakeLocal), in order.
    void Push(const std::vector<Frame>& frames) {
        for (const Frame& f : frames) {
            fresh_.push_back(ForCopy(f));  // what a copy may get is all that is sent
            if (fresh_.size() > kMaxFrames) {
                fresh_.erase(fresh_.begin());  // (a stall: the oldest are given up)
            }
            ++next_;
        }
    }
    // The next message: the frames of the message before and the new ones; nothing when there is nothing new.
    std::optional<proto::PlayerInput> Make(const View& view) {
        if (fresh_.empty()) return std::nullopt;
        std::vector<Frame> frames = previous_;
        frames.insert(frames.end(), fresh_.begin(), fresh_.end());
        std::uint32_t first = next_ - static_cast<std::uint32_t>(frames.size());
        if (frames.size() > kMaxFrames) {
            const std::size_t drop = frames.size() - kMaxFrames;
            frames.erase(frames.begin(), frames.begin() + static_cast<std::ptrdiff_t>(drop));
            first += static_cast<std::uint32_t>(drop);
        }
        // One frame a run: the count of runs is the count of frames, under kMaxPlayerInputRuns.
        proto::PlayerInput m;
        m.player_number = proto::kPlayerSelf;
        m.sequence = first;
        m.view = view;
        m.frames.assign(1 + frames.size() * (1 + CoopPlayerInput::kFrameBytes), 0);
        m.frames[0] = static_cast<std::uint8_t>(frames.size());
        for (std::size_t i = 0; i < frames.size(); ++i) {
            std::uint8_t* at = m.frames.data() + 1 + i * (1 + CoopPlayerInput::kFrameBytes);
            at[0] = 1;
            CoopPlayerInput::Encode(frames[i], at + 1);
        }
        previous_ = fresh_;
        fresh_.clear();
        return m;
    }

private:
    std::vector<Frame> previous_;
    std::vector<Frame> fresh_;
    std::uint32_t next_ = 0;  // the sequence of the next frame pushed
};
static_assert(Sender::kMaxFrames <= proto::kMaxPlayerInputRuns);
static_assert(CoopPlayerInput::kFrameBytes == proto::kPlayerInputFrameBytes);

// One sender's frames as they come. The network thread (one per player; the caller keeps them apart).
class Receiver {
public:
    // A sequence this far behind what was given is a new start of the sender (a rejoin, a restarted game).
    static constexpr std::uint32_t kRestartGap = 600;

    void Reset() { have_ = false; }
    // The frames of `m` not given yet, in order (the stick put into `ours`, the camera stick dropped). Nothing
    // for a message that is not a batch.
    std::vector<Frame> Accept(const proto::PlayerInput& m, const View& ours) {
        std::vector<Frame> out;
        const auto frames = CoopPlayerInput::DecodeBatch(m.frames.data(), m.frames.size());
        if (!frames || frames->empty()) return out;
        const std::uint32_t end = m.sequence + static_cast<std::uint32_t>(frames->size());
        std::size_t skip = 0;
        if (have_) {
            const std::int32_t from = static_cast<std::int32_t>(m.sequence - next_);  // > 0: frames were lost
            const std::int32_t to = static_cast<std::int32_t>(end - next_);
            if (to <= 0 && to > -static_cast<std::int32_t>(kRestartGap)) {
                return out;  // all given already (a repeat, or late)
            }
            if (from < 0 && to > 0) {
                skip = static_cast<std::size_t>(-from);  // the first ones were in the message before
            }
        }
        for (std::size_t i = skip; i < frames->size(); ++i) {
            Frame f = ForCopy((*frames)[i]);
            Restick(f, m.view, ours);
            out.push_back(f);
        }
        next_ = end;
        have_ = true;
        return out;
    }
    std::uint32_t Next() const { return next_; }

private:
    bool have_ = false;
    std::uint32_t next_ = 0;
};

}  // namespace CoopNativeInput
