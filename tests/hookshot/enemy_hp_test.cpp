// design-enemy-health-display phase 0: the probe's pure unit and its reads (hookshot/src/coop_enemy_hp.h), and the
// shared id -> actor find (CoopFairy::IdActor, lichii/hook/coop_fairy.h).
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "coop_boss_native.h"
#include "coop_enemy_hp.h"
#include "coop_fairy.h"
#include "coop_form_anchor.h"
#include "coop_puppet.h"

namespace {

namespace hp = CoopEnemyHp;

class FakeGuest : public CoopPuppet::Guest {
public:
    bool Read(std::uint64_t address, void* out, std::size_t size) override {
        ++reads;
        auto* o = static_cast<std::uint8_t*>(out);
        for (std::size_t i = 0; i < size; ++i) {
            const auto it = bytes.find(address + i);
            o[i] = it == bytes.end() ? 0 : it->second;
        }
        return true;
    }
    bool Write(std::uint64_t, const void*, std::size_t) override { return false; }
    template <typename T>
    void Put(std::uint64_t address, T v) {
        std::uint8_t b[sizeof v];
        std::memcpy(b, &v, sizeof v);
        for (std::size_t i = 0; i < sizeof v; ++i) bytes[address + i] = b[i];
    }
    std::map<std::uint64_t, std::uint8_t> bytes;
    int reads = 0;
};

constexpr std::uint64_t kMain = 0x10000000, kManager = 0x20000000, kLists = 0x30000000, kActor = 0x40000000;
constexpr std::uint64_t kTable = 0x50000000, kLife = 0x51000000, kValue = 0x52000000, kMaxEntry = 0x53000000;
constexpr std::uint64_t kName = 0x54000000;

// One actor (id 77, "Enemy_Stalfos") on the game's list, as CoopFairy::WalkActors reads it.
void OneActor(FakeGuest& g, std::uint32_t id = 77) {
    namespace fa = CoopFairy::addr;
    g.Put<std::uint64_t>(kMain + fa::kManagerPtr, kManager);
    g.Put<std::uint64_t>(kManager + fa::kLists, kLists);
    const std::uint64_t head = kLists + fa::kListHead, node = kActor + fa::kActorNode;
    g.Put<std::uint64_t>(head, node);
    g.Put<std::uint64_t>(node, head);
    g.Put<std::uint64_t>(node + fa::kNodeOwner, kActor);
    g.Put<std::uint32_t>(kActor + fa::kActorState, fa::kStatePresent);
    g.Put<std::uint32_t>(kActor + CoopFormAnchor::addr::kActorId, id);
    g.Put<std::uint64_t>(kActor + fa::kActorName, kName);
    const char name[] = "Enemy_Stalfos";
    for (std::size_t i = 0; i < sizeof name; ++i) g.Put<char>(kName + i, name[i]);
}

void GiveLife(FakeGuest& g, std::int32_t life, std::int32_t max) {
    g.Put<std::uint64_t>(kActor + CoopBossNative::addr::kActorComponents, kTable);
    g.Put<std::uint64_t>(kTable + CoopBossNative::addr::kComponentLife, kLife);
    g.Put<std::uint64_t>(kLife + hp::kLifeValue, kValue);
    g.Put<std::int32_t>(kValue + 8, life);
    g.Put<std::uint64_t>(kLife + hp::kLifeMax, kMaxEntry);
    g.Put<std::int32_t>(kMaxEntry + 8, max);
}

hp::Look Enemy(std::int32_t life, std::int32_t max = 32) {
    hp::Look l;
    l.found = true;
    l.name = "Enemy_Stalfos";
    l.life = hp::Life{life, max};
    return l;
}

struct Run {
    hp::Probe probe;
    std::vector<std::string> all;
    std::vector<std::string> At(std::uint64_t ms, std::optional<std::uint32_t> lock, const hp::Look& l,
                                bool menu = false) {
        auto out = probe.Frame(ms, menu, lock, [&](std::uint32_t) { return l; });
        all.insert(all.end(), out.begin(), out.end());
        return out;
    }
};

using V = std::vector<std::string>;

}  // namespace

TEST_CASE("enemy hp: Eff is ceil(raw x pct / 100), no Kind = 100") {
    CHECK(hp::Eff(10, 100) == 10);
    CHECK(hp::Eff(10, 0) == 10);
    CHECK(hp::Eff(10, 200) == 20);
    CHECK(hp::Eff(10, 150) == 15);
    CHECK(hp::Eff(3, 50) == 2);  // 1.5 -> 2
    CHECK(hp::Eff(1, 1600) == 16);
    CHECK(hp::Eff(0, 200) == 0);
    CHECK(hp::Eff(2000000000, 1600) > 0);  // (no overflow)
}

TEST_CASE("enemy hp: HeartsFor counts quarters, at most 20 hearts, xN above 80 points") {
    CHECK_FALSE(hp::HeartsFor(5, 0).has_value());
    CHECK_FALSE(hp::HeartsFor(5, -1).has_value());
    auto h = hp::HeartsFor(32, 32);
    REQUIRE(h);
    CHECK(h->hearts == 8);
    CHECK(h->quarters == 32);
    CHECK(h->per == 1);
    h = hp::HeartsFor(1, 1);
    CHECK(h->hearts == 1);
    CHECK(h->quarters == 1);
    h = hp::HeartsFor(0, 32);
    CHECK(h->quarters == 0);
    h = hp::HeartsFor(80, 80);
    CHECK(h->hearts == 20);
    CHECK(h->per == 1);
    h = hp::HeartsFor(81, 81);  // one more point: two points a quarter
    CHECK(h->per == 2);
    CHECK(h->hearts == 11);
    CHECK(h->quarters == 41);
    h = hp::HeartsFor(1600, 1600);  // a 1600% boss of 100 points still fits
    CHECK(h->per == 20);
    CHECK(h->hearts == 20);
    CHECK(h->quarters == 80);
    h = hp::HeartsFor(1, 1600);  // a sliver left is still one quarter
    CHECK(h->quarters == 1);
}

TEST_CASE("enemy hp: probe shows a new target and each life change, src=own") {
    Run r;
    CHECK(r.At(0, std::nullopt, Enemy(32)).empty());
    CHECK(r.At(16, 77u, Enemy(32)) == V{"enemy-hp: show Enemy_Stalfos life=32 max=32 src=own"});
    CHECK(r.At(33, 77u, Enemy(32)).empty());
    CHECK(r.At(50, 77u, Enemy(24)) == V{"enemy-hp: show Enemy_Stalfos life=24 max=32 src=own"});
    // a new target replaces the old one (no hide line)
    hp::Look baba = Enemy(8, 8);
    baba.name = "Enemy_DekuBaba";
    CHECK(r.At(66, 78u, baba) == V{"enemy-hp: show Enemy_DekuBaba life=8 max=8 src=own"});
}

TEST_CASE("enemy hp: probe unlock lingers 2 s, a lock again keeps it") {
    Run r;
    r.At(0, 77u, Enemy(32));
    CHECK(r.At(100, std::nullopt, Enemy(32)).empty());
    CHECK(r.At(100 + hp::kLingerMs - 1, std::nullopt, Enemy(32)).empty());
    CHECK(r.At(100 + hp::kLingerMs, std::nullopt, Enemy(32)) == V{"enemy-hp: hide unlock"});
    CHECK(r.At(5000, std::nullopt, Enemy(32)).empty());
    // locked again within the 2 s: no hide
    r.At(6000, 77u, Enemy(32));
    r.At(6100, std::nullopt, Enemy(32));
    CHECK(r.At(6200, 77u, Enemy(32)).empty());
    CHECK(r.At(9000, 77u, Enemy(32)).empty());
    // a life change while kept still shows
    r.At(9100, std::nullopt, Enemy(32));
    CHECK(r.At(9200, std::nullopt, Enemy(20)) == V{"enemy-hp: show Enemy_Stalfos life=20 max=32 src=own"});
}

TEST_CASE("enemy hp: probe dead = life 0 shown, hide dead 2 s later, no new show while still locked") {
    Run r;
    r.At(0, 77u, Enemy(4));
    CHECK(r.At(10, 77u, Enemy(0)) == V{"enemy-hp: show Enemy_Stalfos life=0 max=32 src=own"});
    CHECK(r.At(10 + hp::kLingerMs - 1, 77u, Enemy(0)).empty());
    CHECK(r.At(10 + hp::kLingerMs, 77u, Enemy(0)) == V{"enemy-hp: hide dead"});
    CHECK(r.At(5000, 77u, Enemy(0)).empty());
    // the lock leaves it, then a new lock on the same id is a new target
    CHECK(r.At(5100, std::nullopt, Enemy(0)).empty());
    CHECK(r.At(5200, 77u, Enemy(32)) == V{"enemy-hp: show Enemy_Stalfos life=32 max=32 src=own"});
}

TEST_CASE("enemy hp: probe hide reasons unload, no-actor, no-life, player, menu") {
    hp::Look none;  // not on the list
    {
        Run r;
        r.At(0, 77u, Enemy(32));
        CHECK(r.At(10, 77u, none) == V{"enemy-hp: hide unload"});
        CHECK(r.At(20, 77u, none).empty());
    }
    {
        Run r;  // unload while lingering after the unlock: at once
        r.At(0, 77u, Enemy(32));
        r.At(10, std::nullopt, Enemy(32));
        CHECK(r.At(20, std::nullopt, none) == V{"enemy-hp: hide unload"});
    }
    {
        Run r;
        CHECK(r.At(0, 77u, none) == V{"enemy-hp: hide no-actor"});
        CHECK(r.At(10, 77u, none).empty());
        CHECK(r.At(20, 77u, Enemy(32)) == V{"enemy-hp: show Enemy_Stalfos life=32 max=32 src=own"});
    }
    {
        Run r;  // a target with no Life value: named once, src=none
        hp::Look scrub = Enemy(0, 0);
        scrub.life.reset();
        scrub.name = "Enemy_DekuScrub";
        CHECK(r.At(0, 77u, scrub) == V{"enemy-hp: show Enemy_DekuScrub life=- max=- src=none"});
        CHECK(r.At(10, 77u, scrub).empty());
        hp::Look zero = Enemy(0, 0);  // max 0 counts as none
        CHECK(r.At(20, 78u, zero) == V{"enemy-hp: show Enemy_Stalfos life=- max=- src=none"});
        r.At(30, std::nullopt, zero);
        CHECK(r.At(30 + hp::kLingerMs, std::nullopt, zero) == V{"enemy-hp: hide unlock"});
    }
    {
        Run r;  // a life that can no longer be read
        r.At(0, 77u, Enemy(32));
        hp::Look gone = Enemy(0);
        gone.life.reset();
        CHECK(r.At(10, 77u, gone) == V{"enemy-hp: hide no-life"});
        CHECK(r.At(20, 77u, gone).empty());
    }
    {
        Run r;
        hp::Look body = Enemy(32);
        body.player = true;
        CHECK(r.At(0, 77u, body) == V{"enemy-hp: hide player"});
        CHECK(r.At(10, 77u, body).empty());
    }
    {
        Run r;
        r.At(0, 77u, Enemy(32));
        CHECK(r.At(10, 77u, Enemy(32), true) == V{"enemy-hp: hide menu"});
        CHECK(r.At(20, 77u, Enemy(32), true).empty());
        CHECK(r.At(30, 77u, Enemy(32)) == V{"enemy-hp: show Enemy_Stalfos life=32 max=32 src=own"});
    }
    CHECK(hp::HideName(hp::Hide::no_part) == "no-part");
}

TEST_CASE("enemy hp: probe says at most 40 lines a session, it still follows the target after them (phase 1)") {
    Run r;
    int looks = 0;
    for (int i = 0; i < 200; ++i) {
        r.probe.Frame(static_cast<std::uint64_t>(i) * 16, false, 77u, [&](std::uint32_t) {
            ++looks;
            return Enemy(100 - i % 50, 100);
        });
    }
    CHECK(r.probe.Lines() == hp::kMaxLines);
    CHECK(r.probe.Done());
    CHECK(looks == 200);   // (the HUD's hearts need every frame's life; only the lines stop)
    REQUIRE(r.probe.Shown());
    CHECK(r.probe.Shown()->life.life == 100 - 199 % 50);
    CHECK(r.probe.Frame(99999, true, std::nullopt, [](std::uint32_t) { return hp::Look{}; }).empty());
    CHECK_FALSE(r.probe.Shown());
}

TEST_CASE("enemy hp: Shown is the target with a readable life, kept while it lingers, NoPart once a target") {
    Run r;
    CHECK_FALSE(r.probe.Shown());
    r.At(0, 77u, Enemy(24));
    REQUIRE(r.probe.Shown());
    CHECK(r.probe.Shown()->id == 77u);
    CHECK(r.probe.Shown()->life.life == 24);
    CHECK(r.probe.Shown()->life.max == 32);
    r.At(10, std::nullopt, Enemy(24));                   // unlocked: kept 2 s
    CHECK(r.probe.Shown());
    r.At(10 + hp::kLingerMs, std::nullopt, Enemy(24));
    CHECK_FALSE(r.probe.Shown());
    r.At(5000, 77u, Enemy(4));
    r.At(5010, 77u, Enemy(0));                           // dead: empty hearts for 2 s, then none
    REQUIRE(r.probe.Shown());
    CHECK(r.probe.Shown()->life.life == 0);
    r.At(5010 + hp::kLingerMs, 77u, Enemy(0));
    CHECK_FALSE(r.probe.Shown());
    hp::Look scrub = Enemy(0, 0);                        // no life: nothing to show
    scrub.life.reset();
    r.At(9000, 79u, scrub);
    CHECK_FALSE(r.probe.Shown());
    // no free pack slot: said once a target, never for nothing shown
    V out;
    r.probe.NoPart(out, true);
    CHECK(out.empty());
    r.At(9100, 80u, Enemy(32));
    r.probe.NoPart(out, false);
    r.probe.NoPart(out, true);
    r.probe.NoPart(out, true);
    CHECK(out == V{"enemy-hp: hide no-part"});
    r.At(9200, 81u, Enemy(32));
    r.probe.NoPart(out, true);
    CHECK(out.size() == 2);
}

TEST_CASE("enemy hp: HeartQuarters gives each whole heart's fill") {
    const auto h = hp::HeartsFor(22, 48);
    REQUIRE(h);
    CHECK(hp::HeartQuarters(*h) == std::vector<int>{4, 4, 4, 4, 4, 2, 0, 0, 0, 0, 0, 0});
    const auto big = hp::HeartsFor(81, 160);   // x2: 20 hearts, 41 quarters
    REQUIRE(big);
    CHECK(big->per == 2);
    const auto q = hp::HeartQuarters(*big);
    CHECK(q.size() == 20);
    CHECK(q[9] == 4);
    CHECK(q[10] == 1);   // (the 41st quarter: on the 11th heart)
    CHECK(q[19] == 0);
}

TEST_CASE("enemy hp: ReadLife: no component, no value entry, max entry, read") {
    FakeGuest g;
    OneActor(g);
    CHECK_FALSE(hp::ReadLife(g, kActor).has_value());  // no component table
    CHECK_FALSE(hp::ReadLife(g, 0).has_value());
    GiveLife(g, 20, 32);
    auto l = hp::ReadLife(g, kActor);
    REQUIRE(l);
    CHECK(l->life == 20);
    CHECK(l->max == 32);
    g.Put<std::uint64_t>(kLife + hp::kLifeValue, 0);  // no value entry
    CHECK_FALSE(hp::ReadLife(g, kActor).has_value());
    GiveLife(g, 20, 32);
    g.Put<std::uint64_t>(kLife + hp::kLifeMax, 0);  // no max entry
    CHECK_FALSE(hp::ReadLife(g, kActor).has_value());
    GiveLife(g, 5, 0);  // max 0: read, the probe counts it as none
    l = hp::ReadLife(g, kActor);
    REQUIRE(l);
    CHECK(l->max == 0);
}

TEST_CASE("enemy hp: LookAt finds the id's actor once, keeps it, looks again every 30 frames when absent") {
    FakeGuest g;
    OneActor(g, 77);
    GiveLife(g, 12, 16);
    CoopFairy::IdActor find;
    hp::Look l = hp::LookAt(g, kMain, find, 77, 1);
    CHECK(l.found);
    CHECK(l.name == "Enemy_Stalfos");
    REQUIRE(l.life);
    CHECK(l.life->life == 12);
    // kept: the next frame does not walk the list again
    auto got = find.Find(g, kMain, 77, 2, hp::kFindEveryFrames);
    CHECK(got.actor == kActor);
    CHECK_FALSE(got.walked);
    // an id no actor has: walked at once, then only every 30 frames
    got = find.Find(g, kMain, 99, 3, hp::kFindEveryFrames);
    CHECK(got.walked);
    CHECK(got.actor == 0);
    CHECK_FALSE(find.Find(g, kMain, 99, 4, hp::kFindEveryFrames).walked);
    CHECK(find.Find(g, kMain, 99, 30, hp::kFindEveryFrames).walked);
    CHECK_FALSE(hp::LookAt(g, kMain, find, 99, 31).found);
    // the kept actor leaves (not present): walked again at once, none found
    CHECK(hp::LookAt(g, kMain, find, 77, 32).found);
    g.Put<std::uint32_t>(kActor + CoopFairy::addr::kActorState, 0);
    got = find.Find(g, kMain, 77, 33, hp::kFindEveryFrames);
    CHECK(got.walked);
    CHECK(got.actor == kActor);  // (the walk itself takes any actor with the id, as LockPlace's did)
    CHECK_FALSE(hp::LookAt(g, kMain, find, 77, 34).found);  // (LookAt: not present = gone, the probe's unload)
}
