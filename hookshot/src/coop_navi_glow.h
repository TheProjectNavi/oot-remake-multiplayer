// SPDX-License-Identifier: GPL-3.0-or-later
// Each player's Navi glow colour on her halo (row 316, docs/puppet.md "Fairy"). Patch 0054 wraps xlink2's ELink user
// override (hos_coop_navi_glow.h, main+0x105f60); this is the module's side, header only so a unit test runs it.
//
// The halo is an effect (the vfx3 emitter set Npc_Navi_Wait_*), not a texture: the game tints an effect by the
// xlink2 event's override colour (event + 0xb8, bit 0 of the override bits), multiplied into the asset's Red/Green/
// Blue and the emitter set's colour at the emit and every frame (reports/navi-white-0121-2.md, read from main).
// Every frame the module lists the Navi ELink users it knows with their player's glow (Table::Set): our own Npc_Navi
// (solo too) and each puppet's fairy (Dm_Npc_Navi_Look<k>, CoopFairy::FairyActor). The wrap (Apply, phase 0, any
// game thread) finds the event's owner in that list and writes the glow into the override. Unset glow: no entry, the
// game's colour. A colour the game set itself (bit 0 already set) is kept.
//
// Row 354 (rc8: the glow never showed): the halo is a LOOPING effect, emitted once when her actor starts. The wrap
// tints only at that emit, so a glow chosen later in the menu, and a puppet's fairy whose halo was emitted before the
// frame listed her ELink user, kept the game's white halo. Live (below) tints the halos that are already running: the
// wrap notes every executor it sees (Seen), the frame pass keeps those of a listed Navi user and writes the glow where
// the game's own override (main+0x105f60 bit 0, main+0x1061fc) does: the executor's multiplier +0xf0..+0xf8 and bit 1
// of its +0x141, which the every-frame calc (main+0x10a3bc tbnz #1 -> main+0x10a82c..0x10a8f4) multiplies into the
// emitter set's colour.
//
// The halo is drawn additive: the tint can make it any hue and dimmer, never darker than what is behind it. Its core
// is far brighter than its rim (row 358: a mid violet tint still clipped to white up close), so a glow's hue holds in
// the core only when the glow is dark: the Dark preset's 1A0640 (coop_look.h) shows as a dim violet light.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace CoopNaviGlow {

namespace addr {
// The asset executor's event (SystemELink::allocAssetExecutor main+0xb02ca0 stores it at +0x18).
inline constexpr std::uint64_t kExecutorEvent = 0x18;
// The event's owner, the xlink2 user it was emitted on (searchAndEmit main+0x440798).
inline constexpr std::uint64_t kEventUser = 0x28;
// An actor's ELink user: [[[actor + kActorXLink] + kXLinkComponents] + kComponentsELinkUser] (docs/protocol.md
// LINK_EFFECT; the same user searchAndEmit gets as x0).
inline constexpr std::uint64_t kActorXLink = 0x270;
inline constexpr std::uint64_t kXLinkComponents = 0x68;
inline constexpr std::uint64_t kComponentsELinkUser = 0x70;
// The override bits: bit 0 the colour (three floats at x1), bit 1 the alpha (x1 + 0xc, left alone).
inline constexpr std::uint64_t kOverrideColour = 1;
// The event's own override bits (the emit's w2 = [event + 0x1ac] | [event + 0x1b0], main+0x10e7c4's caller).
inline constexpr std::uint64_t kEventBitsA = 0x1ac;
inline constexpr std::uint64_t kEventBitsB = 0x1b0;
// The executor's colour multiplier (three floats) and its flag byte; bit 1 of it: the calc applies the multiplier
// (the override's bit 0 path main+0x1061fc: str [x22,#0xf0..#0xf8], strb ([x22,#0x141] | 2)).
inline constexpr std::uint64_t kExecutorColour = 0xf0;
inline constexpr std::uint64_t kExecutorFlags = 0x141;
inline constexpr std::uint8_t kExecutorColourOn = 2;
}  // namespace addr

// Our own Navi and up to 16 players' fairies.
inline constexpr std::size_t kEntries = 17;

struct Entry {
    std::uint64_t user = 0;  // the ELink user (0: none)
    std::uint32_t rgb = 0;   // 0xRRGGBB, or kNeutral
};
// A live Navi whose player has no glow (now): the wrap leaves her alone, the frame pass puts a halo it tinted back
// to the game's colour (multiplier 1, 1, 1).
inline constexpr std::uint32_t kNeutral = 0x80000000u;

// The glow as the override's three floats (each channel / 255: the game's own colour params are 0..1 multipliers).
inline std::array<float, 3> Floats(std::uint32_t rgb) {
    return {static_cast<float>(rgb >> 16 & 0xFF) / 255.0f, static_cast<float>(rgb >> 8 & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f};
}

// Set: the frame thread. Find: any thread (the wrap runs on the game's effect threads). A slot is cleared before its
// colour changes, so a reader never pairs a user with another user's colour.
class Table {
public:
    void Set(std::span<const Entry> entries) {
        for (std::size_t i = 0; i < kEntries; ++i) {
            const Entry e = i < entries.size() ? entries[i] : Entry{};
            if (users_[i].load(std::memory_order_relaxed) == e.user &&
                rgb_[i].load(std::memory_order_relaxed) == e.rgb) {
                continue;
            }
            users_[i].store(0, std::memory_order_release);
            rgb_[i].store(e.rgb, std::memory_order_release);
            users_[i].store(e.user, std::memory_order_release);
        }
    }
    std::optional<std::uint32_t> Find(std::uint64_t user) const {
        if (user == 0) {
            return std::nullopt;
        }
        for (std::size_t i = 0; i < kEntries; ++i) {
            if (users_[i].load(std::memory_order_acquire) == user) {
                const std::uint32_t rgb = rgb_[i].load(std::memory_order_acquire);
                if (users_[i].load(std::memory_order_acquire) == user) {
                    if (rgb & kNeutral) {
                        return std::nullopt;
                    }
                    return rgb;
                }
            }
        }
        return std::nullopt;
    }
    bool Empty() const {
        for (const auto& u : users_) {
            if (u.load(std::memory_order_relaxed) != 0) {
                return false;
            }
        }
        return true;
    }

private:
    std::array<std::atomic<std::uint64_t>, kEntries> users_{};
    std::array<std::atomic<std::uint32_t>, kEntries> rgb_{};
};

// An actor's ELink user (0 when any step reads nothing). read(address, out, size) -> bool.
template <typename Read>
std::uint64_t UserOf(std::uint64_t actor, Read&& read) {
    std::uint64_t a = 0;
    if (actor == 0 || !read(actor + addr::kActorXLink, &a, sizeof a) || a == 0 ||
        !read(a + addr::kXLinkComponents, &a, sizeof a) || a == 0 ||
        !read(a + addr::kComponentsELinkUser, &a, sizeof a)) {
        return 0;
    }
    return a;
}

// The wrap's phase 0 (x: x0 the executor, x1 the event + 0xb8, x2 its override bits). True when it tinted: the glow's
// floats are at x1 and bit 0 of x2 is set. Nothing is touched for any other user, when the game set its own colour,
// or when a read fails. write(address, in, size) -> bool.
template <typename Read, typename Write>
bool Apply(const Table& table, std::uint64_t* x, Read&& read, Write&& write) {
    if (table.Empty() || x[0] == 0 || x[1] == 0 || (x[2] & addr::kOverrideColour) != 0) {
        return false;
    }
    std::uint64_t event = 0;
    std::uint64_t user = 0;
    if (!read(x[0] + addr::kExecutorEvent, &event, sizeof event) || event == 0 ||
        !read(event + addr::kEventUser, &user, sizeof user)) {
        return false;
    }
    const std::optional<std::uint32_t> rgb = table.Find(user);
    if (!rgb) {
        return false;
    }
    const std::array<float, 3> f = Floats(*rgb);
    if (!write(x[1], f.data(), sizeof f)) {
        return false;
    }
    x[2] |= addr::kOverrideColour;
    return true;
}

// Row 354: every executor the wrap saw (any user; Note at the wrap, any thread), newest last. The frame pass reads it
// for a Navi user's halos that were emitted before it listed her, or before her player chose a glow.
inline constexpr std::size_t kSeen = 1024;
class Seen {
public:
    void Note(std::uint64_t executor) {
        if (executor == 0) {
            return;
        }
        const std::uint64_t n = next_.fetch_add(1, std::memory_order_acq_rel);
        ring_[n % kSeen].store(executor, std::memory_order_release);
    }
    std::uint64_t Count() const { return next_.load(std::memory_order_acquire); }
    std::uint64_t At(std::uint64_t n) const { return ring_[n % kSeen].load(std::memory_order_acquire); }

private:
    std::array<std::atomic<std::uint64_t>, kSeen> ring_{};
    std::atomic<std::uint64_t> next_{0};
};

// Row 354: the frame pass (frame thread only). Keeps the executors of the listed Navi users and every frame writes
// their player's glow into each, as the game's override does; a game colour (the event's bit 0) is left alone. An
// executor is used only while it still leads to its user ([executor + 0x18] the event, [event + 0x28] the user): an
// effect that ended is dropped, never written. A user no longer listed is dropped unwritten (her actor may be gone);
// a listed user with kNeutral gets 1, 1, 1 back on the halos that were tinted.
inline constexpr std::size_t kLive = 64;
class Live {
public:
    struct Counts {
        std::size_t kept = 0;    // executors kept
        std::size_t tinted = 0;  // of them, in a glow now
    };
    template <typename Read, typename Write>
    Counts Frame(std::span<const Entry> entries, const Seen& seen, Read&& read, Write&& write) {
        const std::uint64_t to = seen.Count();
        std::uint64_t from = SameUsers(entries) ? scanned_ : 0;
        if (to - std::min(to, from) > kSeen) {
            from = to - kSeen;
        }
        for (std::uint64_t n = from; n < to; ++n) {
            Add(seen.At(n), entries, read);
        }
        scanned_ = to;
        Counts c;
        std::size_t j = 0;
        for (std::size_t i = 0; i < n_; ++i) {
            Kept k = kept_[i];
            const Entry* e = EntryOf(entries, k.user);
            std::uint64_t event = 0;
            std::uint64_t user = 0;
            if (e == nullptr || !read(k.executor + addr::kExecutorEvent, &event, sizeof event) || event == 0 ||
                !read(event + addr::kEventUser, &user, sizeof user) || user != k.user) {
                continue;  // her actor or the effect is gone: dropped, not written
            }
            std::uint32_t a = 0;
            std::uint32_t b = 0;
            if (!read(event + addr::kEventBitsA, &a, sizeof a) || !read(event + addr::kEventBitsB, &b, sizeof b)) {
                continue;
            }
            if (((a | b) & addr::kOverrideColour) == 0) {  // (a colour the game set itself is kept)
                if ((e->rgb & kNeutral) == 0) {
                    if (Put(k.executor, Floats(e->rgb), read, write)) {
                        k.tinted = true;
                        ++c.tinted;
                    }
                } else if (k.tinted && Put(k.executor, {1.0f, 1.0f, 1.0f}, read, write)) {
                    k.tinted = false;
                }
            }
            kept_[j++] = k;
        }
        n_ = j;
        c.kept = n_;
        return c;
    }

private:
    struct Kept {
        std::uint64_t executor = 0;
        std::uint64_t user = 0;
        bool tinted = false;
    };
    static const Entry* EntryOf(std::span<const Entry> entries, std::uint64_t user) {
        for (const Entry& e : entries) {
            if (e.user != 0 && e.user == user) {
                return &e;
            }
        }
        return nullptr;
    }
    // The users listed changed (one more, one gone): the whole ring is read again for the new ones.
    bool SameUsers(std::span<const Entry> entries) {
        std::array<std::uint64_t, kEntries> now{};
        for (std::size_t i = 0; i < entries.size() && i < kEntries; ++i) {
            now[i] = entries[i].user;
        }
        const bool same = now == users_;
        users_ = now;
        return same;
    }
    template <typename Read>
    void Add(std::uint64_t executor, std::span<const Entry> entries, Read&& read) {
        if (executor == 0 || n_ == kLive) {
            return;
        }
        for (std::size_t i = 0; i < n_; ++i) {
            if (kept_[i].executor == executor) {
                return;
            }
        }
        std::uint64_t event = 0;
        std::uint64_t user = 0;
        if (!read(executor + addr::kExecutorEvent, &event, sizeof event) || event == 0 ||
            !read(event + addr::kEventUser, &user, sizeof user) || user == 0) {
            return;
        }
        if (EntryOf(entries, user) != nullptr) {
            kept_[n_++] = {executor, user, false};
        }
    }
    // The game's override, bit 0: the multiplier, then bit 1 of the flags (each written only when it differs).
    template <typename Read, typename Write>
    static bool Put(std::uint64_t executor, const std::array<float, 3>& f, Read&& read, Write&& write) {
        std::array<float, 3> now{};
        if (!read(executor + addr::kExecutorColour, now.data(), sizeof now)) {
            return false;
        }
        if (now != f && !write(executor + addr::kExecutorColour, f.data(), sizeof f)) {
            return false;
        }
        std::uint8_t flags = 0;
        if (!read(executor + addr::kExecutorFlags, &flags, sizeof flags)) {
            return false;
        }
        if ((flags & addr::kExecutorColourOn) == 0) {
            flags = static_cast<std::uint8_t>(flags | addr::kExecutorColourOn);
            if (!write(executor + addr::kExecutorFlags, &flags, sizeof flags)) {
                return false;
            }
        }
        return true;
    }

    std::array<Kept, kLive> kept_{};
    std::size_t n_ = 0;
    std::uint64_t scanned_ = 0;
    std::array<std::uint64_t, kEntries> users_{};
};

// The module's one table and ring.
inline Table& TheTable() {
    static Table table;
    return table;
}
inline Seen& TheSeen() {
    static Seen seen;
    return seen;
}

}  // namespace CoopNaviGlow
