// Tests for the shared bean spots (lichii/hook/coop_bean_spots.h; reports/design-bean-plants-shared-0143.md):
// a bean one player plants is planted in every game, by the pickup rule for a named Bool.
#include <doctest/doctest.h>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "coop_bean_spots.h"
#include "coop_chests.h"
#include "coop_scrub_sale.h"
#include "coop_shop_sale.h"
#include "coop_story.h"
#include "coop/host/flag_watcher.hpp"
#include "coop/host/game_items.hpp"
#include "coop/protocol/codec.hpp"

namespace host = coop::host;
namespace proto = coop::protocol;

namespace {

constexpr std::uint32_t kOther = 0x4b640f7e;  // DodongoCavern_Room02_EventFinish: an ordinary shared flag

class Game : public host::FlagStore {
public:
    std::map<host::FlagKey, proto::FlagEntry> values;
    void set(host::FlagKey key, std::uint32_t v) { values[key] = {key, proto::FlagKind::boolean, v}; }
    std::optional<proto::FlagEntry> read(host::FlagKey key) override {
        const auto it = values.find(key);
        if (it == values.end()) return std::nullopt;
        return it->second;
    }
    bool write(const proto::FlagEntry& e) override {
        if (!values.contains(e.key)) return false;
        values[e.key] = e;
        return true;
    }
};

host::FlagKey Key(const CoopBeanSpots::Spot& s) { return host::FlagKey(s.flag, std::uint16_t{0}); }

// As the hook does at a session's Begin (sharing on, LICHII_COOP_BEANS not 0).
void Register(host::FlagWatcher& w) {
    for (const auto& s : CoopBeanSpots::kSpots) w.share_pickup_named(Key(s));
}

// Every flag entry in what a frame sent (FLAG_SET, FLAG_STATE, FLAG_SNAPSHOT, FLAG_RESET).
std::vector<proto::FlagEntry> Sent(const std::vector<host::Outgoing>& out) {
    std::vector<proto::FlagEntry> all;
    for (const auto& o : out) {
        proto::Message m;
        if (proto::decode(o.bytes, m) != proto::Error::none) continue;
        const std::vector<proto::FlagEntry>* flags = nullptr;
        if (const auto* s = std::get_if<proto::FlagSet>(&m)) flags = &s->flags;
        if (const auto* s = std::get_if<proto::FlagState>(&m)) flags = &s->flags;
        if (const auto* s = std::get_if<proto::FlagSnapshot>(&m)) flags = &s->flags;
        if (const auto* s = std::get_if<proto::FlagReset>(&m)) flags = &s->flags;
        if (flags) all.insert(all.end(), flags->begin(), flags->end());
    }
    return all;
}

bool Has(const std::vector<proto::FlagEntry>& sent, host::FlagKey key, std::optional<std::uint32_t> value = {}) {
    for (const auto& e : sent) {
        if (e.key == key && (!value || e.value == *value)) return true;
    }
    return false;
}

host::SharedFlags List() { return host::SharedFlags({host::FlagKey(kOther, std::uint16_t{0})}); }

}  // namespace

TEST_CASE("bean spots: 11 soils, each flag the Murmur3 of its struct member's name, no other list shares one") {
    CHECK(CoopBeanSpots::kSpots.size() == 11);
    std::set<std::uint32_t> flags;
    std::set<std::uint64_t> placements;
    for (const auto& s : CoopBeanSpots::kSpots) {
        flags.insert(s.flag);
        placements.insert(s.placement);
        const std::string name = std::string(CoopBeanSpots::kStruct) + "." + std::to_string(s.placement);
        CHECK(proto::flag_hash(name) == s.flag);
        CHECK(CoopBeanSpots::SpotOf(s.flag) == &s);
        CHECK_FALSE(s.area.empty());
        // One rule per flag: none of them is an item, a story flag, a chest's, a sale's or a gift's.
        CHECK(host::find_item(s.flag) == nullptr);
        for (const auto& f : CoopStory::Flags()) CHECK(f.hash != s.flag);
        for (const auto& o : CoopChests::OpenedFlags()) CHECK(o.flag != s.flag);
        CHECK_FALSE(CoopScrubSale::IsSaleFlag(s.flag));
        for (const auto& g : CoopShopSale::kOnceGifts) CHECK(g.hash != s.flag);
    }
    CHECK(flags.size() == 11);
    CHECK(placements.size() == 11);
    // The owner-check spot (Kokiri Forest, by the shop) and the design's vectors.
    CHECK(proto::flag_hash("IsPlantedMagicBean_SmallFarm.6092667454768667954") == 0xb55acaddu);
    REQUIRE(CoopBeanSpots::SpotOf(0xb55acaddu) != nullptr);
    CHECK(CoopBeanSpots::SpotOf(0xb55acaddu)->area == "KokiriForest");
    CHECK(CoopBeanSpots::SpotOf(0x5eea40a6u)->area == "ZoraRiver");
    CHECK(CoopBeanSpots::SpotOf(kOther) == nullptr);
}

TEST_CASE("bean spots: the bean count stays each player's own") {
    const auto* stock = host::find_item(0xb003124du);  // PouchData.Item_MagicBean.StockNum
    REQUIRE(stock != nullptr);
    CHECK(stock->rule == host::ItemRule::per_player);
}

TEST_CASE("bean spots: planted in A, written in B and in B's written-for-others list, B's later 0 lowers no one") {
    const auto key = Key(CoopBeanSpots::kSpots[8]);  // Kokiri Forest
    Game a;
    Game b;
    for (const auto& s : CoopBeanSpots::kSpots) {
        a.set(Key(s), 0);
        b.set(Key(s), 0);
    }
    host::FlagWatcher wa(List(), host::FlagRole::player);
    host::FlagWatcher wb(List(), host::FlagRole::player);
    Register(wa);
    Register(wb);
    wa.frame(a);
    wb.frame(b);

    a.set(key, 1);  // A's planting scene sets the soil's Bool
    const auto sent = Sent(wa.frame(a));
    REQUIRE(sent.size() == 1);
    CHECK(Has(sent, key, 1));
    const proto::FlagState state{1, sent};  // the host's answer goes to everyone
    wa.receive(proto::Message{state});
    wb.receive(proto::Message{state});
    wa.frame(a);
    wb.frame(b);
    CHECK(b.values[key].value == 1);
    CHECK(wb.take_written_for_others() == std::vector<host::FlagKey>{key});
    CHECK(wa.take_written_for_others().empty());  // planted here: nothing written for another

    b.set(key, 0);  // B's game goes back to 0 (an older save of B's)
    for (int i = 0; i < 4; ++i) CHECK_FALSE(Has(Sent(wb.frame(b)), key, 0));
    CHECK(a.values[key].value == 1);
}

TEST_CASE("bean spots: a joiner takes the group's plants, his own plant stays his and is not sent") {
    const auto group = Key(CoopBeanSpots::kSpots[0]);
    const auto own = Key(CoopBeanSpots::kSpots[1]);
    Game b;
    for (const auto& s : CoopBeanSpots::kSpots) b.set(Key(s), 0);
    b.set(own, 1);  // planted in the joiner's own save only
    host::FlagWatcher wb(List(), host::FlagRole::player);
    Register(wb);
    CHECK_FALSE(Has(Sent(wb.frame(b)), own));
    proto::FlagSnapshot snap;
    snap.flags = {{group, proto::FlagKind::boolean, 1}, {own, proto::FlagKind::boolean, 0}};
    wb.receive(proto::Message{snap});
    for (int i = 0; i < 4; ++i) CHECK_FALSE(Has(Sent(wb.frame(b)), own));
    CHECK(b.values[group].value == 1);  // the group's plant raises his 0
    CHECK(b.values[own].value == 1);    // the host's 0 is not taken
    CHECK(wb.take_written_for_others() == std::vector<host::FlagKey>{group});
}

TEST_CASE("bean spots: the host's table after its save load sends its plants, never a 0 for a spot") {
    const auto planted = Key(CoopBeanSpots::kSpots[2]);
    const auto other = host::FlagKey(kOther, std::uint16_t{0});
    Game store;
    for (const auto& s : CoopBeanSpots::kSpots) store.set(Key(s), 0);
    store.set(other, 0);
    host::FlagWatcher w(List(), host::FlagRole::host);
    Register(w);
    w.set_loading(true);
    w.set_scene(false);
    w.set_title(true);
    w.request_snapshot();  // the session starts on the title
    for (int i = 0; i < host::FlagWatcher::kTitleFrames + 2; ++i) CHECK(w.frame(store).empty());
    store.set(planted, 1);  // the host's save
    w.frame(store);
    w.set_title(false);
    w.set_scene(true);
    w.set_loading(false);
    std::vector<proto::FlagEntry> sent;
    for (int i = 0; i <= host::FlagWatcher::kSettleFrames + 1; ++i) {
        const auto s = Sent(w.frame(store));
        sent.insert(sent.end(), s.begin(), s.end());
    }
    CHECK(Has(sent, planted, 1));
    CHECK(Has(sent, other, 0));  // the table went out whole
    for (const auto& s : CoopBeanSpots::kSpots) CHECK_FALSE(Has(sent, Key(s), 0));
}
