// SPDX-License-Identifier: GPL-3.0-or-later
// CoopMapRefresh (dungeon-sync-b, dungeon-maps-a; rows 63/76, #146): when to ask the game's own HUD refresh after a
// co-op write of a dungeon's map, compass, boss key or floors. The refresh itself runs at the HUD screen's own update
// in Longshot (patch 0018, hos_coop_hud_refresh).
#include <doctest/doctest.h>

#include "coop_map_refresh.h"

using CoopMapRefresh::kDelayMs;

TEST_CASE("map refresh: asked once, a moment after the last write") {
    CoopMapRefresh::Refresher r;
    r.SetInPlay(true);
    CHECK_FALSE(r.Due(100));  // nothing wanted
    r.Want(100);
    CHECK_FALSE(r.Due(100 + kDelayMs - 1));  // the game's setter first
    r.Want(200);                             // a later write moves it
    CHECK_FALSE(r.Due(100 + kDelayMs));
    CHECK(r.Due(200 + kDelayMs));
    CHECK_FALSE(r.Due(5000));  // once
}

TEST_CASE("map refresh: not in play (the title, a load, a reload): not asked, kept until Link is back") {
    CoopMapRefresh::Refresher r;
    r.Want(100);
    CHECK_FALSE(r.Due(1000));  // not in play yet (the start)
    r.SetInPlay(true);
    CHECK(r.Due(1000));
    r.Want(2000);
    r.SetInPlay(false);
    CHECK_FALSE(r.Due(3000));
    r.SetInPlay(true);
    CHECK(r.Due(3000));
}

TEST_CASE("map refresh: our own put-back is asked on the next frame, then once more a moment later (row 140)") {
    CoopMapRefresh::Refresher r;
    r.SetInPlay(false);
    r.WantNow(100);
    CHECK_FALSE(r.Due(100));  // not in play: waits
    r.SetInPlay(true);
    CHECK(r.Due(101));                       // the same frame's setters have run: now
    CHECK_FALSE(r.Due(102));                 // once
    CHECK_FALSE(r.Due(100 + kDelayMs - 1));
    CHECK(r.Due(100 + kDelayMs));            // and after the setter's usual delay
    CHECK_FALSE(r.Due(5000));
}

// Rows 363 / 360 (map-blink-363): each refresh replays the minimap with its paper sound; an ask loop was the map
// blinking with that sound forever (a save whose flags disagree, solo too, or 3 games trading a value).
TEST_CASE("map refresh: a put-back loop asks at most kMaxPerWindow times in a window, again after a load") {
    CoopMapRefresh::Refresher r;
    r.SetInPlay(true);
    std::uint64_t t = 1000;
    int asked = 0;
    for (int i = 0; i < 100; ++i, t += 50) {  // the keeper or the watcher putting it back every few frames
        r.WantNow(t);
        if (r.Due(t + 1)) ++asked;
        if (r.Due(t + 2)) ++asked;
    }
    for (; t < 20000; t += 16) asked += r.Due(t) ? 1 : 0;
    CHECK(asked == CoopMapRefresh::kMaxPerWindow);
    CHECK(r.TakeCapped());        // said once
    CHECK_FALSE(r.TakeCapped());
    r.WantNow(t);
    CHECK_FALSE(r.Due(t + 1));    // still this window
    CHECK_FALSE(r.TakeCapped());  // (not said again)
    r.SetInPlay(false);           // a room or scene load: the game reads its copy in again
    r.SetInPlay(true);
    r.WantNow(t + 100);
    CHECK(r.Due(t + 101));
    CHECK(r.WindowAsks() == 1);
}

TEST_CASE("map refresh: a timed ask is held kMinGapMs after the last, never pulled earlier") {
    CoopMapRefresh::Refresher r;
    r.SetInPlay(true);
    r.WantNow(100);
    CHECK(r.Due(100));
    r.Want(0);                                                // (another thread's earlier clock): due at 300
    CHECK_FALSE(r.Due(300));                                  // too soon after 100: held to 350
    CHECK_FALSE(r.Due(100 + CoopMapRefresh::kMinGapMs - 1));
    CHECK(r.Due(100 + CoopMapRefresh::kMinGapMs));           // one ask, a little later
    CHECK_FALSE(r.Due(100 + CoopMapRefresh::kMinGapMs + 1));
}

TEST_CASE("map refresh: a put-back right after a timed ask is asked at once, its follow-up too (row 140)") {
    CoopMapRefresh::Refresher r;
    r.SetInPlay(true);
    r.Want(1000);
    CHECK(r.Due(1000 + kDelayMs));   // a received value, asked at 1300
    r.WantNow(1350);                 // the keeper's put-back 50 ms later
    CHECK(r.Due(1351));              // the same frame's setter: never held by the gap
    CHECK_FALSE(r.Due(1352));
    CHECK(r.Due(1350 + kDelayMs));   // its follow-up at 1650
    CHECK_FALSE(r.Due(5000));
}

TEST_CASE("map refresh: a received item and value is asked once a window, a new value or a new window asks again") {
    CoopMapRefresh::Refresher r;
    r.SetInPlay(true);
    r.Want(100, 0xabcd, 0x0f);
    CHECK(r.Due(100 + kDelayMs));
    for (std::uint64_t t = 1000; t < 10000; t += 100) {   // the same floors traded back and forth
        r.Want(t, 0xabcd, 0x0f);
        CHECK_FALSE(r.Due(t + kDelayMs));
    }
    r.Want(20000, 0xabcd, 0x1f);  // a new floor
    CHECK(r.Due(20000 + kDelayMs));
    r.Want(21000, 0x1234, 0x0f);  // another item, the same value
    CHECK(r.Due(21000 + kDelayMs));
    r.SetInPlay(false);
    r.SetInPlay(true);
    r.Want(30000, 0xabcd, 0x1f);  // a new window
    CHECK(r.Due(30000 + kDelayMs));
}

TEST_CASE("map refresh: a short gap in Link's reading is the same window, a real load a new one") {
    CoopMapRefresh::Refresher r;
    r.SetInPlay(true, 1000);
    std::uint64_t t = 1000;
    for (int i = 0; i < CoopMapRefresh::kMaxPerWindow; ++i, t += 1000) {
        r.WantNow(t);
        CHECK(r.Due(t));
    }
    r.SetInPlay(false, t);  // a frame or two with no Link reading
    r.SetInPlay(true, t + CoopMapRefresh::kLoadMs - 1);
    r.WantNow(t + 600);
    CHECK_FALSE(r.Due(t + 600));  // still capped: a loop with gaps in the reading does not blink again
    r.SetInPlay(false, t + 1000);  // a room or scene load
    r.SetInPlay(true, t + 1000 + CoopMapRefresh::kLoadMs);
    r.WantNow(t + 2000);
    CHECK(r.Due(t + 2000));
}
