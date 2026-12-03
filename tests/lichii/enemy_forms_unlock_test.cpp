// Tests for enemy forms' kill gate (lichii/hook/coop_enemy_forms_unlock.cpp, row 342, forms-gate-342).
#include <doctest/doctest.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "coop/protocol/codec.hpp"
#include "coop_enemy_forms.h"
#include "coop_enemy_forms_unlock.h"

using namespace CoopEnemyFormsUnlock;

namespace {

// A save's Int flags: hash -> value; a hash not in it reads as none (not a flag, or no save).
struct Save {
    std::map<std::uint32_t, std::int32_t> ints;
    bool full = false;  // the game's write queue is full: writes fail
    ReadInt Reader() {
        return [this](std::uint32_t h) -> std::optional<std::int32_t> {
            const auto it = ints.find(h);
            return it == ints.end() ? std::nullopt : std::optional<std::int32_t>(it->second);
        };
    }
    WriteInt Writer() {
        return [this](std::uint32_t h, std::int32_t v) {
            if (full || ints.count(h) == 0) {
                return false;
            }
            ints[h] = v;
            return true;
        };
    }
};

std::uint32_t Hash(std::string_view counter) {
    return coop::protocol::flag_hash("DefeatedEnemyNum." + std::string(counter));
}

}  // namespace

TEST_CASE("forms gate: the counter table is the game's names, sorted, and every hash is its Int's name") {
    const auto& all = Counters();
    REQUIRE(all.size() > 100);
    for (std::size_t i = 0; i < all.size(); ++i) {
        CAPTURE(all[i].actor);
        CHECK(all[i].hash == Hash(all[i].counter));
        if (i > 0) {
            CHECK(all[i - 1].actor < all[i].actor);  // (CounterFor's binary search)
        }
    }
}

TEST_CASE("forms gate: variants raise their base kind's counter, as each enemy's own param says") {
    const auto stal = CounterFor("Enemy_Stalchild");
    REQUIRE(stal);
    CHECK(stal->counter == "Enemy_Stalchild");
    CHECK(stal->hash == 907772845u);  // GameDataList Int DefeatedEnemyNum.Enemy_Stalchild
    const auto big = CounterFor("Enemy_Stalchild_Big");
    REQUIRE(big);
    CHECK(big->hash == stal->hash);
    const auto child = CounterFor("Enemy_Stalfos_ForChild");
    REQUIRE(child);
    CHECK(child->counter == "Enemy_Stalfos");
    CHECK_FALSE(CounterFor("Enemy_NotAnEnemy"));
    CHECK_FALSE(CounterFor(""));
    CHECK(IsCounter(stal->hash));
    CHECK_FALSE(IsCounter(0));
    CHECK_FALSE(IsCounter(Hash("Enemy_NotAnEnemy")));
}

TEST_CASE("forms gate: every form kind has a counter (else it could never be unlocked)") {
    for (const auto& form : CoopEnemyForms::kForms) {
        CAPTURE(form.enemy);
        CHECK(CounterFor(form.enemy));
    }
}

TEST_CASE("forms gate: a kind is unlocked while its counter in the loaded save is above 0") {
    Save save;
    const std::uint32_t stal = Hash("Enemy_Stalchild");
    const std::uint32_t moblin = Hash("Enemy_Moblin");
    save.ints = {{stal, 0}, {moblin, 0}};
    const std::vector<std::string_view> kinds{"Enemy_Stalchild", "Enemy_Moblin"};
    Book b;
    CHECK_FALSE(b.Read(kinds, save.Reader()));  // nothing killed: no change from the empty book
    CHECK_FALSE(b.Unlocked("Enemy_Stalchild"));
    CHECK(b.Kinds().empty());
    const auto g0 = b.Generation();

    save.ints[stal] = 1;  // the game's death procedure raised it (a kill, also one made in a form)
    CHECK(b.Read(kinds, save.Reader()));
    CHECK(b.Unlocked("Enemy_Stalchild"));
    CHECK_FALSE(b.Unlocked("Enemy_Moblin"));
    CHECK(b.Generation() == g0 + 1);
    CHECK(b.Kinds() == std::vector<std::string>{"Enemy_Stalchild"});

    save.ints[stal] = 7;  // more kills: no change
    CHECK_FALSE(b.Read(kinds, save.Reader()));
    CHECK(b.Generation() == g0 + 1);

    save.ints[moblin] = 2;  // the list keeps the kinds' order
    CHECK(b.Read(kinds, save.Reader()));
    CHECK(b.Kinds() == std::vector<std::string>{"Enemy_Stalchild", "Enemy_Moblin"});

    SUBCASE("another save loaded: its own counters") {
        save.ints = {{stal, 0}, {moblin, 3}};
        CHECK(b.Read(kinds, save.Reader()));
        CHECK(b.Kinds() == std::vector<std::string>{"Enemy_Moblin"});
    }
    SUBCASE("a read that fails keeps the kind as it was") {
        save.ints.erase(stal);
        CHECK_FALSE(b.Read(kinds, save.Reader()));
        CHECK(b.Unlocked("Enemy_Stalchild"));
    }
    SUBCASE("back to the title: nothing unlocked") {
        CHECK(b.Clear());
        CHECK(b.Kinds().empty());
        CHECK_FALSE(b.Clear());
    }
    SUBCASE("a kind no longer in the list is not unlocked") {
        CHECK(b.Read({"Enemy_Moblin"}, save.Reader()));
        CHECK_FALSE(b.Unlocked("Enemy_Stalchild"));
    }
}

TEST_CASE("forms gate: a kind with no counter (a boss, a typo) is never unlocked") {
    Save save;
    save.ints = {{Hash("Enemy_NotAnEnemy"), 5}};
    Book b;
    CHECK_FALSE(b.Read({"Enemy_NotAnEnemy"}, save.Reader()));
    CHECK_FALSE(b.Unlocked("Enemy_NotAnEnemy"));
    CHECK_FALSE(b.Read({"Enemy_Stalchild"}, nullptr));  // no reader: nothing
}

TEST_CASE("forms gate: another game's kill for us sets our counter 0 -> 1 once, the game's own way") {
    Save save;
    const std::uint32_t stal = Hash("Enemy_Stalchild");
    save.ints = {{stal, 0}};
    Credits c;
    CHECK_FALSE(c.Add(0));
    CHECK_FALSE(c.Add(Hash("Enemy_NotAnEnemy")));  // not a counter: dropped
    CHECK(c.Add(stal));
    CHECK(c.Add(stal));
    save.full = true;  // the game's queue is full: they wait
    CHECK(c.Apply(save.Reader(), save.Writer()).empty());
    CHECK(c.Waiting() == 2);
    save.full = false;
    CHECK(c.Apply(save.Reader(), save.Writer()).size() == 1);  // two credits of one counter at 0: one write of 1
    CHECK(save.ints[stal] == 1);
    CHECK(c.Waiting() == 0);
    SUBCASE("already counted (a copy's own death here, or an earlier credit): no write") {
        save.ints[stal] = 3;
        CHECK(c.Add(stal));
        CHECK(c.Apply(save.Reader(), save.Writer()).empty());
        CHECK(save.ints[stal] == 3);
        CHECK(c.Waiting() == 0);
    }
    SUBCASE("the save left: waiting credits are dropped") {
        CHECK(c.Add(stal));
        c.Clear();
        CHECK(c.Waiting() == 0);
    }
    SUBCASE("no save (no read): it waits") {
        CHECK(c.Add(stal));
        CHECK(c.Apply([](std::uint32_t) { return std::optional<std::int32_t>{}; }, save.Writer()).empty());
        CHECK(c.Waiting() == 1);
    }
    SUBCASE("at most kMax wait") {
        for (std::size_t i = 0; i < Credits::kMax; ++i) {
            CHECK(c.Add(stal));
        }
        CHECK_FALSE(c.Add(stal));
    }
}

TEST_CASE("forms gate: Frame reads every kReadMs, nothing with forms off or no save, and applies credits") {
    Save save;
    const std::uint32_t stal = Hash("Enemy_Stalchild");
    save.ints = {{stal, 0}};
    const std::vector<std::string_view> kinds{"Enemy_Stalchild"};
    int reads = 0;
    const ReadInt read = [&](std::uint32_t h) {
        ++reads;
        return save.Reader()(h);
    };
    // Forms off (LICHII_COOP_ENEMY_FORMS=0): no read, no write, nothing unlocked.
    CHECK(Frame(false, true, kinds, read, save.Writer(), 1000, false).empty());
    CHECK(reads == 0);
    CHECK(Frame(true, false, kinds, read, save.Writer(), 1000, false).empty());  // no save in play
    CHECK(reads == 0);
    CHECK(Frame(true, true, kinds, read, save.Writer(), 1000, false).empty());
    CHECK(reads == 1);
    CHECK_FALSE(Unlocked("Enemy_Stalchild"));
    save.ints[stal] = 1;
    CHECK(Frame(true, true, kinds, read, save.Writer(), 1000 + kReadMs - 1, false).empty());  // not yet
    CHECK(reads == 1);
    const auto g = Generation();
    CHECK(Frame(true, true, kinds, read, save.Writer(), 1000 + kReadMs, false).size() == 1);
    CHECK(Unlocked("Enemy_Stalchild"));
    CHECK(UnlockedKinds() == std::vector<std::string>{"Enemy_Stalchild"});
    CHECK(Generation() == g + 1);
    // A credit is written in the next frame and read back at once.
    CHECK(Credit(stal));
    CHECK_FALSE(Credit(12345u));
    CHECK(Frame(true, true, kinds, read, save.Writer(), 1000 + kReadMs + 1, false).empty());  // counted already: no write
    CHECK(save.ints[stal] == 1);
    // A credit waiting when the save leaves is not written into the next save.
    save.ints[stal] = 0;
    CHECK(Credit(stal));
    CHECK(Frame(true, false, kinds, read, save.Writer(), 2000, false).size() == 2);  // (locked + dropped)
    CHECK(Frame(true, true, kinds, read, save.Writer(), 2001, false).empty());
    CHECK(save.ints[stal] == 0);
    CHECK(Credit(stal));  // in play: 0 -> 1
    CHECK(Frame(true, true, kinds, read, save.Writer(), 2002, false).size() == 2);  // (credited + unlocked)
    CHECK(save.ints[stal] == 1);
    // Forms off again: nothing unlocked.
    CHECK(Frame(false, true, kinds, read, save.Writer(), 5000, false).size() == 1);
    CHECK_FALSE(Unlocked("Enemy_Stalchild"));
    CHECK(UnlockedKinds().empty());
}

TEST_CASE("forms gate: P5 kinds count their own kills") {
    for (const char* kind : {"Enemy_IronKnuckle_Silver", "Enemy_IronKnuckle_White", "Enemy_Wolfos_White",
                             "Enemy_Dodongo", "Enemy_BabyDodongo"}) {
        CAPTURE(kind);
        const auto c = CounterFor(kind);
        REQUIRE(c);
        CHECK(c->counter == kind);
    }
    // King Dodongo's spawned babies count as Baby Dodongo kills (the game's own fold).
    const auto spawn = CounterFor("Enemy_DungeonBoss_Dodongo_SpawnBabyDodongo");
    REQUIRE(spawn);
    CHECK(spawn->counter == "Enemy_BabyDodongo");
}

TEST_CASE("forms gate: P6 kinds count their own kills, the fixed Freezard folds to Freezard") {
    for (const char* kind : {"Enemy_Freezard", "Enemy_MiddleBoss_Lizalfos", "Enemy_Tektite_Blue", "Enemy_Tektite_Red"}) {
        CAPTURE(kind);
        const auto c = CounterFor(kind);
        REQUIRE(c);
        CHECK(c->counter == kind);
    }
    const auto fixed = CounterFor("Enemy_Freezard_Fixed");
    REQUIRE(fixed);
    CHECK(fixed->counter == "Enemy_Freezard");
    // A plain Lizalfos counts as itself, not as the mid-boss kind (its own counter).
    const auto plain = CounterFor("Enemy_Lizalfos");
    REQUIRE(plain);
    CHECK(plain->counter == "Enemy_Lizalfos");
}

TEST_CASE("forms gate: P4 kinds count their own kills, their variants fold to them") {
    for (const char* kind : {"Enemy_Dinolfos", "Enemy_IronKnuckle_Black", "Enemy_LikeLike", "Enemy_TorchSlug",
                             "Enemy_ReDead", "Enemy_Gibdo"}) {
        CAPTURE(kind);
        const auto c = CounterFor(kind);
        REQUIRE(c);
        CHECK(c->counter == kind);
    }
    const auto redead = CounterFor("Enemy_ReDead_AlwaysRespawn");
    REQUIRE(redead);
    CHECK(redead->counter == "Enemy_ReDead");
}

TEST_CASE("forms gate: P7 Big Octo counts its own kills") {
    const auto c = CounterFor("Enemy_MiddleBoss_BigOcto");
    REQUIRE(c);
    CHECK(c->counter == "Enemy_MiddleBoss_BigOcto");
}

TEST_CASE("forms gate: LICHII_COOP_FORMS_ALL is off unless 1/on") {
    CHECK(std::string_view(kAllSwitch) == "LICHII_COOP_FORMS_ALL");
    CHECK_FALSE(AllSwitchOn(nullptr));  // the normal kit: no line, no variable
    CHECK_FALSE(AllSwitchOn(""));
    CHECK_FALSE(AllSwitchOn("0"));
    CHECK_FALSE(AllSwitchOn("off"));
    CHECK_FALSE(AllSwitchOn("yes please"));
    CHECK(AllSwitchOn("1"));  // the owner's playtest kit: LICHII_COOP_FORMS_ALL=1 in coop-options.ini
    CHECK(AllSwitchOn("on"));
    CHECK(AllSwitchOn("ON"));
    CHECK(AllSwitchOn("On"));
}

TEST_CASE("forms gate: all unlocked offers every finished kind with no kill, and writes nothing") {
    // Every kind of the forms table (kForms, the 20 finished kinds), nothing killed on this save.
    std::vector<std::string_view> kinds;
    Save save;
    for (const auto& form : CoopEnemyForms::kForms) {
        kinds.push_back(form.enemy);
        if (const auto c = CounterFor(form.enemy)) {
            save.ints[c->hash] = 0;
        }
    }
    REQUIRE(kinds.size() == 20);
    int reads = 0;
    const ReadInt read = [&](std::uint32_t h) {
        ++reads;
        return save.Reader()(h);
    };
    const auto before = save.ints;

    // The pure book: off -> nothing, all -> every kind (in the table's order), off again -> back to the save's record.
    Book b;
    CHECK_FALSE(b.Read(kinds, read));
    CHECK(b.Kinds().empty());
    reads = 0;
    CHECK(b.Read(kinds, read, true));
    CHECK(reads == 0);  // no counter read
    std::vector<std::string> all(kinds.begin(), kinds.end());
    CHECK(b.Kinds() == all);
    for (const auto k : kinds) {
        CAPTURE(k);
        CHECK(b.Unlocked(k));
    }
    CHECK_FALSE(b.Unlocked("Enemy_NotAnEnemy"));  // only the listed kinds
    CHECK(b.Read(kinds, read, false));
    CHECK(b.Kinds().empty());

    // The frame (the module's path): from a clean state, the first read in play unlocks all 20; no save write.
    CHECK(Frame(false, true, kinds, read, save.Writer(), 100000, true).size() <= 1);  // (forms off: cleared)
    CHECK(UnlockedKinds().empty());
    CHECK(Frame(true, false, kinds, read, save.Writer(), 100001, true).empty());  // no save in play: none
    CHECK(UnlockedKinds().empty());
    const auto lines = Frame(true, true, kinds, read, save.Writer(), 100002, true);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].find("LICHII_COOP_FORMS_ALL=1") != std::string::npos);
    CHECK(UnlockedKinds() == all);
    for (const auto k : kinds) {
        CAPTURE(k);
        CHECK(Unlocked(k));
    }
    CHECK(save.ints == before);  // the save's own record is untouched
    // Forms off (LICHII_COOP_ENEMY_FORMS=0) still wins over it: nothing unlocked.
    CHECK(Frame(false, true, kinds, read, save.Writer(), 200000, true).size() == 1);
    CHECK(UnlockedKinds().empty());
}
