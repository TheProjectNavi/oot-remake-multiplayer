// SPDX-License-Identifier: GPL-3.0-or-later
// Each player's Navi glow on her halo (hookshot/src/coop_navi_glow.h, patch 0054's wrap).
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

#include "coop_navi_glow.h"

using namespace CoopNaviGlow;

namespace {

// A guest: 8-byte words and a byte area for the override's floats.
struct Fake {
    std::map<std::uint64_t, std::uint64_t> words;
    std::map<std::uint64_t, std::array<float, 3>> floats;
    int writes = 0;
    auto Read() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            const auto it = words.find(a);
            if (it == words.end() || n != sizeof(std::uint64_t)) return false;
            std::memcpy(out, &it->second, n);
            return true;
        };
    }
    auto Write() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            if (n != sizeof(std::array<float, 3>)) return false;
            std::array<float, 3> f{};
            std::memcpy(f.data(), in, n);
            floats[a] = f;
            ++writes;
            return true;
        };
    }
    // An executor whose event belongs to `user`; returns the wrap's x0..x2 (x1 the event + 0xb8, x2 `bits`).
    std::array<std::uint64_t, 32> Emit(std::uint64_t executor, std::uint64_t event, std::uint64_t user,
                                       std::uint64_t bits) {
        words[executor + addr::kExecutorEvent] = event;
        words[event + addr::kEventUser] = user;
        std::array<std::uint64_t, 32> x{};
        x[0] = executor;
        x[1] = event + 0xb8;
        x[2] = bits;
        return x;
    }
};

constexpr std::uint64_t kOurs = 0x10000;
constexpr std::uint64_t kFairy2 = 0x20000;
constexpr std::uint64_t kOther = 0x30000;  // any other ELink user (Link, an enemy, a torch)

}  // namespace

TEST_CASE("navi glow: a Navi user's effect gets her player's glow, bit 0 set") {
    Table t;
    const std::vector<Entry> e{{kOurs, 0xFF0000}, {kFairy2, 0x2A1050}};
    t.Set(e);
    Fake g;
    auto x = g.Emit(0x1000, 0x2000, kOurs, 0);
    CHECK(Apply(t, x.data(), g.Read(), g.Write()));
    CHECK(x[2] == 1);
    CHECK(g.floats[0x2000 + 0xb8] == std::array<float, 3>{1.0f, 0.0f, 0.0f});
    // The other player's fairy: her own colour, not ours (per actor: each event's owner).
    auto y = g.Emit(0x1100, 0x2100, kFairy2, 2);
    CHECK(Apply(t, y.data(), g.Read(), g.Write()));
    CHECK(y[2] == 3);  // (bit 1, the game's alpha, kept)
    const auto f = g.floats[0x2100 + 0xb8];
    CHECK(f[0] == doctest::Approx(0x2A / 255.0));
    CHECK(f[1] == doctest::Approx(0x10 / 255.0));
    CHECK(f[2] == doctest::Approx(0x50 / 255.0));
}

TEST_CASE("navi glow: every other effect, a game colour and a failed read are untouched") {
    Table t;
    const std::vector<Entry> e{{kOurs, 0x00FF00}};
    t.Set(e);
    Fake g;
    auto other = g.Emit(0x1000, 0x2000, kOther, 0);
    CHECK_FALSE(Apply(t, other.data(), g.Read(), g.Write()));
    CHECK(other[2] == 0);
    auto game_colour = g.Emit(0x1100, 0x2100, kOurs, 1);  // the game set its own (bit 0): kept
    CHECK_FALSE(Apply(t, game_colour.data(), g.Read(), g.Write()));
    std::array<std::uint64_t, 32> unread{};
    unread[0] = 0x9000;  // no event there
    unread[1] = 0x90b8;
    CHECK_FALSE(Apply(t, unread.data(), g.Read(), g.Write()));
    CHECK(unread[2] == 0);
    CHECK(g.writes == 0);
}

TEST_CASE("navi glow: an empty table (solo with no glow chosen, wrap missing, off) never reads") {
    Table t;
    Fake g;
    int reads = 0;
    auto x = g.Emit(0x1000, 0x2000, kOurs, 0);
    CHECK_FALSE(Apply(t, x.data(), [&](std::uint64_t, void*, std::size_t) { return ++reads, false; }, g.Write()));
    CHECK(reads == 0);
    CHECK(t.Empty());
    // Set, then cleared again (the glow unset, the fairy gone): the game's colour again.
    const std::vector<Entry> e{{kOurs, 0x123456}};
    t.Set(e);
    CHECK(t.Find(kOurs) == 0x123456u);
    t.Set({});
    CHECK_FALSE(t.Find(kOurs).has_value());
    CHECK(t.Empty());
    CHECK_FALSE(t.Find(0).has_value());
}

TEST_CASE("navi glow: an actor's ELink user is [[[actor + 0x270] + 0x68] + 0x70]") {
    Fake g;
    g.words[0x5000 + 0x270] = 0x6000;
    g.words[0x6000 + 0x68] = 0x7000;
    g.words[0x7000 + 0x70] = kFairy2;
    CHECK(UserOf(0x5000, g.Read()) == kFairy2);
    CHECK(UserOf(0, g.Read()) == 0);
    CHECK(UserOf(0x5100, g.Read()) == 0);  // (nothing there)
}

TEST_CASE("navi glow: the glow's floats are each channel / 255") {
    CHECK(Floats(0xFFFFFF) == std::array<float, 3>{1.0f, 1.0f, 1.0f});
    CHECK(Floats(0x000000) == std::array<float, 3>{0.0f, 0.0f, 0.0f});
    CHECK(Floats(0x8000FF)[0] == doctest::Approx(128 / 255.0));
}

namespace {

// Row 354: a guest of bytes for the frame pass (words, the event's bits, the executor's floats and flag byte).
struct Mem {
    std::map<std::uint64_t, std::uint8_t> bytes;
    int writes = 0;
    void Put(std::uint64_t a, const void* in, std::size_t n) {
        const auto* p = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < n; ++i) bytes[a + i] = p[i];
    }
    void Word(std::uint64_t a, std::uint64_t v) { Put(a, &v, sizeof v); }
    void Erase(std::uint64_t a, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) bytes.erase(a + i);
    }
    auto Read() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            auto* p = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < n; ++i) {
                const auto it = bytes.find(a + i);
                if (it == bytes.end()) return false;
                p[i] = it->second;
            }
            return true;
        };
    }
    auto Write() {
        return [this](std::uint64_t a, const void* in, std::size_t n) {
            ++writes;
            Put(a, in, n);
            return true;
        };
    }
    // A running effect: its executor (multiplier 1, 1, 1, flags 0), event and owner; `game_bits` the event's own.
    void Effect(std::uint64_t executor, std::uint64_t event, std::uint64_t user, std::uint32_t game_bits = 0) {
        Word(executor + addr::kExecutorEvent, event);
        Word(event + addr::kEventUser, user);
        const std::uint32_t zero = 0;
        Put(event + addr::kEventBitsA, &game_bits, sizeof game_bits);
        Put(event + addr::kEventBitsB, &zero, sizeof zero);
        const std::array<float, 3> one{1.0f, 1.0f, 1.0f};
        Put(executor + addr::kExecutorColour, one.data(), sizeof one);
        const std::uint8_t flags = 0x10;  // (another bit of the game's, kept)
        Put(executor + addr::kExecutorFlags, &flags, sizeof flags);
    }
    std::array<float, 3> Colour(std::uint64_t executor) {
        std::array<float, 3> f{};
        Read()(executor + addr::kExecutorColour, f.data(), sizeof f);
        return f;
    }
    std::uint8_t Flags(std::uint64_t executor) { return bytes[executor + addr::kExecutorFlags]; }
};

}  // namespace

TEST_CASE("navi glow (row 354): a halo emitted BEFORE its Navi was listed is tinted by the frame pass") {
    Mem m;
    Seen seen;
    Live live;
    // The halo starts with her actor; nobody chose a glow yet: the wrap notes it, tints nothing.
    m.Effect(0x1000, 0x2000, kOurs);
    m.Effect(0x1100, 0x2100, kOther);  // Link's sword trail: never touched
    seen.Note(0x1000);
    seen.Note(0x1100);
    seen.Note(0);  // (no executor: not noted)
    CHECK(seen.Count() == 2);
    CHECK(live.Frame({}, seen, m.Read(), m.Write()).kept == 0);
    // The player picks the Dark glow in the menu: the running halo gets it now, as the game's override would.
    const std::vector<Entry> e{{kOurs, 0x6A40C0}};
    const Live::Counts c = live.Frame(e, seen, m.Read(), m.Write());
    CHECK(c.kept == 1);
    CHECK(c.tinted == 1);
    CHECK(m.Colour(0x1000)[0] == doctest::Approx(0x6A / 255.0));
    CHECK(m.Colour(0x1000)[1] == doctest::Approx(0x40 / 255.0));
    CHECK(m.Colour(0x1000)[2] == doctest::Approx(0xC0 / 255.0));
    CHECK(m.Flags(0x1000) == (0x10 | addr::kExecutorColourOn));
    CHECK(m.Colour(0x1100) == std::array<float, 3>{1.0f, 1.0f, 1.0f});
    CHECK(m.Flags(0x1100) == 0x10);
    // Next frames: nothing new to write.
    const int writes = m.writes;
    CHECK(live.Frame(e, seen, m.Read(), m.Write()).tinted == 1);
    CHECK(m.writes == writes);
    // The game clears bit 1 (its one-shot path): put back the next frame.
    m.bytes[0x1000 + addr::kExecutorFlags] = 0x10;
    live.Frame(e, seen, m.Read(), m.Write());
    CHECK(m.Flags(0x1000) == (0x10 | addr::kExecutorColourOn));
}

TEST_CASE("navi glow (row 354): a puppet's fairy spawned before she was listed, a game colour, an ended effect") {
    Mem m;
    Seen seen;
    Live live;
    const std::vector<Entry> ours{{kOurs, 0xFF0000}};
    m.Effect(0x1000, 0x2000, kOurs);
    seen.Note(0x1000);
    live.Frame(ours, seen, m.Read(), m.Write());
    // P2's fairy spawns: her halo is emitted (noted) a frame before the frame pass lists her user.
    m.Effect(0x3000, 0x4000, kFairy2);
    m.Effect(0x3100, 0x4100, kFairy2, 1);  // an effect whose colour the game set itself (bit 0): kept
    seen.Note(0x3000);
    seen.Note(0x3100);
    live.Frame(ours, seen, m.Read(), m.Write());  // (not listed yet: passed over)
    const std::vector<Entry> both{{kOurs, 0xFF0000}, {kFairy2, 0x6A40C0}};
    const Live::Counts c = live.Frame(both, seen, m.Read(), m.Write());  // the list changed: the ring read again
    CHECK(c.kept == 3);
    CHECK(c.tinted == 2);
    CHECK(m.Colour(0x3000)[2] == doctest::Approx(0xC0 / 255.0));
    CHECK(m.Colour(0x1000) == std::array<float, 3>{1.0f, 0.0f, 0.0f});
    CHECK(m.Colour(0x3100) == std::array<float, 3>{1.0f, 1.0f, 1.0f});
    CHECK(m.Flags(0x3100) == 0x10);
    // The halo ends (its executor freed, the memory used for something else): dropped, never written again.
    m.Word(0x1000 + addr::kExecutorEvent, 0x9999000);
    const int writes = m.writes;
    CHECK(live.Frame(both, seen, m.Read(), m.Write()).kept == 2);
    CHECK(m.writes == writes);
    // P2 leaves (no longer listed): her effects are dropped unwritten (her actor may be gone).
    CHECK(live.Frame(ours, seen, m.Read(), m.Write()).kept == 0);
    CHECK(m.writes == writes);
}

TEST_CASE("navi glow (row 354): a glow unset again puts a tinted halo back to the game's colour") {
    Mem m;
    Seen seen;
    Live live;
    Table t;
    m.Effect(0x1000, 0x2000, kOurs);
    seen.Note(0x1000);
    live.Frame(std::vector<Entry>{{kOurs, 0x00FF00}}, seen, m.Read(), m.Write());
    CHECK(m.Colour(0x1000) == std::array<float, 3>{0.0f, 1.0f, 0.0f});
    const std::vector<Entry> neutral{{kOurs, kNeutral}};
    t.Set(neutral);
    CHECK_FALSE(t.Find(kOurs).has_value());  // (the wrap: the game's colour at a new emit)
    const Live::Counts c = live.Frame(neutral, seen, m.Read(), m.Write());
    CHECK(c.tinted == 0);
    CHECK(c.kept == 1);
    CHECK(m.Colour(0x1000) == std::array<float, 3>{1.0f, 1.0f, 1.0f});
    const int writes = m.writes;
    live.Frame(neutral, seen, m.Read(), m.Write());
    CHECK(m.writes == writes);  // (once)
}

TEST_CASE("navi glow (row 354): the ring keeps the newest executors only") {
    Seen seen;
    for (std::uint64_t i = 1; i <= kSeen + 5; ++i) seen.Note(i * 0x10);
    CHECK(seen.Count() == kSeen + 5);
    CHECK(seen.At(kSeen + 4) == (kSeen + 5) * 0x10);
    CHECK(seen.At(4) == seen.At(kSeen + 4));  // (the oldest, n = 4, overwritten)
}
