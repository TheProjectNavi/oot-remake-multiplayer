// Tests for keeping our unsent event starts and the newest-kept start queues (lichii/hook/coop_event_keep.h).
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "coop_event_keep.h"

namespace {

using CoopEventKeep::Drop;
using CoopEventKeep::Kept;
using CoopEventKeep::Keeper;
constexpr std::uint64_t kS = 1'000'000;

struct Run {
    std::vector<std::string> sent, dropped;
    std::vector<Drop> why;
    bool connected = true;
    void Frame(Keeper& k, const std::string& scene, bool running, std::uint64_t now) {
        k.Frame(
            scene, running, now,
            [&](const Kept& e) {
                if (connected) sent.push_back(e.name);
                return connected;
            },
            [&](const Kept& e, Drop d) {
                dropped.push_back(e.name);
                why.push_back(d);
            });
    }
};

}  // namespace

TEST_CASE("event keep: a start kept while not connected goes out after the reconnect while it still runs") {
    Keeper k;
    Run r;
    r.connected = false;
    k.Keep("Dungeon01", "Platform", 0, true);
    r.Frame(k, "Dungeon01", true, 1 * kS);  // still not connected
    CHECK(r.sent.empty());
    CHECK(k.Size() == 1);
    r.connected = true;  // welcomed again
    r.Frame(k, "Dungeon01", true, 3 * kS);
    CHECK(r.sent == std::vector<std::string>{"Platform"});
    CHECK(k.Empty());
    r.Frame(k, "Dungeon01", true, 4 * kS);  // sent once only
    CHECK(r.sent.size() == 1);
}

TEST_CASE("event keep: a kept start is dropped when its event is over, too old, or we left its scene") {
    SUBCASE("over") {
        Keeper k;
        Run r;
        r.connected = false;
        k.Keep("Dungeon01", "Platform", 0, true);
        r.Frame(k, "Dungeon01", false, 2 * kS);  // the cutscene ended before we were back
        r.connected = true;
        r.Frame(k, "Dungeon01", true, 3 * kS);  // another event runs: not that one
        CHECK(r.sent.empty());
        CHECK(r.why == std::vector<Drop>{Drop::over});
    }
    SUBCASE("too old") {
        Keeper k;
        Run r;
        r.connected = false;
        k.Keep("Dungeon01", "Platform", 0, true);
        r.Frame(k, "Dungeon01", true, CoopEventKeep::kMaxAgeUs);  // at the limit: kept
        CHECK(k.Size() == 1);
        r.connected = true;
        r.Frame(k, "Dungeon01", true, CoopEventKeep::kMaxAgeUs + 1);
        CHECK(r.sent.empty());
        CHECK(r.why == std::vector<Drop>{Drop::too_old});
    }
    SUBCASE("scene changed") {
        Keeper k;
        Run r;
        r.connected = false;
        k.Keep("Dungeon01", "Platform", 0, true);
        r.Frame(k, "", true, 1 * kS);  // a load: nothing changes
        CHECK(k.Size() == 1);
        r.connected = true;
        r.Frame(k, "Field", true, 2 * kS);
        CHECK(r.sent.empty());
        CHECK(r.why == std::vector<Drop>{Drop::scene_left});
    }
}

TEST_CASE("event keep: a start asked before its event runs waits for it, the newest per scene is kept, bounded") {
    Keeper k;
    Run r;
    k.Keep("Dungeon01", "Old", 0, false);
    k.Keep("Dungeon01", "Platform", 1, false);  // newest per scene
    CHECK(k.Size() == 1);
    r.Frame(k, "Dungeon01", false, 2);  // not running yet: kept, not sent
    CHECK(r.sent.empty());
    CHECK(k.Size() == 1);
    r.Frame(k, "Dungeon01", true, 3);
    CHECK(r.sent == std::vector<std::string>{"Platform"});
    for (int i = 0; i < 6; ++i) k.Keep("S" + std::to_string(i), "E", 10, true);
    CHECK(k.Size() == CoopEventKeep::kMaxKept);
}

TEST_CASE("event keep: a queue keeps the newest start per name and counts a drop once per burst") {
    struct E {
        std::string scene, name;
    };
    const auto same = [](const E& a, const E& b) { return a.scene == b.scene && a.name == b.name; };
    std::vector<E> q;
    CoopEventKeep::BurstDrops drops;
    int first = 0;
    for (int i = 0; i < 3; ++i) {
        CHECK_FALSE(CoopEventKeep::PushNewest(q, E{"S", "Same"}, 4, same));  // replaced, not lost
    }
    CHECK(q.size() == 1);
    for (int i = 0; i < 6; ++i) {
        if (CoopEventKeep::PushNewest(q, E{"S", "E" + std::to_string(i)}, 4, same) && drops.Dropped()) ++first;
    }
    CHECK(q.size() == 4);
    CHECK(q.front().name == "E2");  // the oldest went: "Same", E0, E1
    CHECK(q.back().name == "E5");
    CHECK(first == 1);  // logged once
    CHECK(drops.Drained() == 3);
    CHECK(drops.Drained() == 0);
    CHECK(drops.Dropped());  // a new burst logs again
}
