// design-flag-heal-0142 phase 1: the flag digest (coop/host/flag_digest.hpp) and its compare.
#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "coop/host/flag_digest.hpp"
#include "coop/host/flag_watcher.hpp"
#include "coop/host/game_items.hpp"
#include "coop/protocol/codec.hpp"

using namespace coop::host;
namespace proto = coop::protocol;

namespace {

constexpr FlagKey kNayru{0x00b44241u, 0};   // IsGet.Item_NayruLove: an item of the any rule
constexpr FlagKey kGauntlet{0x0012b8c0u, 0};  // PouchData.Armor_Adult_Gauntlet_Silver.StockNum: max rule
constexpr FlagKey kGate{0x5000u, 0};        // shared up-only (share_up_only)
constexpr FlagKey kSwitch{0x6000u, 0};      // shared, no digest class (it may go down)
constexpr FlagKey kDown{0x7000u, 0};        // down-only
const FlagKey kSkull = FlagKey::key64_flag(0x2fa4c1d09b7e6a35ull);  // a one-time pickup

class Store : public FlagStore {
 public:
  std::map<FlagKey, proto::FlagEntry> values;
  std::optional<proto::FlagEntry> read(FlagKey key) override {
    const auto it = values.find(key);
    if (it == values.end()) return std::nullopt;
    return it->second;
  }
  std::vector<FlagKey> busy_keys;  // the game's queue has no room for these now (issue 175)
  bool busy(FlagKey key) override { return std::find(busy_keys.begin(), busy_keys.end(), key) != busy_keys.end(); }
  bool write(const proto::FlagEntry& e) override {
    if (busy(e.key)) return false;
    values[e.key] = e;
    return true;
  }
  void set(FlagKey key, std::uint32_t v, proto::FlagKind kind = proto::FlagKind::boolean) { values[key] = {key, kind, v}; }
};

FlagWatcher watcher(FlagRole role = FlagRole::player) {
  FlagWatcher w(SharedFlags({kNayru, kGauntlet, kSwitch}), role);
  w.share_up_only(kGate);
  w.share_down_only(kDown);
  w.share_pickup(kSkull);
  return w;
}

Store game() {
  Store s;
  s.set(kNayru, 1);
  s.set(kGauntlet, 2, proto::FlagKind::int32);
  s.set(kGate, 1);
  s.set(kSwitch, 1);
  s.set(kDown, 0);
  s.set(kSkull, 1);
  return s;
}

// fold_digest reads through a FlagStore&: a fresh game() is kept for the call.
DigestFold fold(const FlagWatcher& w, Store s) { return fold_digest(w, s); }

std::uint64_t bit(const FlagKey& k) { return std::uint64_t{1} << digest_bucket(k); }

}  // namespace

TEST_CASE("flag digest: the classes are the values that only go up for the group") {
  const FlagWatcher w = watcher();
  CHECK(w.digest_class(kNayru) == FlagWatcher::DigestClass::monotone);
  CHECK(w.digest_class(kGauntlet) == FlagWatcher::DigestClass::monotone);
  CHECK(w.digest_class(kGate) == FlagWatcher::DigestClass::monotone);
  CHECK(w.digest_class(kSkull) == FlagWatcher::DigestClass::pickup);
  CHECK(w.digest_class(kSwitch) == FlagWatcher::DigestClass::none);
  CHECK(w.digest_class(kDown) == FlagWatcher::DigestClass::none);
  CHECK(w.digest_class(FlagKey{0x00c2ee37u, 0}) == FlagWatcher::DigestClass::none);  // an item not shared here
  CHECK_FALSE(w.digest_held(kGauntlet));
}

TEST_CASE("flag digest: equal games give equal digests, one flag off changes one bucket") {
  const FlagWatcher host = watcher(FlagRole::host);
  const FlagWatcher guest = watcher();
  Store a = game();
  Store b = game();
  b.set(kSwitch, 0);  // not in the digest: may differ
  const DigestFold fa = fold_digest(host, a);
  const DigestFold fb = fold_digest(guest, b);
  CHECK(fa.digest == fb.digest);
  CHECK(fa.digest.count == 3);  // Nayru, the gauntlet, the gate; the pickup not in the list id
  CHECK(fa.digest.held == 0);

  // A pickup the other game has seen (shared) but not taken: the same digest and list id.
  FlagWatcher seen = watcher();
  seen.share_pickup(FlagKey::key64_flag(0x1234ull));
  b.set(FlagKey::key64_flag(0x1234ull), 0);
  CHECK(fold_digest(seen, b).digest == fa.digest);

  for (const FlagKey k : {kNayru, kGate, kSkull}) {
    Store c = game();
    c.set(k, 0);
    const DigestFold fc = fold_digest(guest, c);
    std::uint64_t differ = 0;
    for (std::size_t i = 0; i < kDigestBuckets; ++i) {
      if (fc.digest.buckets[i] != fa.digest.buckets[i]) differ |= std::uint64_t{1} << i;
    }
    CHECK(differ == bit(k));
  }
  Store d = game();
  d.set(kGauntlet, 3, proto::FlagKind::int32);  // an upgrade tier further
  CHECK(fold_digest(guest, d).digest.buckets[digest_bucket(kGauntlet)] !=
        fa.digest.buckets[digest_bucket(kGauntlet)]);
}

TEST_CASE("flag digest: a bucket is a finding only after two digests in a row with neither side changed") {
  const FlagWatcher host = watcher(FlagRole::host);
  const FlagWatcher guest = watcher();
  Store h = game();
  Store g = game();
  g.set(kNayru, 0);  // the guest lacks an item
  FlagHeal heal;
  std::vector<std::string> lines;
  auto r = heal.compare(fold_digest(host, h).digest, fold_digest(guest, g), 1'000'000, lines);
  CHECK(r.differ == bit(kNayru));
  CHECK(r.twice == 0);
  CHECK(lines.empty());
  r = heal.compare(fold_digest(host, h).digest, fold_digest(guest, g), 16'000'000, lines);
  CHECK(r.twice == bit(kNayru));
  REQUIRE(lines.size() == 1);
  CHECK(lines[0].find("coop: flags: heal: 1 bucket differ (keys b" + std::to_string(digest_bucket(kNayru))) == 0);
  r = heal.compare(fold_digest(host, h).digest, fold_digest(guest, g), 31'000'000, lines);
  CHECK(r.twice == bit(kNayru));
  CHECK(lines.size() == 1);  // said once while it stays the same

  // In flight: the host's value moves between digests (a change not here yet): never twice.
  FlagHeal moving;
  lines.clear();
  Store h2 = game();
  h2.set(kGauntlet, 3, proto::FlagKind::int32);
  CHECK(moving.compare(fold_digest(host, h2).digest, fold(guest, game()), 1, lines).twice == 0);
  h2.set(kGauntlet, 4, proto::FlagKind::int32);
  CHECK(moving.compare(fold_digest(host, h2).digest, fold(guest, game()), 2, lines).twice == 0);
  // ... or ours moves (the answer is being written): never twice either.
  Store g2 = game();
  g2.set(kGauntlet, 3, proto::FlagKind::int32);
  CHECK(moving.compare(fold_digest(host, h2).digest, fold_digest(guest, g2), 3, lines).twice == 0);
  CHECK(lines.empty());
  // The change arrives: equal again, and said so.
  CHECK(moving.compare(fold_digest(host, h2).digest, fold_digest(guest, h2), 4, lines).differ == 0);
  REQUIRE(lines.size() == 1);
  CHECK(lines[0].find("coop: flags: heal: digests equal (3 flags, 0 buckets held)") == 0);
}

TEST_CASE("flag digest: a held bucket (either side) is not compared and its mark is cleared") {
  const FlagWatcher host = watcher(FlagRole::host);
  const FlagWatcher guest = watcher();
  Store g = game();
  g.set(kGate, 0);
  FlagHeal heal;
  std::vector<std::string> lines;
  proto::FlagDigest d = fold(host, game()).digest;
  CHECK(heal.compare(d, fold_digest(guest, g), 1, lines).differ == bit(kGate));
  d.held = bit(kGate);  // the host keeps a key of that bucket lower on purpose now
  const auto r = heal.compare(d, fold_digest(guest, g), 2, lines);
  CHECK(r.differ == 0);
  CHECK(r.held == bit(kGate));
  d.held = 0;
  CHECK(heal.compare(d, fold_digest(guest, g), 3, lines).twice == 0);  // the mark was cleared: starts again
  // A key we cannot read holds its bucket on our side.
  Store u = game();
  u.values.erase(kGate);
  CHECK(fold_digest(guest, u).digest.held == bit(kGate));
}

TEST_CASE("flag digest: another list is not compared, said once") {
  const FlagWatcher host = watcher(FlagRole::host);
  FlagWatcher guest = watcher();
  guest.share_up_only(FlagKey{0x5001u, 0});
  FlagHeal heal;
  std::vector<std::string> lines;
  Store g = game();
  g.set(kNayru, 0);
  for (int i = 0; i < 3; ++i) {
    const auto r = heal.compare(fold(host, game()).digest, fold_digest(guest, g), 1 + i, lines);
    CHECK(r.list_differs);
    CHECK(r.twice == 0);
  }
  REQUIRE(lines.size() == 1);
  CHECK(lines[0].find("the host's flag list is not ours") != std::string::npos);
}

TEST_CASE("flag heal frame: the host sends every 15 s once settled 3 s, a guest compares only while settled") {
  const FlagWatcher host = watcher(FlagRole::host);
  const FlagWatcher guest = watcher();
  Store h = game();
  Store g = game();
  std::vector<std::string> lines;
  FlagHeal sender;
  CHECK_FALSE(sender.frame(host, h, true, true, 1'000'000, lines).digest);
  CHECK_FALSE(sender.frame(host, h, true, true, 3'900'000, lines).digest);
  const auto first = sender.frame(host, h, true, true, 4'000'000, lines).digest;
  REQUIRE(first);
  CHECK(*first == fold_digest(host, h).digest);
  REQUIRE(lines.size() == 1);  // "sending the flag digest every 15 s"
  CHECK_FALSE(sender.frame(host, h, true, true, 18'000'000, lines).digest);
  CHECK(sender.frame(host, h, true, true, 19'000'000, lines).digest);
  CHECK_FALSE(sender.frame(host, h, true, false, 40'000'000, lines).digest);  // a load window
  CHECK_FALSE(sender.frame(host, h, true, true, 41'000'000, lines).digest);   // settled again: 3 s first
  CHECK(sender.frame(host, h, true, true, 44'000'000, lines).digest);
  CHECK(lines.size() == 1);

  FlagHeal off(flag_heal_mode("0"));
  CHECK(off.mode() == FlagHealMode::off);
  CHECK_FALSE(off.frame(host, h, true, true, 100'000'000, lines).digest);
  CHECK(flag_heal_mode(nullptr) == FlagHealMode::heal);
  CHECK(flag_heal_mode("1") == FlagHealMode::heal);
  CHECK(flag_heal_mode("probe") == FlagHealMode::probe);

  // The guest: lacks the gate. A digest that came before 3 s settled is dropped; marks clear outside settled.
  g.set(kGate, 0);
  FlagHeal cmp;
  lines.clear();
  const proto::FlagDigest d = fold_digest(host, h).digest;
  cmp.frame(guest, g, false, true, 1'000'000, lines);
  cmp.receive(d);
  cmp.frame(guest, g, false, true, 2'000'000, lines);  // dropped: not settled 3 s yet
  cmp.receive(d);
  cmp.frame(guest, g, false, true, 5'000'000, lines);  // first: marked
  cmp.receive(d);
  cmp.frame(guest, g, false, false, 6'000'000, lines);  // a load: marks cleared, the digest dropped
  cmp.frame(guest, g, false, true, 7'000'000, lines);
  cmp.receive(d);
  cmp.frame(guest, g, false, true, 10'000'000, lines);  // first again
  CHECK(lines.empty());
  cmp.frame(guest, g, false, true, 11'000'000, lines);  // nothing new came: nothing compared
  CHECK(lines.empty());
  cmp.receive(d);
  cmp.frame(guest, g, false, true, 25'000'000, lines);  // second in a row: logged
  REQUIRE(lines.size() == 1);
  CHECK(lines[0].find("1 bucket differ") != std::string::npos);
  CHECK(lines[0].find("(probe: not asked)") != std::string::npos);
  cmp.reset();  // a host change
  lines.clear();
  cmp.receive(d);
  cmp.frame(guest, g, false, true, 30'000'000, lines);  // settled again from 30 s: too soon
  cmp.receive(d);
  cmp.frame(guest, g, false, true, 33'000'000, lines);
  CHECK(lines.empty());
}

// ---- Phase 2: ask, answer, guest ahead, tries (design-flag-heal-0142 "Phase 2").

namespace {

// The FLAG_SETs a watcher's frame sends (a heal never sends one upward).
std::vector<proto::FlagEntry> sets(const std::vector<Outgoing>& out) {
  std::vector<proto::FlagEntry> flags;
  for (const Outgoing& o : out) {
    proto::Message m;
    REQUIRE(proto::decode(o.bytes, m) == proto::Error::none);
    if (const auto* set = std::get_if<proto::FlagSet>(&m)) flags.insert(flags.end(), set->flags.begin(), set->flags.end());
  }
  return flags;
}

bool has(const std::vector<std::string>& lines, const std::string& text) {
  for (const std::string& l : lines) {
    if (l.find(text) != std::string::npos) return true;
  }
  return false;
}

// Host and guest, both with a FlagHeal in heal mode, settled from t = 1 s; digests every 15 s from t = 4 s.
struct HealPair {
  FlagWatcher host = watcher(FlagRole::host);
  FlagWatcher guest = watcher();
  Store h = game();
  Store g = game();
  FlagHeal hh{FlagHealMode::heal};
  FlagHeal gh{FlagHealMode::heal};
  std::vector<std::string> lines;
  std::vector<proto::FlagEntry> sent_up;  // the guest's FLAG_SETs
  std::uint64_t now = 1'000'000;

  void start() {
    host.frame(h);
    guest.frame(g);  // the baseline
    hh.frame(host, h, true, true, now, lines);
    gh.frame(guest, g, false, true, now, lines);
  }
  // One digest round: the host's digest to the guest; the guest's ask (if any) answered and applied.
  std::optional<proto::FlagDigestAsk> round(bool deliver_answer = true) {
    now += 15'000'000;
    const FlagHealStep hs = hh.frame(host, h, true, true, now, lines);
    REQUIRE(hs.digest);
    gh.receive(*hs.digest);
    const FlagHealStep gs = gh.frame(guest, g, false, true, now, lines);
    for (const auto& f : sets(guest.frame(g))) sent_up.push_back(f);
    if (!gs.ask) return std::nullopt;
    hh.asked(*gs.ask);
    const FlagHealStep answer = hh.frame(host, h, true, true, now + 100'000, lines);
    CHECK_FALSE(answer.digest);  // not due: only the answer
    if (deliver_answer && !answer.answer.empty()) {
      gh.note_state(answer.answer);
      CHECK(guest.receive(proto::Message{proto::FlagState{1, answer.answer}}));
      for (const auto& f : sets(guest.frame(g))) sent_up.push_back(f);
    }
    return gs.ask;
  }
};

}  // namespace

TEST_CASE("flag heal: a guest lacking a pickup asks after two digests and is healed by the host's plain FLAG_STATE") {
  HealPair p;
  p.g.set(kSkull, 0);  // the host's FLAG_STATE for it was lost
  p.start();
  CHECK_FALSE(p.round());  // first digest: marked only
  const auto ask = p.round();
  REQUIRE(ask);
  CHECK(ask->buckets == std::vector<std::uint8_t>{digest_bucket(kSkull)});
  CHECK(has(p.lines, "1 bucket differed twice: asked (keys b" + std::to_string(digest_bucket(kSkull))));
  CHECK(has(p.lines, "try 1 of 3"));
  CHECK(has(p.lines, "answered an ask: 1 buckets, "));
  CHECK(p.g.values[kSkull].value == 1u);  // written through the watcher's FLAG_STATE path
  p.lines.clear();
  CHECK_FALSE(p.round());
  CHECK(has(p.lines, "coop: flags: heal: healed: key64:0x2fa4c1d09b7e6a35=1 taken from the host"));
  CHECK(has(p.lines, "digests equal"));
  CHECK(p.sent_up.empty());
}

TEST_CASE("flag heal: an answer whose write waits (the game busy) is not asked again, and is healed once written") {
  HealPair p;
  p.g.set(kSkull, 0);
  p.g.busy_keys = {kSkull};
  p.start();
  p.round();
  REQUIRE(p.round());  // asked; the answer came, its write waits
  CHECK(p.g.values[kSkull].value == 0u);
  p.lines.clear();
  CHECK_FALSE(p.round());  // the answer is in: not asked again, no line yet
  CHECK_FALSE(has(p.lines, "asked"));
  CHECK_FALSE(has(p.lines, "healed"));
  p.g.busy_keys.clear();
  for (const auto& f : sets(p.guest.frame(p.g))) p.sent_up.push_back(f);  // the waiting write goes in
  CHECK(p.g.values[kSkull].value == 1u);
  p.lines.clear();
  CHECK_FALSE(p.round());
  CHECK(has(p.lines, "healed: key64:0x2fa4c1d09b7e6a35=1 taken from the host"));
  CHECK(p.sent_up.empty());
}

TEST_CASE("flag heal: an item healed is named by its game name") {
  HealPair p;
  p.g.set(kNayru, 0);
  p.start();
  p.round();
  REQUIRE(p.round());
  CHECK(p.g.values[kNayru].value == 1u);
  p.round();
  CHECK(has(p.lines, "healed: IsGet.Item_NayruLove taken from the host"));
  CHECK(p.sent_up.empty());
}

TEST_CASE("flag heal: a guest ahead of the host is logged once, never sent, and its bucket stops differing") {
  HealPair p;
  p.h.set(kNayru, 0);  // the guest has an item the host lacks (its own FLAG_SET was lost)
  p.start();
  p.round();
  REQUIRE(p.round());  // asked: the host's answer has the bucket's other flags only (none here)
  p.lines.clear();
  CHECK_FALSE(p.round());
  CHECK(has(p.lines, "coop: flags: heal: guest ahead: 0x00b44241[0]=1 (host 0) (a finding: never sent)"));
  CHECK(has(p.lines, "digests equal"));
  CHECK(p.g.values[kNayru].value == 1u);  // kept: never lowered
  CHECK(p.h.values[kNayru].value == 0u);  // and never sent up
  CHECK(p.sent_up.empty());
  p.lines.clear();
  for (int i = 0; i < 3; ++i) CHECK_FALSE(p.round());
  CHECK_FALSE(has(p.lines, "guest ahead"));  // said once
  CHECK_FALSE(has(p.lines, "asked"));
  // The host takes it too: its FLAG_STATE ends the finding's fold, and the digests stay equal.
  p.h.set(kNayru, 1);
  p.gh.note_state({proto::FlagEntry{kNayru, proto::FlagKind::boolean, 1}});
  p.lines.clear();
  CHECK_FALSE(p.round());
  CHECK(has(p.lines, "digests equal"));
}

TEST_CASE("flag heal: a key under a ResetHold (MaxLife after a FLAG_RESET) holds its bucket: never asked, no FLAG_SET") {
  constexpr FlagKey kMaxLife{0xfbe01da1u, 0};  // PlayerStatus.MaxLife, max
  Store hraw, graw;
  hraw.set(kMaxLife, 12, proto::FlagKind::int32);
  graw.set(kMaxLife, 20, proto::FlagKind::int32);
  ItemFlagStore hs(hraw), gs(graw);
  FlagWatcher host(SharedFlags({kMaxLife}), FlagRole::host);
  FlagWatcher guest(SharedFlags({kMaxLife}), FlagRole::player);
  REQUIRE(guest.digest_class(kMaxLife) == FlagWatcher::DigestClass::monotone);
  host.frame(hs);
  guest.frame(gs);
  // The host's save load: 12. Our game had 20 and Link's Life writes it back: held, not progress.
  CHECK(guest.receive(proto::Message{proto::FlagReset{1, {proto::FlagEntry{kMaxLife, proto::FlagKind::int32, 12}}}}));
  std::vector<proto::FlagEntry> up = sets(guest.frame(gs));
  graw.set(kMaxLife, 20, proto::FlagKind::int32);
  for (const auto& f : sets(guest.frame(gs))) up.push_back(f);
  REQUIRE(guest.digest_held(kMaxLife));
  FlagHeal heal(FlagHealMode::heal);
  std::vector<std::string> lines;
  const proto::FlagDigest d = fold_digest(host, hs).digest;
  for (int i = 0; i < 5; ++i) {
    const auto r = heal.compare(d, fold_digest(guest, gs), 1 + 15'000'000ull * i, lines);
    CHECK(r.ask.empty());
    CHECK(r.twice == 0);
    CHECK((r.held & (std::uint64_t{1} << digest_bucket(kMaxLife))) != 0);
  }
  CHECK_FALSE(has(lines, "asked"));
  CHECK(up.empty());
}

TEST_CASE("flag heal: three asks a bucket, then one line naming its keys, then nothing") {
  HealPair p;
  p.g.set(kGate, 0);
  p.start();
  p.round();
  int asks = 0;
  for (int i = 0; i < 3; ++i) {
    if (p.round(false)) ++asks;  // the answer is lost every time
  }
  CHECK(asks == 3);
  CHECK(has(p.lines, "try 3 of 3"));
  CHECK_FALSE(has(p.lines, "given up"));
  CHECK_FALSE(p.round(false));
  CHECK(has(p.lines, "coop: flags: heal: given up after 3 asks: keys b" + std::to_string(digest_bucket(kGate))));
  p.lines.clear();
  CHECK_FALSE(p.round(false));
  CHECK_FALSE(has(p.lines, "given up"));
  // A new session (reset) may ask again.
  p.gh.reset();
  p.gh.frame(p.guest, p.g, false, true, p.now, p.lines);
  p.round(false);
  CHECK(p.round(false));
}

TEST_CASE("flag heal: at most one ask per 10 s (the server's limit per guest)") {
  const FlagWatcher host = watcher(FlagRole::host);
  const FlagWatcher guest = watcher();
  Store g = game();
  g.set(kGate, 0);
  g.set(kNayru, 0);
  FlagHeal heal(FlagHealMode::heal);
  std::vector<std::string> lines;
  const proto::FlagDigest d = fold(host, game()).digest;
  CHECK(heal.compare(d, fold_digest(guest, g), 1'000'000, lines).ask.empty());
  const auto first = heal.compare(d, fold_digest(guest, g), 2'000'000, lines).ask;
  CHECK(first.size() == (digest_bucket(kGate) == digest_bucket(kNayru) ? 1u : 2u));  // batched in one ask
  CHECK(heal.compare(d, fold_digest(guest, g), 3'000'000, lines).ask.empty());   // 1 s later: not yet
  CHECK(heal.compare(d, fold_digest(guest, g), 11'999'999, lines).ask.empty());
  CHECK(heal.compare(d, fold_digest(guest, g), 12'000'000, lines).ask == first);  // 10 s on
}

TEST_CASE("flag heal: the host answers the asked buckets' flags not 0, from its own list only, probe never asks") {
  const FlagWatcher host = watcher(FlagRole::host);
  Store h = game();
  FlagHeal heal(FlagHealMode::heal);
  std::vector<std::string> lines;
  heal.frame(host, h, true, true, 1'000'000, lines);
  const proto::FlagDigest d = fold_digest(host, h).digest;
  heal.asked(proto::FlagDigestAsk{2, d.list_id, {digest_bucket(kGauntlet)}});
  FlagHealStep s = heal.frame(host, h, true, true, 4'000'000, lines);
  CHECK(s.digest);
  REQUIRE_FALSE(s.answer.empty());
  bool gauntlet = false;
  for (const auto& e : s.answer) {
    CHECK(digest_bucket(e.key) == digest_bucket(kGauntlet));
    CHECK(e.value != 0u);
    gauntlet = gauntlet || (e.key == kGauntlet && e.value == 2u);
  }
  CHECK(gauntlet);
  heal.asked(proto::FlagDigestAsk{2, d.list_id ^ 1u, {digest_bucket(kGauntlet)}});
  s = heal.frame(host, h, true, true, 5'000'000, lines);
  CHECK(s.answer.empty());
  CHECK(has(lines, "an ask for another flag list"));
  // Probe: asks are ignored by a host and never made by a guest.
  FlagHeal probe(FlagHealMode::probe);
  probe.asked(proto::FlagDigestAsk{2, d.list_id, {digest_bucket(kGauntlet)}});
  probe.frame(host, h, true, true, 1'000'000, lines);
  CHECK(probe.frame(host, h, true, true, 4'000'000, lines).answer.empty());
  Store g = game();
  g.set(kGate, 0);
  for (int i = 0; i < 3; ++i) CHECK(probe.compare(d, fold_digest(watcher(), g), 1 + 15'000'000ull * i, lines).ask.empty());
}

TEST_CASE("flag heal: LICHII_COOP_TEST_DROP_FLAG names item flags by their game name") {
  CHECK(test_drop_keys(nullptr).empty());
  CHECK(test_drop_keys("").empty());
  const auto keys = test_drop_keys("item_nayrulove");
  CHECK(std::find(keys.begin(), keys.end(), kNayru) != keys.end());
}

TEST_CASE("flag heal: a guest ahead in a max-rule item keeps it through the item store, and the heal sends nothing") {
  Store hraw, graw;
  hraw.set(kGauntlet, 2, proto::FlagKind::int32);
  graw.set(kGauntlet, 3, proto::FlagKind::int32);  // the guest's upgrade, its FLAG_SET lost
  ItemFlagStore hs(hraw), gs(graw);
  FlagWatcher host(SharedFlags({kGauntlet}), FlagRole::host);
  FlagWatcher guest(SharedFlags({kGauntlet}), FlagRole::player);
  host.frame(hs);
  guest.frame(gs);
  FlagHeal hh(FlagHealMode::heal), gh(FlagHealMode::heal);
  std::vector<std::string> lines;
  std::vector<proto::FlagEntry> up;
  std::uint64_t now = 1'000'000;
  hh.frame(host, hs, true, true, now, lines);
  gh.frame(guest, gs, false, true, now, lines);
  int asks = 0;
  for (int i = 0; i < 4; ++i) {
    now += 15'000'000;
    const FlagHealStep d = hh.frame(host, hs, true, true, now, lines);
    REQUIRE(d.digest);
    gh.receive(*d.digest);
    const FlagHealStep s = gh.frame(guest, gs, false, true, now, lines);
    for (const auto& f : sets(guest.frame(gs))) up.push_back(f);
    if (!s.ask) continue;
    ++asks;
    hh.asked(*s.ask);
    const FlagHealStep a = hh.frame(host, hs, true, true, now + 100'000, lines);
    REQUIRE(a.answer == std::vector{proto::FlagEntry{kGauntlet, proto::FlagKind::int32, 2}});
    gh.note_state(a.answer);
    CHECK(guest.receive(proto::Message{proto::FlagState{1, a.answer}}));
    for (int f = 0; f < 3; ++f) {
      for (const auto& e : sets(guest.frame(gs))) up.push_back(e);
    }
  }
  CHECK(asks == 1);
  CHECK(graw.values[kGauntlet].value == 3u);  // the max rule kept ours
  CHECK(has(lines, "guest ahead: 0x0012b8c0[0]=3 (host 2)"));
  CHECK(has(lines, "digests equal"));
  // The heal itself has nothing to send up (FlagHealStep has no FLAG_SET). The watcher's own max rule re-offers a
  // higher max int whenever a lower FLAG_STATE of the host comes (as for any host FLAG_STATE today): that is the
  // only way up, and its holds decide (a held key's bucket is never asked: the ResetHold case above).
  CHECK(up == std::vector{proto::FlagEntry{kGauntlet, proto::FlagKind::int32, 3}});
}
