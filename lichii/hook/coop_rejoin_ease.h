// SPDX-License-Identifier: GPL-3.0-or-later
//
// Row 347 (owner, 0.12.0, two laptops: "in boss fights the player who does not own the boss sees it teleport and
// jump around", Gohma). A boss copy is put where its owner's boss is every frame (CoopObjects Place), except while it
// runs its own (CoopBossNative's own time: our event, its stun here, its start, its death) or while our Link is in an
// event beside it (CoopGuard). Meanwhile its own AI moves it in our game: in the owner's 11-21 log (Bongo Bongo, a
// copy) its parts were 14 to 44 m from their owner's place after such a time (`share placed 3 copies; off from where
// we put them avg 16.263 max 43.593 ... 0 moves`). When the owner's place came back it was written at once: the boss
// jumped there in one frame (the Follower, coop_follow.h, takes a gap past kJumpM at once too).
//
// A RejoinEase per game: a copy put again after a frame it was not put (or put for the first time) whose game place
// is more than kStartM from its owner's is drawn from where its game has it to the owner's place over a short time
// (kMinMs to kMaxMs, by the gap at kSpeedMps), the owner's place followed as it moves; its turn the same way, the
// short way round. Then it is put exactly there again, as before. Nothing else changes: the same setter, the same
// copies. Pure (no emulator): tests/lichii/rejoin_ease_test.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <iterator>
#include <utility>

namespace CoopRejoinEase {

using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  // x, y, z, w (coop::protocol::Quat)

// A gap up to this (metres) is put at once (the Follower's own kJumpM: its easing covers it).
inline constexpr float kStartM = 0.75f;
// The ease's time: the gap at this speed, between kMinMs and kMaxMs.
inline constexpr float kSpeedMps = 20.0f;
inline constexpr double kMinMs = 250.0;
inline constexpr double kMaxMs = 700.0;

struct Placed {
    Vec3 position{};
    std::optional<Quat> rotation;  // (only when both turns were given)
};

class RejoinEase {
public:
    // Where to put `actor` now. `target`/`target_rotation`: its owner's place now; `actual`/`actual_rotation`: where
    // its game has it now (nothing: not read). Nothing back: put it at the target as before.
    std::optional<Placed> Place(std::uint64_t actor, const Vec3& target, const std::optional<Quat>& target_rotation,
                                const std::optional<Vec3>& actual, const std::optional<Quat>& actual_rotation,
                                double now_ms, bool first_put_eases = true) {
        seen_.insert(actor);
        auto it = eases_.find(actor);
        if (it == eases_.end()) {
            // enemy-sync phase 2: a plain enemy copy (first_put_eases false) is put exactly at its owner's place the
            // first time we put it (a room entered after its owner: it stands where it stands there); only a put
            // after a gap (its own time, 2.5 s with no samples) is eased.
            const bool first = ever_.insert(actor).second;
            if (ever_.size() > 4096) {
                ever_.clear();  // (a bound: an actor put after it counts as a first put again)
            }
            if (last_.contains(actor) || (first && !first_put_eases) || !actual || !Finite(*actual) ||
                !Finite(target)) {
                return std::nullopt;
            }
            const float gap = Distance(*actual, target);
            if (!(gap > kStartM)) {
                return std::nullopt;
            }
            Ease e;
            e.from = *actual;
            if (actual_rotation && Finite(*actual_rotation)) {
                e.from_rotation = *actual_rotation;
            }
            e.start_ms = now_ms;
            e.span_ms = std::clamp(static_cast<double>(gap / kSpeedMps) * 1000.0, kMinMs, kMaxMs);
            it = eases_.emplace(actor, e).first;
            ++started_;
            longest_ = std::max(longest_, gap);
        }
        const Ease& e = it->second;
        const double f = (now_ms - e.start_ms) / e.span_ms;
        if (!(f < 1.0) || !Finite(target)) {
            eases_.erase(it);
            return std::nullopt;  // there: exactly the owner's place from now on
        }
        const float t = static_cast<float>(std::clamp(f, 0.0, 1.0));
        const float s = t * t * (3.0f - 2.0f * t);  // smoothstep: no kick at either end
        Placed p;
        for (std::size_t i = 0; i < 3; ++i) {
            p.position[i] = e.from[i] + (target[i] - e.from[i]) * s;
        }
        if (e.from_rotation && target_rotation && Finite(*target_rotation)) {
            p.rotation = Nlerp(*e.from_rotation, *target_rotation, s);
        }
        return p;
    }

    // Once a frame, after its Place calls: a copy not put this frame starts over (its next put may ease again).
    void EndFrame() {
        for (auto it = eases_.begin(); it != eases_.end();) {
            it = seen_.contains(it->first) ? std::next(it) : eases_.erase(it);
        }
        last_ = std::move(seen_);
        seen_.clear();
        if (last_.size() > 4096) {
            last_.clear();  // (a bound; the next frame's copies are put again at once or eased)
        }
    }

    bool Easing(std::uint64_t actor) const { return eases_.contains(actor); }
    // enemy-sync phase 2: a copy removed here is forgotten (its address may be another actor's next: a first put).
    void Forget(std::uint64_t actor) {
        eases_.erase(actor);
        seen_.erase(actor);
        last_.erase(actor);
        ever_.erase(actor);
    }
    // A new scene (or game): its actors are new, at addresses the scene before may have used: every put is a first.
    void ForgetAll() {
        eases_.clear();
        seen_.clear();
        last_.clear();
        ever_.clear();
    }
    // For the log: eases begun since the last ask and the longest gap among them (metres).
    std::pair<std::uint64_t, float> TakeCounts() {
        const auto out = std::make_pair(started_, longest_);
        started_ = 0;
        longest_ = 0.0f;
        return out;
    }

    static Quat Nlerp(const Quat& a, Quat b, float t) {
        float dot = 0.0f;
        for (std::size_t i = 0; i < 4; ++i) {
            dot += a[i] * b[i];
        }
        if (dot < 0.0f) {
            for (float& v : b) {
                v = -v;
            }
        }
        Quat q{};
        float len = 0.0f;
        for (std::size_t i = 0; i < 4; ++i) {
            q[i] = a[i] + (b[i] - a[i]) * t;
            len += q[i] * q[i];
        }
        len = std::sqrt(len);
        if (!(len > 1e-6f)) {
            return b;
        }
        for (float& v : q) {
            v /= len;
        }
        return q;
    }

private:
    struct Ease {
        Vec3 from{};
        std::optional<Quat> from_rotation;
        double start_ms = 0.0;
        double span_ms = kMinMs;
    };

    template <std::size_t N>
    static bool Finite(const std::array<float, N>& v) {
        return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); });
    }
    static float Distance(const Vec3& a, const Vec3& b) {
        const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    std::unordered_map<std::uint64_t, Ease> eases_;
    std::unordered_set<std::uint64_t> seen_;
    std::unordered_set<std::uint64_t> last_;
    std::unordered_set<std::uint64_t> ever_;  // every actor put since the bound's last clear (first_put_eases)
    std::uint64_t started_ = 0;
    float longest_ = 0.0f;
};

}  // namespace CoopRejoinEase
