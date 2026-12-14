// Tests for row 953's physics load counters, line and warning (lichii/hook/coop_body_count.h).
#include <doctest/doctest.h>

#include <string>

#include "coop_body_count.h"

using CoopBodyCount::Counts;
using CoopBodyCount::Rise;

TEST_CASE("body count: a normal session says nothing, solo (all zero) says nothing") {
    Rise rise;
    CHECK_FALSE(rise.Check(1000, Counts{}).has_value());
    Counts c;
    c.game_actors = 400;
    c.puppets = 3;
    c.natives = 3;
    c.copies = 6;
    for (std::uint64_t t = 0; t < 600'000; t += 16) {
        CHECK_FALSE(rise.Check(t, c).has_value());
    }
    CHECK_FALSE(Counts{}.Any());
    CHECK(c.Any());
}

TEST_CASE("body count: high counts warn once, again only on a new peak and never within the gap") {
    Rise rise;
    Counts c;
    c.game_actors = CoopBodyCount::kHighActors;
    c.commit_free_mb = 900;
    auto first = rise.Check(5000, c);
    REQUIRE(first.has_value());
    CHECK(first->find("physics load: many bodies") == 0);
    CHECK(first->find("actors=1500") != std::string::npos);
    CHECK(first->find("commit_free=900 MB") != std::string::npos);
    CHECK_FALSE(rise.Check(5016, c).has_value());           // same counts
    c.game_actors = 2000;                                   // a new peak, but inside the gap
    CHECK_FALSE(rise.Check(6000, c).has_value());
    CHECK(rise.Check(5000 + CoopBodyCount::kGapMs, c).has_value());
    CHECK_FALSE(rise.Check(5000 + 3 * CoopBodyCount::kGapMs, c).has_value());   // no new peak
    c.puppets = 30;
    c.copies = 16;                                           // ours 46 >= kHighOurs: a new peak of ours
    CHECK(rise.Check(5000 + 4 * CoopBodyCount::kGapMs, c).has_value());
}

TEST_CASE("body count: an actor left untracked warns even with low counts, once per new one") {
    Rise rise;
    Counts c;
    c.game_actors = 300;
    c.leaked_late = 1;
    auto w = rise.Check(1000, c);
    REQUIRE(w.has_value());
    CHECK(w->find("left in the game untracked") != std::string::npos);
    CHECK(w->find("left untracked=1 (late 1, strays 0)") != std::string::npos);
    CHECK(w->find("commit_free=?") != std::string::npos);
    CHECK_FALSE(rise.Check(1000 + CoopBodyCount::kGapMs, c).has_value());
    c.leaked_strays = 1;
    CHECK(rise.Check(1000 + 2 * CoopBodyCount::kGapMs, c).has_value());
}

TEST_CASE("body count: the counters read back what their owners set") {
    using CoopBodyCount::Field;
    CoopBodyCount::Set(Field::game_actors, 321);
    CoopBodyCount::Set(Field::puppets, 2);
    CoopBodyCount::Set(Field::natives, 1);
    CoopBodyCount::Set(Field::strays, 1);
    CoopBodyCount::Set(Field::copies, 4);
    CoopBodyCount::Add(Field::leaked_late);
    CoopBodyCount::SetCommitFree(2048);
    const Counts c = CoopBodyCount::Read();
    CHECK(c.game_actors == 321);
    CHECK(c.Ours() == 7);
    CHECK(c.leaked_late >= 1);
    CHECK(c.commit_free_mb == 2048);
    CHECK(CoopBodyCount::Line(c).find("physics load: actors=321 ours=7 (puppets=2 real=1 strays=1 late=0 copies=4)") == 0);
}
