// SPDX-License-Identifier: GPL-3.0-or-later
// U15 r2: the clock's setter and Biggoron's day-time stamper share one svc caller (lichii/hook/coop_time_stamper.h).
// A result is the stamper's only when its call was the last one made.
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <optional>

#include "coop_time_stamper.h"

namespace {

constexpr std::uint64_t kMain = 0x8000000;
constexpr CoopTimeStamper::Layout kAt{0x100, 0x578, 0x28, 0x1000};
constexpr std::uint64_t kWorld = 0x20000000;
constexpr std::uint64_t kClock = 0x20001000;
constexpr std::uint64_t kVtable = 0x20002000;
constexpr std::uint64_t kNow = kMain + 0x800;  // in main's text
constexpr std::uint64_t kSetTime = kMain + 0x900;

class ClockGuest : public CoopPuppet::Guest {
public:
    ClockGuest() {
        words[kMain + kAt.world_mgr_ptr] = kWorld;
        words[kWorld + kAt.day_clock] = kClock;
        words[kClock] = kVtable;
        words[kVtable + kAt.now_slot] = kNow;
    }
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        const auto it = words.find(address);
        if (it == words.end() || size != 8) {
            return false;
        }
        std::memcpy(out, &it->second, 8);
        return true;
    }
    bool Write(std::uint64_t, const void*, std::size_t) override {
        return false;
    }
    std::map<std::uint64_t, std::uint64_t> words;
};

std::optional<CoopPuppet::Call> SetterCall() {
    CoopPuppet::Call c;
    c.function = kSetTime;
    return c;
}

}  // namespace

TEST_CASE("time stamper: its own call's x0 is the stamp") {
    ClockGuest guest;
    CoopTimeStamper::Stamper stamper;
    stamper.Want(kMain);
    const auto c = CoopTimeStamper::Turn(stamper, kAt, guest, false, 0, true, [] { return std::optional<CoopPuppet::Call>{}; });
    REQUIRE(c.has_value());
    CHECK(c->function == kNow);
    CHECK(c->x[0] == kClock);
    CoopTimeStamper::Turn(stamper, kAt, guest, true, 0x1'0000'0abcULL, true, [] { return std::optional<CoopPuppet::Call>{}; });
    CHECK(stamper.Take() == std::optional<std::uint32_t>(0xabc));
    CHECK_FALSE(stamper.Take().has_value());
}

TEST_CASE("time stamper: a call never made, then the setter's call: the setter's x0 is not the stamp") {
    ClockGuest guest;
    CoopTimeStamper::Stamper stamper;
    stamper.Want(kMain);
    auto none = [] { return std::optional<CoopPuppet::Call>{}; };
    // Turn 1: the stamper's call is returned but never made (the frame stopped at max_calls): no result comes.
    REQUIRE(CoopTimeStamper::Turn(stamper, kAt, guest, false, 0, true, none).has_value());
    // Turn 2: the setter has a call (a join, the hourly set) and makes it; its x0 comes back.
    const auto c = CoopTimeStamper::Turn(stamper, kAt, guest, false, 0, true, SetterCall);
    REQUIRE(c.has_value());
    CHECK(c->function == kSetTime);
    CoopTimeStamper::Turn(stamper, kAt, guest, true, 0x2000'0000ULL, true, none);
    CHECK_FALSE(stamper.Take().has_value());
    // The present thread asks again while the stamp is due; the next own call's x0 is kept.
    stamper.Want(kMain);
    REQUIRE(CoopTimeStamper::Turn(stamper, kAt, guest, false, 0, true, none).has_value());
    CoopTimeStamper::Turn(stamper, kAt, guest, true, 1234, true, none);
    CHECK(stamper.Take() == std::optional<std::uint32_t>(1234));
}

TEST_CASE("time stamper: the setter goes first only when time is shared") {
    ClockGuest guest;
    CoopTimeStamper::Stamper stamper;
    stamper.Want(kMain);
    const auto off = CoopTimeStamper::Turn(stamper, kAt, guest, false, 0, false, SetterCall);
    REQUIRE(off.has_value());
    CHECK(off->function == kNow);
}

TEST_CASE("time stamper: a clock slot outside main's text is never called") {
    ClockGuest guest;
    guest.words[kVtable + kAt.now_slot] = kMain + kAt.main_text_size;
    CoopTimeStamper::Stamper stamper;
    stamper.Want(kMain);
    CHECK_FALSE(CoopTimeStamper::Turn(stamper, kAt, guest, false, 0, true, [] { return std::optional<CoopPuppet::Call>{}; }).has_value());
    CoopTimeStamper::Turn(stamper, kAt, guest, true, 99, true, [] { return std::optional<CoopPuppet::Call>{}; });
    CHECK_FALSE(stamper.Take().has_value());
}
