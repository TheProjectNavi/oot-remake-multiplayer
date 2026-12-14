// Tests for the carry-chest-0130 log-only probe (lichii/hook/coop_lift_probe.h).
#include <doctest/doctest.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "coop_lift_probe.h"

namespace {

using CoopLiftProbe::kEveryUs;
using CoopLiftProbe::kMaxAfter;
using CoopLiftProbe::Timer;

struct Memory {
    std::map<std::uint64_t, std::uint64_t> words;
    CoopEventMember::ReadWord Reader() const {
        return [this](std::uint64_t at) -> std::optional<std::uint64_t> {
            const auto it = words.find(at);
            if (it == words.end()) return std::nullopt;
            return it->second;
        };
    }
};

}  // namespace

TEST_CASE("lift probe: one line before any lift, then nothing until a lift") {
    Timer t;
    CHECK_FALSE(t.Step(false, false, false, 0));   // (no Link read: nothing, not even the first line)
    CHECK(t.Step(false, false, true, 1) == std::optional<std::string>("before any lift"));
    for (std::uint64_t us = 2; us < 10 * kEveryUs; us += kEveryUs / 3) CHECK_FALSE(t.Step(false, false, true, us));
}

TEST_CASE("lift probe: a lift's end, then every kEveryUs until our Link's next event") {
    Timer t;
    std::uint64_t now = 0;
    CHECK(t.Step(false, false, true, now));        // before any lift
    CHECK_FALSE(t.Step(true, false, true, now += 1000));   // carried: nothing while held
    CHECK(t.Step(false, false, true, now += 1000) == std::optional<std::string>("lift 1 ended"));
    CHECK_FALSE(t.Step(false, false, true, now + kEveryUs - 1));
    CHECK(t.Step(false, false, true, now += kEveryUs) ==
          std::optional<std::string>("after lift 1, no event yet (1)"));
    CHECK(t.Step(false, false, true, now += kEveryUs) ==
          std::optional<std::string>("after lift 1, no event yet (2)"));
    CHECK(t.Step(false, true, true, now += 10) == std::optional<std::string>("an event began after lift 1"));
    CHECK_FALSE(t.Step(false, false, true, now += kEveryUs));   // (stopped: the event began)
    CHECK_FALSE(t.Step(false, true, true, now += kEveryUs));
}

TEST_CASE("lift probe: an event before any lift says nothing, a second lift counts on, the lines stop at kMaxAfter") {
    Timer t;
    std::uint64_t now = 0;
    CHECK(t.Step(false, false, true, now));
    CHECK_FALSE(t.Step(false, true, true, now += 1));
    CHECK_FALSE(t.Step(true, false, true, now += 1));
    CHECK(t.Step(false, false, true, now += 1) == std::optional<std::string>("lift 1 ended"));
    CHECK_FALSE(t.Step(true, false, true, now += 1));   // lifted again before any line: watching stops
    CHECK(t.Step(false, false, true, now += 1) == std::optional<std::string>("lift 2 ended"));
    unsigned lines = 0;
    for (unsigned i = 0; i < kMaxAfter + 10; ++i) {
        if (t.Step(false, false, true, now += kEveryUs)) ++lines;
    }
    CHECK(lines == kMaxAfter);
}

TEST_CASE("lift probe: the fields of a Player actor, '?' and 'none' where unread") {
    Memory m;
    const std::uint64_t actor = 0x10000, table = 0x20000, player = 0x30000, liftable = 0x40000;
    m.words[actor + 0x270] = table;
    m.words[table + 0x358] = player;
    m.words[table + 0x2c0] = liftable;
    m.words[player + 0x1850] = 0xffffffff00000007ull;   // (u32: the low word)
    m.words[player + 0xe5d] = 0x1234;                   // (u8)
    m.words[liftable + 0x28] = 3;
    const auto read = m.Reader();
    CHECK(CoopLiftProbe::IsPlayer(read, actor));
    CHECK_FALSE(CoopLiftProbe::IsPlayer(read, 0x50000));
    const std::string s = CoopLiftProbe::Fields(read, actor);
    CHECK(s.find("P+1850 0x7 ") != std::string::npos);
    CHECK(s.find("P+e5d 0x34;") != std::string::npos);
    CHECK(s.find("P+1854 ? ") != std::string::npos);
    CHECK(s.find("L+28 0x3 ") != std::string::npos);
    CHECK(s.find("lifter none") != std::string::npos);
    CHECK(s.find("rider none") != std::string::npos);
    CHECK(CoopLiftProbe::ManagerWord(read, 0) == "?");
    m.words[0x1000000 + 0x4c7e090] = 0x60000;
    m.words[0x60000] = 0x70000;
    m.words[0x70000 + 0x68] = 0;
    CHECK(CoopLiftProbe::ManagerWord(m.Reader(), 0x1000000) == "0");
}
