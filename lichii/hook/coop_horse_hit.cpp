// SPDX-License-Identifier: GPL-3.0-or-later
//
// anim-sync-all P3: the game's side of hitting another player's Epona (coop_horse_hit.h).

#include "coop_horse_hit.h"

#include <cstdlib>
#include <deque>
#include <mutex>

#include "common/logging.h"
#include "coop/host/session.hpp"
#include "coop/net/client.hpp"
#include "coop_hit_replay.h"
#include "coop_objects.h"
#include "coop_pvp_game.h"

namespace CoopHorseHitGame {

namespace proto = coop::protocol;
using CoopHorseHit::Why;

static_assert(CoopHorseHit::kWordPresent == CoopHitReplay::kRecPresent);
static_assert(CoopHorseHit::kWordPlace == CoopHitReplay::kRecPlace);
static_assert(CoopHorseHit::kWordFrom == CoopHitReplay::kRecFrom);
static_assert(CoopHorseHit::kWordAttackId == CoopHitReplay::kRecIdAgain);
static_assert(CoopHorseHit::kWordStrength == CoopHitReplay::kRecStrength);
static_assert(std::is_same_v<CoopHitReplay::Record, CoopPvpNative::CopyRecord>);

namespace {

constexpr std::size_t kQueued = 32;  // a stuck frame: the oldest go

struct State {
    std::mutex mutex;
    std::array<std::uint64_t, proto::kMaxPlayers + 1> lives{};  // guarded
    std::deque<CoopHorseHit::Caught> caught;                     // guarded
    std::deque<proto::HorseHit> came;                            // guarded
    // Frame's own (the present thread).
    CoopHorseHit::OncePerAttack once;
    std::uint32_t seq = 0;
    std::uint64_t sent = 0;
    std::uint64_t not_sent = 0;
    std::uint64_t replayed = 0;
    std::uint64_t dropped = 0;
};

State& TheState() {
    static State s;
    return s;
}

const char* WhyText(Why why) {
    switch (why) {
    case Why::sent: return "sent";
    case Why::not_ours: return "not ours (an enemy's or another player's)";
    case Why::not_out: return "her rider's game says she is not out";
    case Why::ridden_pvp: return "she is ridden and PvP is off (Q1)";
    case Why::no_place: return "no finite place";
    case Why::no_player: return "no player number";
    }
    return "?";
}

bool Said(std::uint64_t n) {
    return n <= 32 || (n & (n - 1)) == 0;
}

}  // namespace

bool On() {
    static const bool on = CoopHorseHit::OnByEnv(std::getenv("LICHII_COOP_HORSE_HIT"));
    return on;
}

void SetCopyLives(const std::array<std::uint64_t, proto::kMaxPlayers + 1>& lives) {
    std::vector<std::uint64_t> live;
    for (std::size_t n = 1; On() && n < lives.size(); ++n) {
        if (lives[n] != 0) live.push_back(lives[n]);
    }
    {
        State& s = TheState();
        std::lock_guard lock(s.mutex);
        s.lives = On() ? lives : std::array<std::uint64_t, proto::kMaxPlayers + 1>{};
    }
    CoopHorseHit::TheLives().Publish(live);
    if (live.empty()) CoopHorseHit::TheSteps().Reset();
}

std::uint8_t OwnerOfLife(std::uint64_t life) {
    State& s = TheState();
    std::lock_guard lock(s.mutex);
    for (std::size_t n = 1; life != 0 && n < s.lives.size(); ++n) {
        if (s.lives[n] == life) return static_cast<std::uint8_t>(n);
    }
    return 0;
}

void NoteCaught(const CoopHorseHit::Caught& caught) {
    if (!On()) return;
    State& s = TheState();
    std::lock_guard lock(s.mutex);
    if (s.caught.size() >= kQueued) s.caught.pop_front();
    s.caught.push_back(caught);
}

void Receive(const proto::HorseHit& message) {
    if (!On()) return;
    State& s = TheState();
    std::lock_guard lock(s.mutex);
    if (s.came.size() >= kQueued) s.came.pop_front();
    s.came.push_back(message);
}

void Frame(coop::host::Session* session, std::uint64_t our_horse,
           const std::function<std::uint8_t(std::uint8_t)>& ride_flags) {
    if (!On() || session == nullptr) return;
    State& s = TheState();
    std::deque<CoopHorseHit::Caught> caught;
    std::deque<proto::HorseHit> came;
    {
        std::lock_guard lock(s.mutex);
        caught.swap(s.caught);
        came.swap(s.came);
    }
    if (caught.empty() && came.empty()) return;
    std::uint8_t self = 0;
    session->with_client([&](coop::net::Client& c) {
        self = c.player_number();
        return true;
    });
    const bool pvp_on = CoopPvp::On();
    for (const CoopHorseHit::Caught& c : caught) {
        if (!s.once.First(c.owner, c.record[CoopHorseHit::kWordAttackId], c.amount)) continue;  // the same swing
        const auto [why, message] = CoopHorseHit::Make(c, self, ride_flags ? ride_flags(c.owner) : 0, pvp_on, s.seq + 1);
        if (!message) {
            if (Said(++s.not_sent)) {
                LOG_INFO(Core, "coop: horse hit: horse copy hit (P{}'s Epona, counted {}): not sent: {} ({} so far)",
                         c.owner, c.amount, WhyText(why), s.not_sent);
            }
            continue;
        }
        const bool sent = session->with_client([&](coop::net::Client& client) { return client.send(*message); });
        if (sent) ++s.seq;
        if (Said(++s.sent)) {
            LOG_INFO(Core, "coop: horse hit: horse copy hit (P{}'s Epona, counted {}, attack {:#x}): HORSE_HIT {}{} "
                           "({} so far)", c.owner, c.amount, c.record[CoopHorseHit::kWordAttackId], message->seq,
                     sent ? "" : " not sent", s.sent);
        }
    }
    for (const proto::HorseHit& m : came) {
        const auto replay = CoopHorseHit::Accept(m, self, our_horse);
        if (!replay) {
            if (Said(++s.dropped)) {
                LOG_INFO(Core, "coop: horse hit: P{}'s hit for P{}'s Epona dropped ({}; {} so far)", m.player_number,
                         m.owner, our_horse == 0 ? "no horse of ours out" : "not ours", s.dropped);
            }
            continue;
        }
        CoopObjects::ReplayOnHorse(replay->horse, replay->amount, replay->at, replay->from, replay->record,
                                   replay->strength);
        if (Said(++s.replayed)) {
            LOG_INFO(Core, "coop: horse hit: P{} hit our Epona ({:#x}): the game's hit replayed on her, amount {} "
                           "({} so far)", replay->hitter, replay->horse, replay->amount, s.replayed);
        }
    }
}

}  // namespace CoopHorseHitGame
