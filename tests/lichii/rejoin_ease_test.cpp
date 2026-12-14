// Tests for the boss copies' ease back to their owner's place (lichii/hook/coop_rejoin_ease.h, row 347).
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <optional>

#include "coop_rejoin_ease.h"

using CoopRejoinEase::Quat;
using CoopRejoinEase::RejoinEase;
using CoopRejoinEase::Vec3;

namespace {

constexpr std::uint64_t kBoss = 0x1000;
constexpr double kFrameMs = 1000.0 / 30.0;

float Apart(const Vec3& a, const Vec3& b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

}  // namespace

TEST_CASE("rejoin ease: a copy put every frame, or close to its owner's place, is put there at once") {
    RejoinEase e;
    const Vec3 owner{10.0f, 0.0f, 0.0f};
    // First put, 0.5 m off: at once (the Follower's own easing covers that).
    CHECK_FALSE(e.Place(kBoss, owner, std::nullopt, Vec3{10.5f, 0.0f, 0.0f}, std::nullopt, 0.0));
    e.EndFrame();
    // Put the frame before: at once, however far its game moved it since (its own AI's pull is not eased).
    CHECK_FALSE(e.Place(kBoss, owner, std::nullopt, Vec3{30.0f, 0.0f, 0.0f}, std::nullopt, kFrameMs));
    e.EndFrame();
    // Not read: at once, as before.
    CHECK_FALSE(e.Place(kBoss + 8, owner, std::nullopt, std::nullopt, std::nullopt, kFrameMs));
    e.EndFrame();
    CHECK(e.TakeCounts().first == 0);
}

TEST_CASE("rejoin ease: back from its own time 20 m off, it goes to the owner's place in even steps, no jump") {
    RejoinEase e;
    Vec3 owner{0.0f, 5.0f, 0.0f};
    CHECK_FALSE(e.Place(kBoss, owner, std::nullopt, owner, std::nullopt, 0.0));
    e.EndFrame();
    // Its own time: not put for 60 frames (CopiesLeavingPlace), its own AI walked it 20 m off.
    for (int i = 0; i < 60; ++i) {
        e.EndFrame();
    }
    const Vec3 own{20.0f, 5.0f, 0.0f};
    double now = 100 * kFrameMs;
    Vec3 was = own;
    float biggest = 0.0f;
    int frames = 0;
    for (;; ++frames, now += kFrameMs) {
        owner[2] += 0.1f;  // the owner's boss walks meanwhile
        const auto p = e.Place(kBoss, owner, std::nullopt, own, std::nullopt, now);
        e.EndFrame();
        if (!p) {
            break;
        }
        biggest = std::max(biggest, Apart(p->position, was));
        was = p->position;
        REQUIRE(frames < 60);
    }
    // 20 m at kSpeedMps is 1 s, held to kMaxMs: about 21 frames, none a jump of more than ~2 m.
    CHECK(frames >= static_cast<int>(CoopRejoinEase::kMaxMs / kFrameMs) - 1);
    CHECK(frames <= static_cast<int>(CoopRejoinEase::kMaxMs / kFrameMs) + 1);
    CHECK(biggest < 2.0f);
    // Its last eased place is beside the owner's: the next put (exactly there) is no jump either.
    CHECK(Apart(was, owner) < 0.5f);
    const auto [count, longest] = e.TakeCounts();
    CHECK(count == 1);
    CHECK(longest == doctest::Approx(20.0f).epsilon(0.01));
    // Put every frame from now on: at once.
    CHECK_FALSE(e.Place(kBoss, owner, std::nullopt, Vec3{40.0f, 0.0f, 0.0f}, std::nullopt, now + kFrameMs));
}

TEST_CASE("rejoin ease: an ease cut by another own time starts over from where its game has it") {
    RejoinEase e;
    const Vec3 owner{0.0f, 0.0f, 0.0f};
    e.EndFrame();
    REQUIRE(e.Place(kBoss, owner, std::nullopt, Vec3{10.0f, 0.0f, 0.0f}, std::nullopt, 0.0));
    e.EndFrame();
    CHECK(e.Easing(kBoss));
    e.EndFrame();  // not put this frame (its stun here)
    CHECK_FALSE(e.Easing(kBoss));
    const auto p = e.Place(kBoss, owner, std::nullopt, Vec3{0.0f, 0.0f, 8.0f}, std::nullopt, 500.0);
    REQUIRE(p);
    CHECK(Apart(p->position, Vec3{0.0f, 0.0f, 8.0f}) < 1e-4f);  // from its new place, not the old ease
}

TEST_CASE("rejoin ease: its turn goes the short way round to the owner's (Gohma off the ceiling)") {
    RejoinEase e;
    const Quat upside{1.0f, 0.0f, 0.0f, 0.0f};  // 180 degrees about x
    const Quat level{0.0f, 0.0f, 0.0f, 1.0f};
    const auto first = e.Place(kBoss, Vec3{0.0f, 0.0f, 0.0f}, level, Vec3{0.0f, 9.0f, 0.0f}, upside, 0.0);
    e.EndFrame();
    REQUIRE(first);
    REQUIRE(first->rotation);
    CHECK((*first->rotation)[0] == doctest::Approx(1.0f));
    const auto mid = e.Place(kBoss, Vec3{0.0f, 0.0f, 0.0f}, level, Vec3{0.0f, 9.0f, 0.0f}, upside,
                             CoopRejoinEase::kMinMs / 2.0);
    REQUIRE(mid);
    REQUIRE(mid->rotation);
    float len = 0.0f;
    for (const float v : *mid->rotation) {
        len += v * v;
    }
    CHECK(len == doctest::Approx(1.0f));
    CHECK((*mid->rotation)[3] > 0.1f);  // on its way, not still upside down
    CHECK(mid->position[1] < 9.0f);
    CHECK(mid->position[1] > 0.0f);
    // A non-finite place is never eased.
    RejoinEase f;
    CHECK_FALSE(f.Place(kBoss, Vec3{0.0f, 0.0f, 0.0f}, std::nullopt, Vec3{std::nanf(""), 0.0f, 0.0f}, std::nullopt,
                        0.0));
}

// enemy-sync phase 2 (reports/design-enemy-sync.md): plain enemy copies are eased too, but their first put is exact.
TEST_CASE("rejoin ease: a plain enemy copy is put exactly the first time, eased only back from a gap") {
    RejoinEase e;
    constexpr std::uint64_t kBaba = 0x2000;
    const Vec3 owner{0.0f, 0.0f, 0.0f};
    // First put (a room entered after its owner), 5 m from where its own game spawned it: exactly there at once.
    CHECK_FALSE(e.Place(kBaba, owner, std::nullopt, Vec3{5.0f, 0.0f, 0.0f}, std::nullopt, 0.0, false));
    e.EndFrame();
    CHECK_FALSE(e.Easing(kBaba));
    // Not put for a while (its own time, or 2.5 s with no samples): its AI walked it 5 m off. The next put eases.
    for (int i = 0; i < 30; ++i) {
        e.EndFrame();
    }
    const auto p = e.Place(kBaba, owner, std::nullopt, Vec3{5.0f, 0.0f, 0.0f}, std::nullopt, 40 * kFrameMs, false);
    REQUIRE(p);
    CHECK(Apart(p->position, owner) > 4.0f);  // from where its game has it, not one frame to the owner's place
    CHECK(e.Easing(kBaba));
    e.EndFrame();
    CHECK(e.TakeCounts().first == 1);
    // A boss's first put still eases (row 347, unchanged).
    CHECK(e.Place(kBoss, owner, std::nullopt, Vec3{5.0f, 0.0f, 0.0f}, std::nullopt, 41 * kFrameMs));
}

TEST_CASE("rejoin ease: a new scene (or a removed copy) makes the next put of an address a first put again") {
    RejoinEase e;
    constexpr std::uint64_t kBaba = 0x2000;
    const Vec3 owner{0.0f, 0.0f, 0.0f};
    const Vec3 spawned{5.0f, 0.0f, 0.0f};
    CHECK_FALSE(e.Place(kBaba, owner, std::nullopt, spawned, std::nullopt, 0.0, false));
    e.EndFrame();
    e.EndFrame();  // (not put: a gap)
    // A new scene: another actor at the same address, put for the first time: exact, not eased.
    e.ForgetAll();
    CHECK_FALSE(e.Place(kBaba, owner, std::nullopt, spawned, std::nullopt, 2 * kFrameMs, false));
    e.EndFrame();
    e.EndFrame();
    // Its copy removed: the address's next actor is a first put too.
    e.Forget(kBaba);
    CHECK_FALSE(e.Place(kBaba, owner, std::nullopt, spawned, std::nullopt, 4 * kFrameMs, false));
    e.EndFrame();
    e.EndFrame();
    // Not forgotten: back from a gap, eased.
    CHECK(e.Place(kBaba, owner, std::nullopt, spawned, std::nullopt, 6 * kFrameMs, false));
    CHECK(e.TakeCounts().first == 1);
}
