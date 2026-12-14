// SPDX-License-Identifier: GPL-3.0-or-later
// design-copy-feel-guards-0142 phase 1: the copy context counts feel requests (hookshot/src/coop_copy_feel.h,
// coop_copy_ctx.h, hos_coop_copy_feel.h; patch 0092).
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>

#include "coop_copy_ctx.h"
#include "coop_copy_feel.h"
#include "hos_coop_copy_ctx.h"
#include "hos_coop_copy_feel.h"

using CoopCopyCtx::Table;

namespace {
int g_ctx_a, g_ctx_b;
const void* const kA = &g_ctx_a;
const void* const kB = &g_ctx_b;
constexpr std::uint64_t kCopyActor = 0x2a000100, kSeatActor = 0x2a000200;
constexpr std::size_t kRumble = 0, kShake = 1, kNotice = 2;

std::array<std::uint64_t, 32> Call(std::uint64_t lr) {
    std::array<std::uint64_t, 32> x{};
    x[0] = 0x7ff000;   // (the request on the caller's stack: never read)
    x[1] = 3;
    x[30] = lr;
    return x;
}
}  // namespace

TEST_CASE("copy feel: the three wrap ids are the rows, every other id is not a feel request") {
    CHECK(CoopCopyFeel::RowOf(HOS_COOP_WRAP_FEEL_RUMBLE) == kRumble);
    CHECK(CoopCopyFeel::RowOf(HOS_COOP_WRAP_FEEL_SHAKE) == kShake);
    CHECK(CoopCopyFeel::RowOf(HOS_COOP_WRAP_FEEL_NOTICE) == kNotice);
    for (std::uint32_t id : {HOS_COOP_WRAP_COPY_UPDATE, HOS_COOP_WRAP_SAVE_SET_W3, HOS_COOP_WRAP_SAVE_SET_W2,
                             HOS_COOP_WRAP_SAVE_SET_W1, 0u, 56u})
        CHECK_FALSE(CoopCopyFeel::RowOf(id));
    // The ids follow 0089's (52) and fit the 64-bit wrap mask of the hello.
    CHECK(HOS_COOP_WRAP_FEEL_FIRST == HOS_COOP_WRAP_SAVE_SET_W1 + 1);
    CHECK(HOS_COOP_WRAP_FEEL_LAST < 64u);
}

TEST_CASE("copy feel: a request inside another player's update counts by kind, outside it does not") {
    Table t;
    auto x = Call(0x804b17bc);
    CHECK_FALSE(t.Feel(HOS_COOP_WRAP_FEEL_RUMBLE, x.data(), kA));   // our Link's own request: no note, nothing
    t.Enter(HOS_COOP_KIND_COPY, kCopyActor, kA, 0x1000);
    auto k = t.Feel(HOS_COOP_WRAP_FEEL_RUMBLE, x.data(), kA);
    REQUIRE(k);
    CHECK(k->row == kRumble);
    CHECK(k->caller == 0x804b17bc);
    CHECK(k->kind == HOS_COOP_KIND_COPY);
    CHECK(k->actor == kCopyActor);
    CHECK_FALSE(t.Feel(HOS_COOP_WRAP_FEEL_RUMBLE, x.data(), kA));   // the same caller again: counted, not named again
    CHECK_FALSE(t.Feel(HOS_COOP_WRAP_FEEL_NOTICE, x.data(), kB));   // another context (our Link's thread): nothing
    auto n = Call(0x804adb0c);
    CHECK(t.Feel(HOS_COOP_WRAP_FEEL_NOTICE, n.data(), kA));         // another request: named once
    CHECK_FALSE(t.Feel(HOS_COOP_WRAP_SAVE_SET_W3, n.data(), kA));   // a setter is not a feel request
    // A seat's Link nested in the copy's update (another SP): its own kind.
    t.Enter(HOS_COOP_KIND_SEAT, kSeatActor, kA, 0x0f00);
    CHECK(t.Feel(HOS_COOP_WRAP_FEEL_RUMBLE, x.data(), kA));         // same caller, another kind: named once more
    t.Leave(kA, 0x0f00);
    t.Leave(kA, 0x1000);
    CHECK(t.Open() == 0);
    CHECK_FALSE(t.Feel(HOS_COOP_WRAP_FEEL_SHAKE, x.data(), kA));    // after the update: nothing
    const auto f = t.FeelTotals();
    CHECK(f[kRumble][CoopCopyCtx::Kind::copy] == 2);
    CHECK(f[kRumble][CoopCopyCtx::Kind::seat] == 1);
    CHECK(f[kNotice][CoopCopyCtx::Kind::copy] == 1);
    CHECK(f[kShake][CoopCopyCtx::Kind::copy] == 0);
    // Count only: the registers stay as the game set them (the function runs as shipped).
    CHECK(x[0] == 0x7ff000);
    CHECK(x[1] == 3);
    CHECK(x[30] == 0x804b17bc);
}

TEST_CASE("copy feel: a stale note counts nothing and frees its context") {
    Table t;
    t.Enter(HOS_COOP_KIND_COPY, kCopyActor, kA, 0x1000);   // (its update never returns: a longjmp out of it)
    CHECK(t.Open() == 1);
    for (std::uint32_t i = 0; i <= CoopCopyCtx::kStaleFrames + 1; ++i) t.OnFrame(1);
    auto x = Call(0x804b17bc);
    CHECK_FALSE(t.Feel(HOS_COOP_WRAP_FEEL_RUMBLE, x.data(), kA));
    CHECK(t.Open() == 0);
    CHECK(t.FeelTotals()[kRumble][CoopCopyCtx::Kind::copy] == 0);
}

TEST_CASE("copy feel: the totals line comes when the counts changed, and names every request") {
    Table t;
    CHECK(t.OnFrame(1000).empty());
    t.Enter(HOS_COOP_KIND_COPY, kCopyActor, kA, 0x1000);
    auto x = Call(0x804b17bc);
    t.Feel(HOS_COOP_WRAP_FEEL_RUMBLE, x.data(), kA);
    t.Feel(HOS_COOP_WRAP_FEEL_SHAKE, x.data(), kA);
    t.Leave(kA, 0x1000);
    const auto lines = t.OnFrame(1000 + CoopCopyCtx::kLineEveryMs);
    REQUIRE(lines.size() == 2);   // the 60 s line (a note opened) and the feel line
    CHECK(lines[1] ==
          "copy ctx: feel (totals): rumble copy 1 seat 0 named 0; camera shake copy 1 seat 0 named 0; HUD notice copy 0 "
          "seat 0 named 0; callers 2");
    t.Enter(HOS_COOP_KIND_COPY, kCopyActor, kA, 0x1000);
    t.Leave(kA, 0x1000);
    const auto again = t.OnFrame(1000 + 2 * CoopCopyCtx::kLineEveryMs);
    REQUIRE(again.size() == 1);   // a note, no new feel request: no feel line
    CHECK(again[0].find("copy ctx: 60 s:") == 0);
}

TEST_CASE("copy feel: more callers than the list holds are counted, the line says the list is full") {
    CoopCopyFeel::Counters c;
    std::size_t named = 0;
    for (std::uint64_t i = 0; i < CoopCopyFeel::kCallers + 10; ++i)
        if (c.Count(kRumble, 0, HOS_COOP_KIND_COPY, kCopyActor, 0x80000000 + 4 * i)) ++named;
    CHECK(named == CoopCopyFeel::kCallers);
    CHECK(c.CallersFull());
    CHECK(c.Now()[kRumble][0] == CoopCopyFeel::kCallers + 10);
    CHECK_FALSE(c.Count(CoopCopyFeel::kFeels, 0, HOS_COOP_KIND_COPY, kCopyActor, 1));
    CHECK(CoopCopyFeel::Line(c.Now(), c.Callers(), c.CallersFull()).find("(caller list full)") != std::string::npos);
}
