// SPDX-License-Identifier: GPL-3.0-or-later
// Row 375 (lichii/hook/coop_cloth.h): a copy's paused cloth list is let run, as the Player's own set-up does.
#include <doctest/doctest.h>

#include "coop_cloth.h"

#include <cmath>
#include <cstring>
#include <map>

namespace {

// A tiny guest: u64/s32 cells by address.
struct Mem {
    std::map<std::uint64_t, std::uint64_t> q;
    std::map<std::uint64_t, std::int32_t> d;
    std::map<std::uint64_t, std::uint8_t> b;  // row 403: the holder's state byte
    int writes = 0;
    bool fail_write = false;
    CoopCloth::ReadFn Reader() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            if (n == 8 && q.count(a)) {
                std::memcpy(out, &q[a], 8);
                return true;
            }
            if (n == 4 && d.count(a)) {
                std::memcpy(out, &d[a], 4);
                return true;
            }
            if (n == 1 && b.count(a)) {
                std::memcpy(out, &b[a], 1);
                return true;
            }
            return false;
        };
    }
    CoopCloth::WriteFn Writer() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            if (fail_write || (n != 8 && n != 1)) return false;
            if (n == 1) {
                std::memcpy(&b[a], in, 1);
                ++writes;
                return true;
            }
            std::memcpy(&q[a], in, 8);
            ++writes;
            return true;
        };
    }
};

constexpr std::uint64_t kActor = 0x1000, kParts = 0x2000, kPhys = 0x3000, kSet = 0x4000, kHolder = 0x5000,
                        kP1 = 0x6000, kP2 = 0x7000, kList = 0x8000;

// The chain the game's head-gear refresh reads (main+0x4b8240): actor -> table -> physics -> set -> holder -> O.
Mem WithCloth(std::uint64_t flags) {
    Mem m;
    m.q[kActor + 0x270] = kParts;
    m.q[kParts + 0x50] = kPhys;
    m.q[kPhys + 0x20] = kSet;
    m.q[kSet + 0x1c8] = kHolder;
    m.d[kHolder + 0xd0] = 1;
    m.q[kHolder + 0xd8] = kP1;
    m.q[kP1] = kP2;
    m.q[kP2] = kList;
    m.q[kList + 0x48] = flags;
    return m;
}

}  // namespace

TEST_CASE("cloth: the paused bits are the ones main+0x14cb20 sets and main+0x2e7063c clears") {
    CHECK(CoopCloth::kPaused == 0x10400000000ull);
    CHECK(CoopCloth::kPaused == ((1ull << 34) | (1ull << 40)));
}

TEST_CASE("cloth: a copy's paused list (seen in game: 0x0000010400001001) runs, the game's own bits kept") {
    Mem m = WithCloth(0x0000010400001001ull);
    CHECK(CoopCloth::List(m.Reader(), kActor) == kList);
    CHECK(CoopCloth::Resume(m.Reader(), m.Writer(), kActor) == CoopCloth::Result::resumed);
    CHECK(m.q[kList + 0x48] == 0x1001ull);  // our own Link's value in the same run
    CHECK(CoopCloth::Resume(m.Reader(), m.Writer(), kActor) == CoopCloth::Result::running);
    CHECK(m.writes == 1);  // a running list is never written
}

TEST_CASE("cloth: our own Link's running list is left alone") {
    Mem m = WithCloth(0x1001ull);
    CHECK(CoopCloth::Resume(m.Reader(), m.Writer(), kActor) == CoopCloth::Result::running);
    CHECK(m.writes == 0);
}

TEST_CASE("cloth: only one of the two bits set still counts as paused and both are cleared") {
    Mem m = WithCloth(0x0000010000000001ull);
    CHECK(CoopCloth::Resume(m.Reader(), m.Writer(), kActor) == CoopCloth::Result::resumed);
    CHECK(m.q[kList + 0x48] == 0x1ull);
}

TEST_CASE("cloth: no cloth (a pack built --no-cloth, no holder, no list) is nothing to do") {
    Mem none;
    CHECK(CoopCloth::Resume(none.Reader(), none.Writer(), kActor) == CoopCloth::Result::none);
    CHECK(CoopCloth::Resume(none.Reader(), none.Writer(), 0) == CoopCloth::Result::none);
    Mem no_holder = WithCloth(0x10400000001ull);
    no_holder.q[kSet + 0x1c8] = 0;
    CHECK(CoopCloth::Resume(no_holder.Reader(), no_holder.Writer(), kActor) == CoopCloth::Result::none);
    Mem zero_count = WithCloth(0x10400000001ull);
    zero_count.d[kHolder + 0xd0] = 0;
    CHECK(CoopCloth::Resume(zero_count.Reader(), zero_count.Writer(), kActor) == CoopCloth::Result::none);
    CHECK(no_holder.writes + zero_count.writes == 0);
}

TEST_CASE("cloth: a failed write says so (checked again next frame)") {
    Mem m = WithCloth(0x10400001001ull);
    m.fail_write = true;
    CHECK(CoopCloth::Resume(m.Reader(), m.Writer(), kActor) == CoopCloth::Result::failed);
    CHECK(m.q[kList + 0x48] == 0x10400001001ull);
}

// Row 403 (CoopCloth::Root): the root the cloth step main+0x39d9ef0 reads for a list, as its own code walks it.
namespace {

constexpr std::uint64_t kRes = 0x9000, kR28 = 0xa000, kPartArr = 0xb000, kT = 0xc000, kG = 0xd000, kGroups = 0xe000,
                        kEntries = 0xf000, kSlot = 0x11000, kProvider = 0x12000, kVtable = 0x13000;

// Group 1, entry 2 of the resource hold the id; part 5's provider lies behind two pointers.
Mem WithRoot(std::uint32_t id) {
    Mem m;
    m.q[kList + 0x58] = kRes;
    m.q[kRes + 0x28] = kR28;
    m.q[kRes + 0x20] = kT;
    m.q[kRes + 0x10] = kG;
    m.d[kT + 0x30] = 1;
    m.d[kT + 0x34] = 2;
    m.d[kG] = 2;
    m.q[kG + 8] = kGroups;
    m.d[kGroups + 16] = 3;
    m.q[kGroups + 16 + 8] = kEntries;
    m.d[kEntries + 2 * 0xa8 + 0x68] = static_cast<std::int32_t>(id);
    m.q[kR28 + 0x28] = kPartArr;
    m.q[kPartArr + 8 * 5] = kSlot;
    m.q[kPartArr + 0] = kSlot + 0x100;
    m.q[kSlot] = kProvider;
    m.q[kSlot + 0x100] = kProvider + 0x100;
    m.q[kProvider] = kVtable;
    m.q[kProvider + 0x100] = kVtable;
    m.q[kVtable + 0x78] = 0x39d0000;
    return m;
}

}  // namespace

TEST_CASE("cloth root: the id rule of main+0x39d9ffc (>= 0xffff0000 or low half 0xffff is part 0)") {
    CHECK(CoopCloth::RootIdOk(0x00030005u));
    CHECK(CoopCloth::RootIdOk(0x00000000u));
    CHECK_FALSE(CoopCloth::RootIdOk(0x0003ffffu));
    CHECK_FALSE(CoopCloth::RootIdOk(0xffff0000u));
    CHECK_FALSE(CoopCloth::RootIdOk(0xffffffffu));
}

TEST_CASE("cloth root: no resource or no [res+0x28] is the step's constant root (velocity always 0)") {
    Mem none;
    none.q[kList + 0x58] = 0;
    CHECK(CoopCloth::Root(none.Reader(), kList).kind == CoopCloth::RootKind::constant);
    Mem bare = WithRoot(0x00030005u);
    bare.q[kRes + 0x28] = 0;
    const CoopCloth::RootSource s = CoopCloth::Root(bare.Reader(), kList);
    CHECK(s.kind == CoopCloth::RootKind::constant);
    CHECK(s.resource == kRes);
    Mem unread;
    CHECK(CoopCloth::Root(unread.Reader(), kList).kind == CoopCloth::RootKind::none);
    CHECK(CoopCloth::Root(unread.Reader(), 0).kind == CoopCloth::RootKind::none);
}

TEST_CASE("cloth root: a resource's id names the part and sub, the provider and its +0x78 are read") {
    Mem m = WithRoot(0x00030005u);
    const CoopCloth::RootSource s = CoopCloth::Root(m.Reader(), kList);
    CHECK(s.kind == CoopCloth::RootKind::provider);
    CHECK(s.id == 0x00030005u);
    CHECK(s.id_ok);
    CHECK(s.part == 5);
    CHECK(s.sub == 3);
    CHECK(s.provider == kProvider);
    CHECK(s.vtable == kVtable);
    CHECK(s.get == 0x39d0000);
}

TEST_CASE("cloth root: a bad id falls back to part 0, sub 0 (main+0x39da600)") {
    Mem m = WithRoot(0x0003ffffu);
    const CoopCloth::RootSource s = CoopCloth::Root(m.Reader(), kList);
    CHECK_FALSE(s.id_ok);
    CHECK(s.part == 0);
    CHECK(s.sub == 0);
    CHECK(s.provider == kProvider + 0x100);
}

TEST_CASE("cloth root: an index past its count is clamped to 0, as the step's csel does") {
    Mem m = WithRoot(0x00030005u);
    m.d[kT + 0x30] = 7;  // group 7 of 2 -> group 0
    m.d[kGroups] = 1;
    m.q[kGroups + 8] = kEntries + 0x1000;
    m.d[kEntries + 0x1000 + 0x68] = 0;  // entry 2 of 1 -> entry 0: id 0 = part 0
    const CoopCloth::RootSource s = CoopCloth::Root(m.Reader(), kList);
    CHECK(s.id == 0u);
    CHECK(s.part == 0);
    CHECK(s.provider == kProvider + 0x100);
}

// Row 403: the setter main+0x4c6580(actor, 0) marks the holder (main+0x4c6720: [set+0x1c8]+0x1f2 |= 0x80), and the
// holder update then resets the cloth (main+0xb0f860) before the step: velocity 0 on every frame the copy moved.
TEST_CASE("cloth keep: the mark is bit 7 of the holder's byte +0x1f2 (main+0x4c6720, read at main+0x1466f8)") {
    CHECK(CoopCloth::kHolderState == 0x1f2u);
    CHECK(CoopCloth::kTeleported == 0x80u);
}

TEST_CASE("cloth keep: a step keeps the motion, a first call, a warp or a bad place keeps the game's reset") {
    const float at[3] = {10.0f, 2.0f, -5.0f};
    const float step[3] = {10.023f, 2.0f, -5.01f};  // rc8 P65: mean 0.023 m a frame
    const float fall[3] = {10.0f, 1.2f, -5.0f};     // 0.8 m in one call
    const float edge[3] = {11.0f, 2.0f, -5.0f};     // exactly kKeepMoveM
    const float warp[3] = {10.0f, -498.0f, -5.0f};  // a park 500 m down
    const float jump[3] = {13.0f, 2.0f, -1.0f};     // 5 m: a catch-up after lost samples
    const float nan[3] = {10.0f, std::nanf(""), -5.0f};
    CHECK(CoopCloth::KeepOnMove(at, step));
    CHECK(CoopCloth::KeepOnMove(at, fall));
    CHECK(CoopCloth::KeepOnMove(at, edge));
    CHECK(CoopCloth::KeepOnMove(at, at));
    CHECK_FALSE(CoopCloth::KeepOnMove(nullptr, step));
    CHECK_FALSE(CoopCloth::KeepOnMove(at, warp));
    CHECK_FALSE(CoopCloth::KeepOnMove(at, jump));
    CHECK_FALSE(CoopCloth::KeepOnMove(at, nan));
    CHECK_FALSE(CoopCloth::KeepOnMove(nan, at));
}

TEST_CASE("cloth keep: after a step the setter's mark is cleared and the holder's other bits are kept") {
    Mem m = WithCloth(0x1001);
    m.b[kHolder + 0x1f2] = 0x88;  // the copy in rc8: h1f2 0008, plus the setter's 0x80
    CHECK(CoopCloth::KeepMotion(m.Reader(), m.Writer(), kActor) == CoopCloth::Kept::cleared);
    CHECK(m.b[kHolder + 0x1f2] == 0x08);
    CHECK(m.q[kList + 0x48] == 0x1001u);  // the list itself is not touched
    CHECK(m.writes == 1);
}

TEST_CASE("cloth keep: no mark, no cloth or a failed write") {
    Mem unmarked = WithCloth(0x1001);
    unmarked.b[kHolder + 0x1f2] = 0x28;  // our own Link in rc8
    CHECK(CoopCloth::KeepMotion(unmarked.Reader(), unmarked.Writer(), kActor) == CoopCloth::Kept::unset);
    CHECK(unmarked.writes == 0);
    CHECK(unmarked.b[kHolder + 0x1f2] == 0x28);

    Mem none;
    CHECK(CoopCloth::KeepMotion(none.Reader(), none.Writer(), kActor) == CoopCloth::Kept::none);
    Mem zero_count = WithCloth(0x1001);
    zero_count.d[kHolder + 0xd0] = 0;  // the game's update steps no holder without lists (main+0x14660c)
    zero_count.b[kHolder + 0x1f2] = 0x80;
    CHECK(CoopCloth::KeepMotion(zero_count.Reader(), zero_count.Writer(), kActor) == CoopCloth::Kept::none);
    CHECK(zero_count.b[kHolder + 0x1f2] == 0x80);

    Mem unreadable = WithCloth(0x1001);  // no byte at +0x1f2
    CHECK(CoopCloth::KeepMotion(unreadable.Reader(), unreadable.Writer(), kActor) == CoopCloth::Kept::failed);
    Mem bad = WithCloth(0x1001);
    bad.b[kHolder + 0x1f2] = 0x80;
    bad.fail_write = true;
    CHECK(CoopCloth::KeepMotion(bad.Reader(), bad.Writer(), kActor) == CoopCloth::Kept::failed);
}

TEST_CASE("cloth keep: the holder walk is the one List uses") {
    Mem m = WithCloth(0x1001);
    CHECK(CoopCloth::Holder(m.Reader(), kActor) == kHolder);
    CHECK(CoopCloth::List(m.Reader(), kActor) == kList);
    CHECK(CoopCloth::Holder(m.Reader(), 0) == 0u);
}
