// SPDX-License-Identifier: GPL-3.0-or-later
// Row 375: a co-op copy's cloth (cap, hair, tunic) swings like the local Link's.
//
// Read from the game's code (dump/main.plain, build e0f3ccfa, capstone):
// - An actor's cloth list is O = [[[C + 0xd8]]] with the holder C = [[[[actor + 0x270] + 0x50] + 0x20] + 0x1c8] and
//   its s32 count C + 0xd0 >= 1 (the head-gear refresh main+0x4b8240 reads it so).
// - The game makes every cloth list PAUSED: its set-up main+0x14cb20 ends with O u64 +0x48 |= 0x10400000000 (bits 34
//   and 40, main+0x14d9a4..0x14d9b4). While they are set, the cloth step (main+0x148320) never moves an entry: the
//   entries keep their first flags (0x47) and weight 0, the cap and hair stay as the animation has them.
// - Each actor's own set-up code then lets it run: the Player's physics set-up (main+0x2e6fce0, the function that
//   names Skl_Root, ForArea, Chemical_Body) clears both bits at main+0x2e7063c
//   (`[O + 0x48] &= ~0x10400000000`), the cap code (Ph_Cap_1..7, main+0xa78d30) the same, an NPC's set-up
//   (main+0x289afc0) clears or sets them from its NpcSpecialParam byte +0x184, and the routine main+0x9742f0
//   (list, run) clears them for run = 1. A puppet is neither a Player nor an NPC (ActorLogicSimpleActor), so no
//   game code ever clears them: its cloth stays paused for its whole life (probe runs cloth313b-d77b261f and
//   cloth375-28c7ec86: the copy's list +0x48 = 0x0000010400001001, our Link's 0x1001).
// - Resume does what main+0x2e7063c does for the Player: it clears those two bits of the copy's list and nothing
//   else. The game's update keeps its own bit 0 (cloth on) and the entries' bits, as for our Link.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace CoopCloth {

inline constexpr std::uint64_t kComponents = 0x270;  // actor -> component table
inline constexpr std::uint64_t kPhysics = 0x50;      // table -> the physics component (slot 10)
inline constexpr std::uint64_t kSet = 0x20;          // physics -> the controller set
inline constexpr std::uint64_t kHolder = 0x1c8;      // set -> the cloth holder C
inline constexpr std::uint64_t kHolderCount = 0xd0;  // C: s32 lists
inline constexpr std::uint64_t kHolderList = 0xd8;   // C -> -> -> O
inline constexpr std::uint64_t kListFlags = 0x48;    // O: u64
inline constexpr std::uint64_t kPaused = 0x10400000000ull;  // bits 34 and 40: set by main+0x14cb20, cleared to run

using ReadFn = std::function<bool(std::uint64_t address, void* out, std::size_t size)>;
using WriteFn = std::function<bool(std::uint64_t address, const void* in, std::size_t size)>;

enum class Result {
    none,     // no cloth on this actor (no holder or list): nothing to do
    resumed,  // it was paused: the two bits were cleared now
    running,  // already running (its own code or an earlier call cleared them)
    failed,   // a read or the write failed
};

// The actor's cloth holder C with at least one list (the game's own holder update steps only such a holder,
// main+0x14660c), or 0.
inline std::uint64_t Holder(const ReadFn& read, std::uint64_t actor) {
    auto get = [&read](std::uint64_t address, std::uint64_t& out) {
        out = 0;
        return address != 0 && read(address, &out, sizeof(out)) && out != 0;
    };
    std::uint64_t parts = 0;
    std::uint64_t physics = 0;
    std::uint64_t set = 0;
    std::uint64_t holder = 0;
    if (actor == 0 || !get(actor + kComponents, parts) || !get(parts + kPhysics, physics) ||
        !get(physics + kSet, set) || !get(set + kHolder, holder)) {
        return 0;
    }
    std::int32_t count = 0;
    if (!read(holder + kHolderCount, &count, sizeof(count)) || count < 1) {
        return 0;
    }
    return holder;
}

// The actor's cloth list O, or 0 when it has none.
inline std::uint64_t List(const ReadFn& read, std::uint64_t actor) {
    auto get = [&read](std::uint64_t address, std::uint64_t& out) {
        out = 0;
        return address != 0 && read(address, &out, sizeof(out)) && out != 0;
    };
    const std::uint64_t holder = Holder(read, actor);
    if (holder == 0) {
        return 0;
    }
    std::uint64_t p = 0;
    std::uint64_t list = 0;
    if (!get(holder + kHolderList, p) || !get(p, p) || !get(p, list)) {
        return 0;
    }
    return list;
}

// Let a copy's paused cloth run, as the Player's own set-up does (main+0x2e7063c).
inline Result Resume(const ReadFn& read, const WriteFn& write, std::uint64_t actor) {
    const std::uint64_t list = List(read, actor);
    if (list == 0) {
        return Result::none;
    }
    std::uint64_t flags = 0;
    if (!read(list + kListFlags, &flags, sizeof(flags))) {
        return Result::failed;
    }
    if ((flags & kPaused) == 0) {
        return Result::running;
    }
    flags &= ~kPaused;
    return write(list + kListFlags, &flags, sizeof(flags)) ? Result::resumed : Result::failed;
}

// Row 403: where the cloth step (main+0x39d9ef0) takes the list's root transform O+0x70 from each frame. Its
// velocity is (root now - root last step) / dt (bit 35 and the source's bit 14 aside), so a root that never moves
// gives the cap no speed. Read as the step reads it (main+0x39d9f98..0x39da030):
//   res = [O+0x58]; no res or no [res+0x28] -> a constant root (main+0x39da5d0): the velocity is always 0.
//   g = [res+0x10] {u32 n, ptr}, t = [res+0x20]; i = u32 t+0x30 (0 if >= n), e = g.ptr + 16*i {u32 n, ptr};
//   j = u32 t+0x34 (0 if >= e.n); id = u32 [e.ptr + 0xa8*j + 0x68]; an id >= 0xffff0000 or with low half 0xffff
//   means part 0 / sub 0 (main+0x39da600); else part = s16 id, sub = id >> 16.
//   provider = [[[[res+0x28]+0x28] + 8*part]], called through its vtable +0x78 (provider, O+0x70, sub).
inline constexpr std::uint64_t kListResource = 0x58;  // O -> the cloth resource
inline constexpr std::uint64_t kListRoot = 0x70;      // O: 3x4 root (translation at +0x7c/+0x8c/+0x9c)

enum class RootKind {
    none,      // no list, or a read failed before the step's own checks
    constant,  // no resource / no [res+0x28]: the step writes a constant root every frame (velocity always 0)
    provider,  // the root comes from provider->vtable[+0x78]
};

struct RootSource {
    RootKind kind = RootKind::none;
    std::uint64_t resource = 0;
    std::uint32_t id = 0;  // the raw u32 at entry +0x68
    bool id_ok = false;    // false: the step falls back to part 0, sub 0
    std::int32_t part = 0;
    std::int32_t sub = 0;
    std::uint64_t provider = 0;
    std::uint64_t vtable = 0;
    std::uint64_t get = 0;  // vtable +0x78
};

// The id rule of main+0x39d9ffc..0x39da018.
inline bool RootIdOk(std::uint32_t id) { return id < 0xffff0000u && (id & 0xffffu) != 0xffffu; }

inline RootSource Root(const ReadFn& read, std::uint64_t list) {
    RootSource out;
    auto q = [&read](std::uint64_t address, std::uint64_t& v) {
        v = 0;
        return address != 0 && read(address, &v, sizeof(v));
    };
    auto d = [&read](std::uint64_t address, std::uint32_t& v) {
        v = 0;
        return address != 0 && read(address, &v, sizeof(v));
    };
    std::uint64_t res = 0;
    if (list == 0 || !q(list + kListResource, res)) {
        return out;
    }
    out.resource = res;
    std::uint64_t r28 = 0;
    if (res == 0 || !q(res + 0x28, r28) || r28 == 0) {
        out.kind = RootKind::constant;
        return out;
    }
    std::uint64_t t = 0;
    std::uint64_t g = 0;
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::uint32_t gn = 0;
    std::uint64_t gp = 0;
    if (!q(res + 0x20, t) || !q(res + 0x10, g) || !d(t + 0x30, a) || !d(t + 0x34, b) || !d(g, gn) ||
        !q(g + 8, gp) || gp == 0) {
        return out;
    }
    const std::uint64_t e = gp + 16ull * (a < gn ? a : 0u);
    std::uint32_t en = 0;
    std::uint64_t ep = 0;
    if (!d(e, en) || !q(e + 8, ep) || ep == 0 || !d(ep + 0xa8ull * (b < en ? b : 0u) + 0x68, out.id)) {
        return out;
    }
    out.id_ok = RootIdOk(out.id);
    if (out.id_ok) {
        out.part = static_cast<std::int16_t>(out.id & 0xffffu);
        out.sub = static_cast<std::int32_t>(out.id) >> 16;
    }
    std::uint64_t parts = 0;
    std::uint64_t slot = 0;
    if (!q(r28 + 0x28, parts) || parts == 0 ||
        !q(parts + 8ull * static_cast<std::uint64_t>(static_cast<std::int64_t>(out.part)), slot) || slot == 0 ||
        !q(slot, out.provider) || out.provider == 0 || !q(out.provider, out.vtable) || out.vtable == 0) {
        return out;
    }
    q(out.vtable + 0x78, out.get);
    out.kind = RootKind::provider;
    return out;
}

// Row 403 (rows 313/375): why a copy's cap and hair hang still while it runs. Read from main.flat (capstone):
// - The game's place setter main+0x4c6580(actor, 0) - Director::Move's call for every copy, each frame its body
//   moves - is the TELEPORT form (w3 = 1 & ~x1 = 1 into main+0x4c6630): it queues the place at set+0x1d0, sets
//   set+0x228 |= 3 and marks the cloth holder: [set+0x1c8]+0x1f2 |= 0x80 (main+0x4c6710..0x4c6728).
// - Only the two holder updates read that bit (main+0x1466f8 and main+0x166f38; every other site keeps or sets it):
//   with it set they call main+0xb0f860(O, 1) BEFORE the cloth step (bl 0x148320 at main+0x1468ac / 0x1672c8) and
//   clear it (main+0x14662c / 0x166c08). main+0xb0f860 is the cloth's teleport reset: it reads the root again
//   into O+0x70 (so the step's "root last step" = the root now), zeroes the root velocity O+0xa0..a8 and the
//   entries' motion (main+0x14aa00 on each), main+0xb0f8e4..0xb0faac.
// - So on every frame the copy was moved its cloth is reset and the step's velocity (now - last) / dt is exactly 0
//   (owner-rc8 B 29913-30278: 9 of 11 copy samples v 0 0 0 while it ran; our Link, never teleported, has real v).
//   Our Link is only teleported on a real warp (the Player's own set-up sets the bit, main+0x2e72934).
// The fix keeps the game's reset for a real warp only: after a setter call that moved the copy no further than a
// step (kKeepMoveM), the bit is cleared, so the holder update steps the cloth from where its root was.
inline constexpr std::uint64_t kHolderState = 0x1f2;  // C: u8; bit 7 = "teleported": reset the cloth next update
inline constexpr std::uint8_t kTeleported = 0x80;
// The longest setter move that is still a step, not a warp. A copy's body moves at most a few cm a frame (rc8
// P65 mean 0.023 m) and even a long fall stays under 1 m a frame; a scene spawn, a park/unpark or a catch-up after
// lost samples is longer and keeps the game's reset (no whip of the cap across the jump).
inline constexpr float kKeepMoveM = 1.0f;

// The rule: a move from `last` (the place of the setter call before; none = first call, after a park or a new
// actor) to `now` keeps the cloth's motion when both are known, finite and at most kKeepMoveM apart.
inline bool KeepOnMove(const float* last, const float now[3]) {
    if (last == nullptr) {
        return false;
    }
    float sum = 0.0f;
    for (int i = 0; i < 3; ++i) {
        const float d = now[i] - last[i];
        if (!std::isfinite(d)) {
            return false;
        }
        sum += d * d;
    }
    return sum <= kKeepMoveM * kKeepMoveM;
}

enum class Kept {
    none,     // no cloth holder with lists: nothing to do
    cleared,  // the setter's teleport bit was set and is cleared now: the cloth keeps its motion
    unset,    // the bit was not set (nothing to undo)
    failed,   // a read or the write failed
};

// After a short setter move of `actor`: undo the setter's cloth reset mark (bit 7 of holder+0x1f2), nothing else.
inline Kept KeepMotion(const ReadFn& read, const WriteFn& write, std::uint64_t actor) {
    const std::uint64_t holder = Holder(read, actor);
    if (holder == 0) {
        return Kept::none;
    }
    std::uint8_t state = 0;
    if (!read(holder + kHolderState, &state, sizeof(state))) {
        return Kept::failed;
    }
    if ((state & kTeleported) == 0) {
        return Kept::unset;
    }
    state = static_cast<std::uint8_t>(state & ~kTeleported);
    return write(holder + kHolderState, &state, sizeof(state)) ? Kept::cleared : Kept::failed;
}

}  // namespace CoopCloth
