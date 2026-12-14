// SPDX-License-Identifier: GPL-3.0-or-later
//
// U15 (Biggoron's Claim Check wait, docs/items.md "The adult trade follows the item"): the calc thread side of
// CoopTime::WantDayTimeStamp, and the turn of the one svc caller it shares with the clock's setter (coop_time.cpp).
// Header only, so tests/lichii/time_stamper_test.cpp runs the turn order with a fake guest.
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>

#include "coop_puppet.h"

namespace CoopTimeStamper {

// Where the game's own stamp node finds its clock (coop_time.cpp has the values).
struct Layout {
    std::uint64_t world_mgr_ptr = 0;   // main + this: the WorldMgr pointer
    std::uint64_t day_clock = 0;       // WorldMgr + this: the day clock object
    std::uint64_t now_slot = 0;        // the clock's vtable + this: the function the stamp node calls
    std::uint64_t main_text_size = 0;  // a slot outside main's text is not called
};

// Calls the clock the game's own stamp node reads, with the node's own object, and keeps the low word of its x0
// for the present thread.
class Stamper {
public:
    void Want(std::uint64_t main) {
        std::lock_guard lock(mutex_);
        main_ = main;
        wanted_ = main != 0;
    }
    std::optional<std::uint32_t> Take() {
        std::lock_guard lock(mutex_);
        const auto v = value_;
        value_.reset();
        return v;
    }
    // A new turn of the shared caller (no result in hand): a call of ours whose result never came (not made at
    // max_calls, or the invoke failed) is over, so the next result, whoever's call it was, is not taken as ours.
    void NewTurn() {
        std::lock_guard lock(mutex_);
        in_flight_ = false;
    }
    std::optional<CoopPuppet::Call> Step(CoopPuppet::Guest& guest, const Layout& at) {
        std::lock_guard lock(mutex_);
        in_flight_ = false;
        if (!wanted_) {
            return std::nullopt;
        }
        wanted_ = false;  // asked once; the present thread asks again while the stamp is still due
        std::uint64_t world = 0;
        std::uint64_t clock = 0;
        std::uint64_t vtable = 0;
        std::uint64_t fn = 0;
        if (!guest.Read(main_ + at.world_mgr_ptr, &world, 8) || world == 0 ||
            !guest.Read(world + at.day_clock, &clock, 8) || clock == 0 || !guest.Read(clock, &vtable, 8) ||
            vtable == 0 || !guest.Read(vtable + at.now_slot, &fn, 8) || fn < main_ ||
            fn >= main_ + at.main_text_size) {
            return std::nullopt;  // no world (a load, the title): asked again later
        }
        CoopPuppet::Call c;
        c.function = fn;
        c.x[0] = clock;
        in_flight_ = true;
        return c;
    }
    // The call's x0, kept only when the last call made was ours.
    void Done(std::uint64_t result) {
        std::lock_guard lock(mutex_);
        if (!in_flight_) {
            return;
        }
        in_flight_ = false;
        value_ = static_cast<std::uint32_t>(result);
    }

private:
    std::mutex mutex_;
    std::uint64_t main_ = 0;
    bool wanted_ = false;
    bool in_flight_ = false;
    std::optional<std::uint32_t> value_;
};

// One turn of the caller the setter and the stamper share. A result goes to the stamper (it keeps it only if its
// call was the last one made); every turn without a result first ends the stamper's call in flight, then the setter
// (when time is shared) goes first, then the stamper. setter_step() returns the setter's call or nothing.
template <typename SetterStep>
std::optional<CoopPuppet::Call> Turn(Stamper& stamper, const Layout& at, CoopPuppet::Guest& guest, bool after_call,
                                     std::uint64_t result, bool setter_on, SetterStep&& setter_step) {
    if (after_call) {
        stamper.Done(result);
        return std::nullopt;
    }
    stamper.NewTurn();
    if (setter_on) {
        if (auto c = setter_step()) {
            return c;
        }
    }
    return stamper.Step(guest, at);
}

}  // namespace CoopTimeStamper
