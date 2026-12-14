// SPDX-License-Identifier: GPL-3.0-or-later
// CoopMagicRecord (owner5c U1): a Player's magic record found as the game keeps it, and the value all records hold.
#include <doctest/doctest.h>

#include <cstring>
#include <map>
#include <vector>

#include "coop_magic_record.h"

namespace {

// Guest memory as pages of bytes; a page not there cannot be read.
struct FakeMemory {
    std::map<std::uint64_t, std::vector<std::uint8_t>> pages;  // page base -> 0x1000 bytes
    void Map(std::uint64_t base) { pages[base].assign(0x1000, 0); }
    void Put(std::uint64_t at, const void* in, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) pages.at((at + i) & ~0xfffull)[(at + i) & 0xfff] = static_cast<const std::uint8_t*>(in)[i];
    }
    void Put64(std::uint64_t at, std::uint64_t v) { Put(at, &v, 8); }
    void Put32(std::uint64_t at, std::uint32_t v) { Put(at, &v, 4); }
    bool Read(std::uint64_t at, void* out, std::size_t n) const {
        for (std::size_t i = 0; i < n; ++i) {
            const auto p = pages.find((at + i) & ~0xfffull);
            if (p == pages.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = p->second[(at + i) & 0xfff];
        }
        return true;
    }
};

// An actor at 0x10000 whose components list (0x20000) points to two components; the second holds the record.
FakeMemory WithRecord(std::uint64_t record_at, std::int32_t value) {
    FakeMemory m;
    for (const std::uint64_t b : {0x10000ull, 0x20000ull, 0x30000ull, 0x31000ull, 0x40000ull, 0x41000ull}) m.Map(b);
    m.Put64(0x10000 + CoopMagicRecord::kComponents, 0x20000);
    m.Put64(0x20000, 0x30000);
    m.Put64(0x20008, 0x40000);
    m.Put64(0x20010, 0x30000);  // a component listed twice is searched once
    m.Put32(record_at, CoopMagicRecord::kMP);
    m.Put32(record_at + 4, CoopMagicRecord::kMPMax);
    m.Put32(record_at + 12, static_cast<std::uint32_t>(value));
    return m;
}

}  // namespace

TEST_CASE("magic record: the value is 0xc past the MP / MPMax key (v4 writes.rs magic_key_at)") {
    std::vector<std::uint8_t> b(0x100, 0);
    CHECK_FALSE(CoopMagicRecord::ValueAt(b.data(), b.size()));
    const std::uint32_t key[4] = {CoopMagicRecord::kMP, CoopMagicRecord::kMPMax, 0, 480};
    std::memcpy(b.data() + 0x40, key, sizeof key);
    REQUIRE(CoopMagicRecord::ValueAt(b.data(), b.size()));
    CHECK(*CoopMagicRecord::ValueAt(b.data(), b.size()) == 0x4c);
    std::vector<std::uint8_t> edge(0x100, 0);
    std::memcpy(edge.data() + 0xf0, key, sizeof key);  // the last place with room for the value
    CHECK(*CoopMagicRecord::ValueAt(edge.data(), edge.size()) == 0xfc);
    std::vector<std::uint8_t> odd(0x100, 0);
    std::memcpy(odd.data() + 0x42, key, sizeof key);  // not 4-aligned: not the game's record
    CHECK_FALSE(CoopMagicRecord::ValueAt(odd.data(), odd.size()));
}

TEST_CASE("magic record: found in a component the actor's list points to, across a page") {
    const FakeMemory m = WithRecord(0x40ff8, 300);  // key in one page, the value in the next
    const auto read = [&m](std::uint64_t a, void* out, std::size_t n) { return m.Read(a, out, n); };
    const auto at = CoopMagicRecord::Find(read, 0x10000);
    REQUIRE(at);
    CHECK(*at == 0x40ff8 + 0xc);
    CHECK(CoopMagicRecord::StillThere(read, *at));
    CHECK_FALSE(CoopMagicRecord::StillThere(read, *at + 4));
    CHECK_FALSE(CoopMagicRecord::Find(read, 0));
    CHECK_FALSE(CoopMagicRecord::Find(read, 0x50000));  // no actor there
}

TEST_CASE("magic record: an unreadable page ends a component's search, not the whole search") {
    FakeMemory m = WithRecord(0x40100, 60);
    m.pages.erase(0x31000);  // the first component's second page is gone
    const auto read = [&m](std::uint64_t a, void* out, std::size_t n) { return m.Read(a, out, n); };
    const auto at = CoopMagicRecord::Find(read, 0x10000);
    REQUIRE(at);
    CHECK(*at == 0x4010c);
}

TEST_CASE("magic record: the agreed value is ours, another player's Player never moves it (owner5c P1 300 vs 60)") {
    CoopMagicRecord::Agreed a;
    CHECK(a.Step(300, {}) == 300);
    CHECK(a.Step(180, {}) == 180);  // our spell: ours wins, the copy's 300 is written over
    CHECK(a.Step(60, {}) == 60);
}

TEST_CASE("magic record: a local seat's own change is the shared value, both changes in one frame kept") {
    CoopMagicRecord::Agreed a;
    CHECK(a.Step(480, {480}) == 480);
    CHECK(a.Step(480, {420}) == 420);  // the seat cast: all take 420
    CHECK(a.Step(420, {420}) == 420);
    CHECK(a.Step(300, {360}) == 240);  // both cast in one frame (-120, -60): both spends kept (review nit 2)
    a.Forget();
    CHECK(a.Step(240, {480}) == 240);  // nothing agreed yet: ours
}

TEST_CASE("magic record: two seats' changes add up, within 0 and the top value read") {
    CoopMagicRecord::Agreed a;
    CHECK(a.Step(200, {200, 200}) == 200);
    CHECK(a.Step(200, {140, 80}) == 20);    // two seats cast (-60, -120)
    CHECK(a.Step(0, {0, 20}) == 0);         // ours and one seat -20 each from 20: the sum stays at 0
    CHECK(a.Step(480, {480, 0}) == 480);    // two jars filling to the top: never past the top read
}

TEST_CASE("magic record: our own record's watch says each change and a rise back after a drop") {
    CoopMagicRecord::RecordWatch w;
    REQUIRE(w.See(480, 1000).has_value());   // first reading
    CHECK_FALSE(w.See(480, 1016).has_value());
    const auto drop = w.See(360, 1100);
    REQUIRE(drop.has_value());
    CHECK(drop->find("480 -> 360") != std::string::npos);
    CHECK(drop->find("went back up") == std::string::npos);
    const auto back = w.See(480, 1200);      // put back to the value before the drop, 100 ms later
    REQUIRE(back.has_value());
    CHECK(back->find("went back up 100 ms") != std::string::npos);
    w.See(360, 5000);
    const auto jar = w.See(480, 9000);       // a jar long after: a plain change
    REQUIRE(jar.has_value());
    CHECK(jar->find("went back up") == std::string::npos);
}

TEST_CASE("magic record: the \"went back up\" lines are throttled to one a second, capped, and count the bounces") {
    CoopMagicRecord::RecordWatch w;
    w.See(480, 1000);
    int lines = 0;
    std::string last;
    for (int i = 0; i < 200; ++i) {   // a bounce every 10 ms for 2 s: 200 rises
        const std::uint64_t t = 1010 + i * 10;
        w.See(360, t);
        if (const auto b = w.See(480, t + 5)) {
            if (b->find("went back up") != std::string::npos) { ++lines; last = *b; }
        }
    }
    CHECK(lines >= 1);
    CHECK(lines <= 3);   // 2 s of bounces: one line a second
    // the count in the line is the running total, not the lines said
    CHECK(last.find("so far") != std::string::npos);
    // the total cap: bounces spread 1.1 s apart say at most kBackLines lines
    CoopMagicRecord::RecordWatch c;
    c.See(480, 1);
    int said = 0;
    for (int i = 0; i < 100; ++i) {
        const std::uint64_t t = 10000 + i * 1100;
        c.See(360, t);
        const auto b = c.See(480, t + 5);
        if (b && b->find("went back up") != std::string::npos) ++said;
    }
    CHECK(said == CoopMagicRecord::RecordWatch::kBackLines);
}
