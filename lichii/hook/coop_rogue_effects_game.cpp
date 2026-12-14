// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Effect Runner in the game (coop_rogue_effects_game.h), phase P0a.
#include "coop_rogue_effects_game.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

#include "common/logging.h"
#include "coop_boss_native.h"
#include "coop_caller_orders.h"
#include "coop_difficulty.h"
#include "coop_enemy_forms_game.h"
#include "coop_fairy.h"
#include "coop_puppet.h"
#include "coop_pvp_game.h"
#include "coop_rogue_effects.h"
#include "coop_spawn.h"
#include "coop_svc.h"

namespace CoopRogueEffectsGame {
namespace {

namespace bn = CoopBossNative;
namespace re = CoopRogueEffects;
using Vec3 = re::Vec3;

constexpr std::uint64_t kActorName = 0x260;    // -> the actor's name (coop_objects.cpp kActorName)
constexpr std::uint64_t kLifeValue = 0x1c10;   // the Life component's value entry, the life at its +8 (coop_spawn.cpp)
constexpr std::size_t kMaxNameBytes = 48;      // an actor name read (as coop_form_scream_game.h)
constexpr std::uint64_t kFindEveryFrames = 15; // our Link looked up again (as the forms' finder)
constexpr std::uint64_t kMakeWaitMs = 5000;    // CHOICE: a bomb the director has not made by then is given up
constexpr std::uint64_t kBlastMs = 3000;       // the director's own let-go after an explode (coop_spawn.cpp)
constexpr std::uint64_t kNearFireMs = 2000;    // CHOICE: other attackers' enemy hits this soon after a fire are named
constexpr std::size_t kMaxOtherNames = 16;     // ... at most this many names, once each

// Our Link's Life component, read on the calc thread; the Life step compares against it (any thread).
std::atomic<std::uint64_t> g_link_life{0};
// Armed or bombs left: the Life step and the frame do anything at all. Off: one load each.
std::atomic<bool> g_active{false};
std::atomic<std::uint64_t> g_main{0};
std::atomic<bool> g_event{false};
std::atomic<bool> g_menu{false};
std::atomic<std::size_t> g_players{1};
std::atomic<std::uint64_t> g_last_fire_ms{0};

std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%#llx", static_cast<unsigned long long>(v));
    return b;
}

std::string Place(const Vec3& v) {
    char b[64];
    std::snprintf(b, sizeof b, "(%.1f, %.1f, %.1f)", v[0], v[1], v[2]);
    return b;
}

// One made actor of a fire.
struct Bomb {
    std::uint64_t key = 0;
    std::uint64_t fire = 0;
    std::uint32_t pct = 100;
    Vec3 at{};
    std::uint64_t asked_ms = 0;
    std::uint64_t actor = 0;      // 0: not made yet
    std::uint64_t blown_ms = 0;   // 0: not set off yet
};

struct FireLog {
    std::string id;
    int level = 1;
    std::uint32_t bombs = 0;  // still out
    std::uint32_t hits = 0;   // enemy sums its bombs dealt (the Life step)
    std::uint32_t made = 0;
};

// The Life step's side (any game thread): attribution and what it saw, under its own lock (never held across a walk).
struct Hits {
    std::mutex mutex;
    re::Attribution attribution;
    std::map<std::uint64_t, FireLog> fires;
    std::vector<std::int32_t> self_dropped;      // logged by the calc caller
    std::set<std::uint64_t> others;              // enemy hits near a fire by other attackers (named by the caller)
};

Hits& TheHits() {
    static Hits h;
    return h;
}

// The calc thread's side.
struct Calc {
    std::mutex mutex;  // (the chat arms and disarms from its own thread)
    re::Runner runner;
    std::vector<Bomb> bombs;
    std::uint64_t seq = 0;
    std::uint64_t fires = 0;
    std::uint64_t link = 0;
    std::uint64_t frames = 0;
    bool listed = false;  // a list was given to the director (an empty one once after the last bomb)
    std::optional<std::string> scene;
    bool rearm = false;   // the present thread saw a scene swap
    std::set<std::string> named;
};

// Constructed at the first /rogue with the dev switch on (never with the mode off).
Calc& TheCalc() {
    static Calc c;
    return c;
}

std::uint64_t SteadyMs() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

std::string NameOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::uint64_t name_at = 0;
    std::array<char, kMaxNameBytes> text{};
    if (actor == 0 || !guest.Read(actor + kActorName, &name_at, sizeof name_at) || name_at == 0 ||
        !guest.Read(name_at, text.data(), text.size())) {
        return {};
    }
    const std::size_t length = std::find(text.begin(), text.end(), '\0') - text.begin();
    return length == text.size() ? std::string{} : std::string(text.data(), length);
}

// The Life component of `actor` and its life (none: no component, or unreadable).
std::optional<std::pair<std::uint64_t, std::int32_t>> LifeOf(CoopPuppet::Guest& guest, std::uint64_t actor) {
    std::uint64_t table = 0, life = 0, value = 0;
    std::int32_t hearts = 0;
    if (!guest.Read(actor + bn::addr::kActorComponents, &table, sizeof table) || table == 0 ||
        !guest.Read(table + bn::addr::kComponentLife, &life, sizeof life) || life == 0 ||
        !guest.Read(life + kLifeValue, &value, sizeof value) || value == 0 ||
        !guest.Read(value + 8, &hearts, sizeof hearts)) {
        return std::nullopt;
    }
    return std::pair{life, hearts};
}

// The game's live actor list: each present, living real enemy's place (as coop_form_scream_game.cpp Living: an
// Enemy_* actor CoopDifficulty::IsEnemy counts, life above 0); our own enemy form is left out.
std::vector<Vec3> LivingFoes(CoopPuppet::Guest& guest, std::uint64_t main_base) {
    std::vector<Vec3> out;
    const std::uint64_t form = CoopEnemyFormsGame::OurFormActor();
    CoopFairy::WalkActors(guest, main_base, [&](std::uint64_t a) {
        if (a == form || !CoopFairy::ActorPresent(guest, a)) {
            return false;
        }
        const std::string name = NameOf(guest, a);
        if (!name.starts_with("Enemy_") || !CoopDifficulty::IsEnemy(name, false)) {
            return false;
        }
        const auto life = LifeOf(guest, a);
        Vec3 at{};
        if (!life || life->second <= 0 || !guest.Read(a + CoopPuppet::addr::kActorPosition, at.data(), sizeof at)) {
            return false;
        }
        out.push_back(at);
        return false;
    });
    return out;
}

// (Calc's lock held) A fire's bombs that are done: forgotten by the attribution, and its line once the last went.
void Finish(Calc& c, std::uint64_t now_ms) {
    const auto live = CoopSpawn::TheDirector().Live();
    Hits& h = TheHits();
    for (auto it = c.bombs.begin(); it != c.bombs.end();) {
        Bomb& b = *it;
        bool done = false;
        std::string why;
        if (b.actor == 0) {
            if (const auto f = live.find(b.key); f != live.end() && f->second != 0) {
                b.actor = f->second;
                std::lock_guard lock(h.mutex);
                h.attribution.Made(b.actor, b.fire, b.pct);
                ++h.fires[b.fire].made;
            } else if (now_ms - b.asked_ms > kMakeWaitMs) {
                done = true;
                why = "not made in " + std::to_string(kMakeWaitMs) + " ms";
            }
        }
        if (b.actor != 0 && b.blown_ms == 0) {
            b.blown_ms = now_ms;  // its act is explode from this list on: the director sets its life to 0
        } else if (b.blown_ms != 0 && now_ms - b.blown_ms > kBlastMs) {
            done = true;
        }
        if (!done) {
            ++it;
            continue;
        }
        std::lock_guard lock(h.mutex);
        if (b.actor != 0) {
            h.attribution.Gone(b.actor);
        }
        if (!why.empty()) {
            LOG_INFO(Core, "coop: rogue: bomb {} of fire {}: {}", b.key & 0xffffffffu, b.fire, why);
        }
        if (auto f = h.fires.find(b.fire); f != h.fires.end() && --f->second.bombs == 0) {
            // (P0a, solo: made by the copy director, so no spawn sync message was sent for it; P1b shares them)
            LOG_INFO(Core, "coop: rogue: effect {} fired, hit {} (level {}, {} made; no remove sent: not shared in P0a)",
                     f->second.id, f->second.hits, f->second.level, f->second.made);
            h.fires.erase(f);
        }
        it = c.bombs.erase(it);
    }
}

// (Calc's lock held) What the Life step left to say.
void SayHits(Calc& c, CoopPuppet::Guest& guest) {
    Hits& h = TheHits();
    std::vector<std::int32_t> dropped;
    std::set<std::uint64_t> others;
    {
        std::lock_guard lock(h.mutex);
        dropped = std::exchange(h.self_dropped, {});
        others = std::exchange(h.others, {});
    }
    for (const std::int32_t a : dropped) {
        LOG_INFO(Core, "coop: rogue: self hit dropped {}", a);
    }
    for (const std::uint64_t a : others) {
        if (c.named.size() >= kMaxOtherNames) {
            break;
        }
        std::string name = NameOf(guest, a);
        if (name.empty()) {
            name = "?";
        }
        if (c.named.insert(name).second) {
            LOG_INFO(Core, "coop: rogue: a hit near a fire came from {} ({}), not one of our bombs: not counted", name,
                     Hex(a));
        }
    }
}

std::vector<CoopSpawn::Copy> Wanted(const Calc& c) {
    std::vector<CoopSpawn::Copy> out;
    for (const Bomb& b : c.bombs) {
        CoopSpawn::Copy copy;
        copy.key = b.key;
        copy.actor = "Item_Bomb";
        copy.position = {b.at[0], b.at[1], b.at[2]};
        copy.place = false;  // made where it is, left there
        copy.real = true;    // the game's own bomb, never the harmless stand-in
        copy.act = b.actor != 0 ? CoopSpawn::Act::explode : CoopSpawn::Act::show;
        out.push_back(std::move(copy));
    }
    return out;
}

std::optional<CoopPuppet::Call> Next(CoopPuppet::Guest& guest, bool after_call, std::uint64_t /*result*/,
                                     std::uint64_t /*now_ms*/) {
    if (after_call || !g_active.load(std::memory_order_acquire)) {
        return std::nullopt;  // (no game call of its own: the director makes and sets off the bombs)
    }
    Calc& c = TheCalc();
    std::lock_guard lock(c.mutex);
    const std::uint64_t now_ms = SteadyMs();
    const std::uint64_t main = g_main.load(std::memory_order_acquire);
    if (std::exchange(c.rearm, false)) {
        // A scene swap (design 4.4): our bombs forgotten (the director deletes what it made), the timer at a full
        // cooldown.
        Hits& h = TheHits();
        {
            std::lock_guard hl(h.mutex);
            h.attribution.Clear();
            h.fires.clear();
        }
        c.bombs.clear();
        c.link = 0;
        c.runner.Rearm(now_ms);
    }
    re::Hold hold;
    hold.event = g_event.load(std::memory_order_acquire);
    hold.menu = g_menu.load(std::memory_order_acquire);
    hold.in_form = CoopEnemyFormsGame::OurFormOn();
    Vec3 link_at{};
    std::optional<float> facing;
    if (main == 0) {
        c.link = 0;
    } else {
        if (c.link != 0 && !CoopFairy::ActorPresent(guest, c.link)) {
            c.link = 0;
        }
        if (++c.frames % kFindEveryFrames == 1 || c.link == 0) {
            std::uint64_t found = CoopFairy::FindActor(guest, main, "Player_Child");
            if (found == 0) {
                found = CoopFairy::FindActor(guest, main, "Player_Adult");
            }
            c.link = found;
        }
    }
    if (c.link == 0 || !guest.Read(c.link + CoopPuppet::addr::kActorPosition, link_at.data(), sizeof link_at)) {
        hold.loading = true;
        g_link_life.store(0, std::memory_order_release);
    } else {
        std::array<float, 9> rows{};
        if (guest.Read(c.link + CoopPuppet::addr::kActorRotation, rows.data(), sizeof rows) &&
            std::isfinite(rows[2]) && std::isfinite(rows[8]) && (rows[2] != 0.0f || rows[8] != 0.0f)) {
            facing = std::atan2(rows[2], rows[8]);  // (as the forms read his forward)
        }
        const auto life = LifeOf(guest, c.link);
        g_link_life.store(life ? life->first : 0, std::memory_order_release);
        hold.downed = life && life->second <= 0;  // (no life left: downed or dying, solo or not)
    }
    Finish(c, now_ms);
    SayHits(c, guest);
    const std::size_t cap = re::LiveCap(g_players.load(std::memory_order_acquire));
    if (const auto fire = c.runner.Step(now_ms, hold, c.bombs.size(), cap); fire && fire->count != 0) {
        const auto foes = LivingFoes(guest, main);
        const auto places = re::Places(link_at, facing, foes, fire->count);
        const auto targets = re::Targets(link_at, foes, fire->count);
        const std::uint64_t id = ++c.fires;
        {
            Hits& h = TheHits();
            std::lock_guard hl(h.mutex);
            FireLog& f = h.fires[id];
            f.id = std::string(fire->row->id);
            f.level = fire->level;
            f.bombs = static_cast<std::uint32_t>(places.size());
        }
        std::string where;
        for (std::size_t i = 0; i < places.size(); ++i) {
            Bomb b;
            b.key = CoopSpawn::Director::kRogueKeyBit | ++c.seq;
            b.fire = id;
            b.pct = fire->pct;
            b.at = places[i];
            b.asked_ms = now_ms;
            c.bombs.push_back(b);
            where += (where.empty() ? "" : ", ") + Place(places[i]) + (targets[i] < 0 ? " ahead of Link" : " at an enemy");
        }
        g_last_fire_ms.store(now_ms, std::memory_order_release);
        if (id <= 20 || id % 20 == 0) {
            LOG_INFO(Core, "coop: rogue: effect {} fire {} (level {}, {} enemies within {} m): {} bomb(s) {}", fire->row->id,
                     id, fire->level, foes.size(), re::kAimRangeM, places.size(), where);
        }
    }
    if (!c.bombs.empty() || c.listed) {
        CoopSpawn::TheDirector().SetRogue(c.bombs.empty() ? 0 : main, Wanted(c));
        c.listed = !c.bombs.empty();
    }
    if (!c.runner.On() && c.bombs.empty()) {
        g_active.store(false, std::memory_order_release);  // (disarmed and the last bomb gone)
    }
    return std::nullopt;
}

void UseCaller() {
    static const bool registered = [] {
        CoopSpawn::UseDirector();  // (the bombs are made by the copy director, solo too)
        CoopSvc::AddCaller(CoopCallerOrders::kRogueEffects, [](CoopPuppet::Guest& guest, bool after_call,
                                                              std::uint64_t result, std::uint64_t now_ms) {
            return Next(guest, after_call, result, now_ms);
        });
        return true;
    }();
    (void)registered;
}

}  // namespace

bool DevOn() {
    static const bool on = [] {
        const char* v = std::getenv("LICHII_COOP_ROGUE_DEV");
        return v != nullptr && std::strcmp(v, "1") == 0;
    }();
    return on;
}

std::optional<std::string> OnChat(std::string_view text) {
    if (!DevOn()) {
        return std::nullopt;
    }
    const auto command = re::ParseCommand(text);
    if (!command) {
        return std::nullopt;
    }
    Calc& c = TheCalc();
    std::lock_guard lock(c.mutex);
    switch (command->kind) {
    case re::Command::Kind::show:
        if (const auto* row = c.runner.row()) {
            return "rogue: " + std::string(row->id) + " level " + std::to_string(c.runner.level()) + " armed; " +
                   re::Usage();
        }
        return "rogue: nothing armed; " + re::Usage();
    case re::Command::Kind::bad:
        return re::Usage();
    case re::Command::Kind::off:
        c.runner.Disarm();
        LOG_INFO(Core, "coop: rogue: effect off");
        return std::string("rogue: effect off");
    case re::Command::Kind::effect:
        break;
    }
    switch (c.runner.Arm(command->id, command->level)) {
    case re::Runner::Armed::unknown:
        return "rogue: no effect '" + command->id + "'; " + re::Usage();
    case re::Runner::Armed::not_live:
        return "rogue: " + command->id + " is not proven yet (P0b)";
    case re::Runner::Armed::ok:
        break;
    }
    const re::Row& row = *c.runner.row();
    const int level = c.runner.level();
    UseCaller();
    g_active.store(true, std::memory_order_release);
    const std::string line = "rogue: effect " + std::string(row.id) + " armed, level " + std::to_string(level) +
                             " (every " + std::to_string(CoopRogueArsenal::At(row, row.cooldown_ms, level)) +
                             " ms, " + std::to_string(CoopRogueArsenal::At(row, row.count, level)) + " " +
                             std::string(row.thing) + ", hit " + std::to_string(CoopRogueArsenal::At(row, row.pct, level)) +
                             "%)";
    LOG_INFO(Core, "coop: {}", line);
    return line;
}

void Frame(std::uint64_t main_base, const std::optional<std::string>& scene, bool event, bool menu, std::size_t players,
           std::uint64_t /*now_ms*/) {
    if (!g_active.load(std::memory_order_acquire)) {
        return;
    }
    g_main.store(main_base, std::memory_order_release);
    g_event.store(event, std::memory_order_release);
    g_menu.store(menu, std::memory_order_release);
    g_players.store(std::max<std::size_t>(1, players), std::memory_order_release);
    Calc& c = TheCalc();
    std::lock_guard lock(c.mutex);
    if (scene != c.scene) {
        if (c.scene || scene) {
            c.rearm = true;
        }
        c.scene = scene;
    }
}

std::int32_t LifeStep(std::uint64_t life, std::int32_t sum, const std::function<std::uint64_t()>& attacker) {
    if (!g_active.load(std::memory_order_acquire) || sum <= 0) {
        return sum;
    }
    const std::uint64_t by = attacker();
    const std::uint64_t link_life = g_link_life.load(std::memory_order_acquire);
    Hits& h = TheHits();
    std::lock_guard lock(h.mutex);
    if (h.attribution.Size() == 0 && h.fires.empty()) {
        return sum;
    }
    const re::Judged j = h.attribution.Judge(life, by, sum, link_life, CoopPvp::On());
    switch (j.why) {
    case re::Judged::Why::enemy_hit:
        if (auto f = h.fires.find(j.fire); f != h.fires.end()) {
            ++f->second.hits;
        }
        break;
    case re::Judged::Why::self_dropped:
        if (h.self_dropped.size() < 64) {
            h.self_dropped.push_back(sum);
        }
        break;
    case re::Judged::Why::not_ours: {
        const std::uint64_t last = g_last_fire_ms.load(std::memory_order_acquire);
        if (by != 0 && life != link_life && last != 0 && SteadyMs() - last <= kNearFireMs && h.others.size() < 8) {
            h.others.insert(by);
        }
        break;
    }
    case re::Judged::Why::pvp:
        break;
    }
    return j.sum;
}

}  // namespace CoopRogueEffectsGame
