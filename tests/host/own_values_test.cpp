// Row 249: a guest's own values (rupees, ammo, bottles, life, magic: ItemRule::per_player) outlive every join,
// return to the title, Resync and host change; the host's own saves and solo saves are never touched.
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop/host/flags.hpp"
#include "coop/host/save_transfer.hpp"
#include "../test_temp.h"

namespace save = coop::host::save;
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint32_t kRupee = 0xa77921d7;    // PlayerStatus.CurrentRupee (int32, per player)
constexpr std::uint32_t kBomb = 0xdb1bcd4f;     // PouchData.Item_Bomb.StockNum (int32, per player)
constexpr std::uint32_t kLife = 0x31ab5580;     // PlayerStatus.Life (int32, per player)
constexpr std::uint32_t kBottleA = 0x7d48df76;  // ...BottleA.BottleItem (uint32, per player)
constexpr std::uint32_t kWallet = 0x1d74617e;   // PouchData.Item_Wallet_Small.StockNum (shared, max)
constexpr std::uint32_t kMP = 0x76b18200;       // PlayerStatus.MP (int32, per player)
constexpr std::uint32_t kCapRupee = 0xe0010a50; // 0xf80f8077.Rupee: the wallet's capacity
constexpr std::uint32_t kCapBomb = 0xe753508b;  // 0xf80f8077.Bomb: the bomb bag's
const std::uint32_t kMaxLife = coop::host::flag_hash("PlayerStatus.MaxLife");
const std::uint32_t kMPMax = coop::host::flag_hash("PlayerStatus.MPMax");
const std::uint32_t kBottleAValid = coop::host::flag_hash("PlayerStatus.AssignableItem.BottleInfo.BottleA.IsValid");
const std::uint32_t kPick = coop::host::flag_hash("CharacterMenu_SelectedCharacter");
constexpr std::uint32_t kOption = 0x5eed0b01;   // (a Bool of Character Select's in these saves)

// Join with items: the other ammo, their capacities (0xf80f8077 members, save_transfer.cpp own_limits), bottle B,
// Bombchus and Magic Beans (all per player). Written only when set, so the saves above stay as they were.
const std::uint32_t kArrow = coop::host::flag_hash("PouchData.Item_Arrow_Normal.StockNum");
const std::uint32_t kSeed = coop::host::flag_hash("PouchData.Item_DekuSeed.StockNum");
const std::uint32_t kStick = coop::host::flag_hash("PouchData.Item_DekuStick.StockNum");
const std::uint32_t kNut = coop::host::flag_hash("PouchData.Item_DekuNut.StockNum");
constexpr std::uint32_t kBombchu = 0xdf7c517a;  // PouchData.Item_Bombchu.StockNum (game_items.cpp)
constexpr std::uint32_t kBean = 0xb003124d;     // PouchData.Item_MagicBean.StockNum (game_items.cpp)
constexpr std::uint32_t kCapArrow = 0x418db791, kCapSeed = 0xae8cc742, kCapStick = 0x457616b0, kCapNut = 0x735b00f7;
constexpr std::uint32_t kBottleB = 0x1edd164a;  // ...BottleB.BottleItem (game_items.hpp kBottles)
const std::uint32_t kBottleBValid = coop::host::flag_hash("PlayerStatus.AssignableItem.BottleInfo.BottleB.IsValid");

struct SaveValues {
  std::int32_t rupee = 0, bomb = 0, life = 12, max_life = 12, wallet = 1, mp = 0, mp_max = 240, rupee_cap = 999,
               bomb_cap = 40;
  std::uint32_t bottle = 0, bottle_valid = 1;
  std::optional<std::int32_t> arrow_cap{}, seed_cap{}, stick_cap{}, nut_cap{};  // each with its count (0) when set
  std::int32_t arrow = 0, seed = 0, stick = 0, nut = 0;
  std::optional<std::uint32_t> bottle_b{};  // bottle B's BottleItem, with its IsValid (bottle_b_valid)
  std::uint32_t bottle_b_valid = 0;
  bool chu_bean = false;  // Bombchu and Magic Bean counts (5 each)
  std::int32_t pick = 0;   // Character Select's CharacterMenu_SelectedCharacter (Int; row 519 3.5's extras)
  std::uint32_t option = 0;   // a Bool Character Select adds (kOption)
};

// A saved game in tools/autotest/save_flags.py's layout: Bool (type 0), Int (type 2), UInt (type 20), padding.
Bytes FakeSave(const SaveValues& v) {
  Bytes d(0x20, 0);
  // The header (the first 0x20 bytes) is written in place; the table after it only grows by appended bytes. (A put that
  // resized the buffer made gcc 15 -O2 see writes past the first 0x20 bytes: -Werror=stringop-overflow/array-bounds.)
  const auto put = [&](std::size_t at, std::uint32_t x) {
    for (std::size_t i = 0; i < 4; ++i) d.at(at + i) = static_cast<std::uint8_t>(x >> (8 * i));
  };
  const auto add = [&](std::uint32_t x) {
    for (std::size_t i = 0; i < 4; ++i) d.push_back(static_cast<std::uint8_t>(x >> (8 * i)));
  };
  put(0, 0x01020304);
  const auto rec = [&](std::uint32_t a, std::uint32_t b) { add(a), add(b); };
  for (std::uint32_t type = 0; type < 0x20; ++type) {
    rec(0, type);
    if (type == 0) {
      rec(kRupee, 1);  // a Bool with a per-player value's hash: never taken for it
      rec(kBottleAValid, v.bottle_valid);
      rec(kOption, v.option);
      if (v.bottle_b) rec(kBottleBValid, v.bottle_b_valid);
    }
    if (type == 2) {
      rec(kRupee, static_cast<std::uint32_t>(v.rupee));
      rec(kBomb, static_cast<std::uint32_t>(v.bomb));
      rec(kLife, static_cast<std::uint32_t>(v.life));
      rec(kMaxLife, static_cast<std::uint32_t>(v.max_life));
      rec(kWallet, static_cast<std::uint32_t>(v.wallet));
      rec(kMP, static_cast<std::uint32_t>(v.mp));
      rec(kMPMax, static_cast<std::uint32_t>(v.mp_max));
      rec(kCapRupee, static_cast<std::uint32_t>(v.rupee_cap));
      rec(kCapBomb, static_cast<std::uint32_t>(v.bomb_cap));
      rec(kPick, static_cast<std::uint32_t>(v.pick));
      const auto ammo = [&](std::uint32_t cap_hash, const std::optional<std::int32_t>& cap, std::uint32_t count_hash,
                            std::int32_t count) {
        if (!cap) return;
        rec(cap_hash, static_cast<std::uint32_t>(*cap));
        rec(count_hash, static_cast<std::uint32_t>(count));
      };
      ammo(kCapArrow, v.arrow_cap, kArrow, v.arrow);
      ammo(kCapSeed, v.seed_cap, kSeed, v.seed);
      ammo(kCapStick, v.stick_cap, kStick, v.stick);
      ammo(kCapNut, v.nut_cap, kNut, v.nut);
      if (v.chu_bean) rec(kBombchu, 5), rec(kBean, 5);
    }
    if (type == 20) {
      rec(kBottleA, v.bottle);
      if (v.bottle_b) rec(kBottleB, *v.bottle_b);
    }
  }
  rec(0, 0x20);
  rec(0x12345678, 0);
  put(8, static_cast<std::uint32_t>(d.size()));  // where the table ends
  d.resize(d.size() + 64, 0xab);  // a pool after the table
  return d;
}

std::uint32_t At(const Bytes& d, std::uint32_t hash, std::optional<std::uint32_t> type = std::nullopt) {
  const auto at = save::save_value_at(d, hash, type);
  REQUIRE(at);
  std::uint32_t v = 0;
  for (int i = 3; i >= 0; --i) v = v << 8 | d[at->offset + static_cast<std::size_t>(i)];
  return v;
}

save::SaveSlot Slot(const SaveValues& v) { return {{{"progress.sav", FakeSave(v)}, {"caption.sav", Bytes(40, 7)}}}; }

struct TempDir {
  fs::path path;
  explicit TempDir(const char* name) : path(ModTestDir(name)) {  // (own per process: parallel runs)
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

Bytes ReadFile(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The guest's game saving into a slot of the folder it plays from (its own autosave), the newest by a second.
void GameSaves(const fs::path& dir, const char* slot, const SaveValues& v, int seconds_later) {
  fs::create_directories(dir / slot);
  const fs::path p = dir / slot / "progress.sav";
  {
    const Bytes b = FakeSave(v);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
  }
  fs::last_write_time(p, fs::file_time_type::clock::now() + std::chrono::seconds(seconds_later));
}

std::uint32_t RupeesIn(const fs::path& slot_dir) { return At(ReadFile(slot_dir / "progress.sav"), kRupee, 2); }

}  // namespace

TEST_CASE("own values: inline values are found by hash and type, a damaged table is refused") {
  const Bytes d = FakeSave({.rupee = 321, .bottle = 9});
  CHECK(At(d, kRupee) == 321);           // the Int, not the Bool with the same hash before it
  CHECK(At(d, kRupee, 2) == 321);
  CHECK(At(d, kBottleA) == 9);
  CHECK(save::save_value_at(d, kBottleA)->type == save::kSaveTypeUInt);
  CHECK_FALSE(save::save_value_at(d, kBottleA, save::kSaveTypeInt));
  CHECK_FALSE(save::save_value_at(d, 0x99999999));
  CHECK_FALSE(save::save_value_at(d, 0));
  Bytes bad = d;
  bad[0] = 0;
  CHECK_FALSE(save::save_value_at(bad, kRupee));
  CHECK_FALSE(save::save_value_at(Bytes(10, 0), kRupee));
  Bytes order = d;
  order[0x24] = 5;  // the first type is not 0
  CHECK_FALSE(save::save_value_at(order, kRupee));
}

TEST_CASE("own values: only the per-player values are read and written, in place") {
  const Bytes guest = FakeSave({.rupee = 250, .bomb = 17, .life = 10, .max_life = 16, .wallet = 1, .bottle = 4});
  const auto own = save::read_own_values(guest);
  REQUIRE(own.size() == 5);  // life, MP, bottle A, rupees, bombs; never the wallet (shared, max), MaxLife or a capacity
  Bytes host = FakeSave({.rupee = 5, .bomb = 0, .life = 16, .max_life = 16, .wallet = 2, .bottle = 0});
  const Bytes host_before = host;
  CHECK(save::put_own_values(host, own) == 5);
  CHECK(host.size() == host_before.size());
  CHECK(At(host, kRupee, 2) == 250);
  CHECK(At(host, kBomb) == 17);
  CHECK(At(host, kLife) == 10);
  CHECK(At(host, kBottleA) == 4);
  CHECK(At(host, kWallet) == 2);  // the shared wallet stays the host's
  CHECK(At(host, kMaxLife) == 16);
  // a value that is not a per-player one is never written, whatever a kept file says
  const std::vector<save::OwnValue> sneaky{{kWallet, 0}, {kMaxLife, 1}};
  CHECK(save::put_own_values(host, sneaky) == 0);
  CHECK(At(host, kWallet) == 2);
}

TEST_CASE("own values: life is kept only when alive, at most the host's save's hearts") {
  Bytes host = FakeSave({.life = 12, .max_life = 12});
  const std::vector<save::OwnValue> dead{{kLife, 0}};
  CHECK(save::put_own_values(host, dead) == 0);
  CHECK(At(host, kLife) == 12);
  const std::vector<save::OwnValue> more{{kLife, 20}};
  CHECK(save::put_own_values(host, more) == 1);
  CHECK(At(host, kLife) == 12);  // (the host's save's hearts)
  const std::vector<save::OwnValue> some{{kLife, 7}};
  CHECK(save::put_own_values(host, some) == 1);
  CHECK(At(host, kLife) == 7);
}

TEST_CASE("own values: never more than the host's save holds room for, a bottle only where it has one") {
  // The guest's 500 rupees, 30 bombs and 480 magic into a save with a 200 wallet, a 20 bomb bag and one meter.
  const std::vector<save::OwnValue> own{{kRupee, 500}, {kBomb, 30}, {kMP, 480}, {kBottleA, 4}};
  Bytes host = FakeSave({.rupee = 5, .bomb = 2, .mp = 100, .mp_max = 240, .rupee_cap = 200, .bomb_cap = 20});
  CHECK(save::put_own_values(host, own) == 4);
  CHECK(At(host, kRupee, 2) == 200);
  CHECK(At(host, kBomb) == 20);
  CHECK(At(host, kMP) == 240);
  CHECK(At(host, kBottleA) == 4);
  // No bomb bag in that save: no bombs. A negative count: 0. Within the room: as it was.
  Bytes no_bag = FakeSave({.bomb = 0, .bomb_cap = 0});
  const std::vector<save::OwnValue> some{{kBomb, 12}, {kRupee, static_cast<std::uint32_t>(-3)}, {kMP, 120}};
  CHECK(save::put_own_values(no_bag, some) == 3);
  CHECK(At(no_bag, kBomb) == 0);
  CHECK(At(no_bag, kRupee, 2) == 0);
  CHECK(At(no_bag, kMP) == 120);
  // A bottle that save does not have keeps its own (empty) content.
  Bytes no_bottle = FakeSave({.bottle = 0, .bottle_valid = 0});
  const std::vector<save::OwnValue> fairy{{kBottleA, 6}};
  CHECK(save::put_own_values(no_bottle, fairy) == 0);
  CHECK(At(no_bottle, kBottleA) == 0);
  CHECK(At(no_bottle, kBottleAValid, save::kSaveTypeBool) == 0);
}

TEST_CASE("own values: the kept file reads back, anything else is refused") {
  const std::vector<save::OwnValue> own{{kRupee, 250}, {kBottleA, 0xffffffffu}};
  const std::string text = save::own_values_text(own);
  CHECK(text == "coop-own-values 1\n0xa77921d7 250\n0x7d48df76 4294967295\n");
  CHECK(save::parse_own_values(text) == own);
  std::string crlf = "coop-own-values 1\r\n0xa77921d7 250\r\n";
  CHECK(save::parse_own_values(crlf) == std::vector<save::OwnValue>{{kRupee, 250}});
  CHECK(save::parse_own_values("coop-own-values 1\n") == std::vector<save::OwnValue>{});
  CHECK_FALSE(save::parse_own_values(""));
  CHECK_FALSE(save::parse_own_values("coop-own-values 3\n0xa77921d7 1\n"));   // (head 2: row 519, read below)
  CHECK_FALSE(save::parse_own_values("coop-own-values 1\na77921d7 1\n"));
  CHECK_FALSE(save::parse_own_values("coop-own-values 1\n0xa77921d7\n"));
  CHECK_FALSE(save::parse_own_values("coop-own-values 1\n0xa77921d7 1x\n"));
  CHECK_FALSE(save::parse_own_values("coop-own-values 1\n0x 1\n"));
}

TEST_CASE("own values: slots that are not saves this build can read leave what was kept alone") {
  TempDir base("coop-own-values-noise-test");
  const fs::path own = base.path / "5a3c", coop = base.path / "5a3c-coop";
  fs::create_directories(own);
  GameSaves(coop, "slot_00", {.rupee = 42}, 0);
  CHECK(save::keep_own_values(coop));
  {
    std::ofstream out(coop / "slot_00" / "progress.sav", std::ios::binary | std::ios::trunc);
    out << "not a save";
  }
  fs::last_write_time(coop / "slot_00" / "progress.sav", fs::file_time_type::clock::now() + std::chrono::seconds(9));
  CHECK_FALSE(save::keep_own_values(coop));
  const auto kept = save::kept_own_values(coop);
  REQUIRE(kept);
  CHECK(*kept == std::vector<save::OwnValue>{{kLife, 12}, {kMP, 0}, {kBottleA, 0}, {kRupee, 42}, {kBomb, 0}});  // (item_flags order)
}

TEST_CASE("own values: first_join_values: the host's values, full life and magic, nothing the save lacks") {
  Bytes host = FakeSave({.rupee = 500, .bomb = 20, .life = 4, .max_life = 12, .mp_max = 0, .bottle = 6,
                         .bottle_valid = 0});
  const Bytes before = host;
  const auto start = save::first_join_values(host);
  CHECK(start.size() == 5);  // life, MP, bottle A, rupees, bombs: the per-player values this save has
  CHECK(save::put_own_values(host, start) == 4);  // bottle A is not valid: its content left alone
  CHECK(At(host, kBottleA) == 6);
  CHECK(At(host, kRupee, 2) == 500);
  CHECK(At(host, kBomb) == 20);
  CHECK(At(host, kLife) == 12);
  CHECK(At(host, kMP) == 0);  // no magic meter: none
  CHECK(save::put_own_values(host, save::first_join_values(before)) == 4);
  CHECK(save::first_join_values(Bytes(10, 0)).empty());
}

// --- design-join-host-items-0143 phase 1: a first join has the host's values, a rejoin what he left with ---

namespace {
// An adult host's save (quiver 50, bomb bag 40, bottle A not owned, bottle B owned and holding a fairy) and a
// randomizer start (every bag, Bombchus, beans).
const SaveValues kAdult{.rupee = 300, .bomb = 3, .life = 40, .max_life = 60, .mp_max = 480, .rupee_cap = 500, .bomb_cap = 40,
                    .bottle = 6, .bottle_valid = 0, .arrow_cap = 50, .seed_cap = 40, .stick_cap = 20, .nut_cap = 30,
                    .arrow = 12, .seed = 9, .stick = 4, .nut = 7, .bottle_b = 0x1234u, .bottle_b_valid = 1};
const SaveValues kRando{.rupee = 99, .bomb = 20, .bomb_cap = 20, .bottle = 0xbe69de49u, .bottle_valid = 1, .arrow_cap = 30,
                    .seed_cap = 50, .stick_cap = 30, .nut_cap = 40, .arrow = 30, .bottle_b = 0xbe69de49u,
                    .bottle_b_valid = 1, .chu_bean = true};
constexpr const char* kGameA = "0123456789abcdef";
constexpr const char* kGameB = "fedcba9876543210";

// A player's folders: own (solo) save, co-op folder, records folder (gold-race/own-values).
struct Player {
  TempDir base;
  fs::path own, coop, records;
  explicit Player(const char* name)
      : base(name), own(base.path / "5a3c"), coop(base.path / "5a3c-coop"),
        records(base.path / "gold-race" / "own-values") {}
  save::OwnSource Game(const char* id) const { return {records, id}; }
};

// What a live game holding `v` would record.
save::OwnRecord RecordOf(const SaveValues& v) {
  const auto r = save::record_of(save::save_reader(FakeSave(v)));
  REQUIRE(r);
  return *r;
}

Bytes Written(const Player& p) { return ReadFile(p.coop / "slot_00" / "progress.sav"); }
}  // namespace

TEST_CASE("join host items: a first join keeps the host's save byte for byte, but full life and magic") {
  Player p("coop-own-record-first-join-test");
  GameSaves(p.own, "slot_00", {.rupee = 99}, -100);  // the guest's solo save: never read for these, never written
  const Bytes solo_before = ReadFile(p.own / "slot_00" / "progress.sav");
  for (const SaveValues& host : {kAdult, kRando}) {
    save::OwnApplied applied;
    REQUIRE(save::write_coop_save(p.coop, Slot(host), p.own, p.Game(kGameA), &applied) == save::WriteResult::written);
    CHECK(applied.kept == -1);
    CHECK(applied.values > 0);
    CHECK_FALSE(applied.adopted);
    SaveValues full = host;
    full.life = host.max_life;
    full.mp = host.mp_max;
    CHECK(Written(p) == FakeSave(full));  // rupees, every ammo (Bombchus, beans), bottle contents: the host's
  }
  CHECK(ReadFile(p.own / "slot_00" / "progress.sav") == solo_before);
  CHECK_FALSE(fs::exists(p.records));  // (nothing recorded here: the live game writes the record, P2)
}

TEST_CASE("join host items: a rejoin has the record's values, never the host's, clamped to the save's bags") {
  Player p("coop-own-record-rejoin-test");
  const SaveValues mine{.rupee = 37, .bomb = 30, .life = 9, .max_life = 60, .mp = 100, .mp_max = 480, .rupee_cap = 500,
                        .bomb_cap = 40, .bottle = 0, .bottle_valid = 0, .arrow_cap = 50, .seed_cap = 40, .stick_cap = 20,
                        .nut_cap = 30, .arrow = 2, .bottle_b = 0x77u, .bottle_b_valid = 1};
  REQUIRE(save::save_own_record(p.records, kGameA, RecordOf(mine)));
  save::OwnApplied applied;
  SaveValues host = kAdult;
  host.bomb_cap = 20;  // (a smaller bag than the record's: an older autosave of this playthrough)
  REQUIRE(save::write_coop_save(p.coop, Slot(host), p.own, p.Game(kGameA), &applied) == save::WriteResult::written);
  CHECK(applied.kept > 0);
  CHECK(applied.filled == 0);
  const Bytes w = Written(p);
  CHECK(At(w, kRupee, 2) == 37);
  CHECK(At(w, kBomb) == 20);  // clamped to the save's bomb bag
  CHECK(At(w, kArrow) == 2);
  CHECK(At(w, kLife) == 9);
  CHECK(At(w, kMP) == 100);
  CHECK(At(w, kBottleB) == 0x77u);
  CHECK(At(w, kBottleA) == 6);  // (bottle A not owned in the host's save: its content left as it is)
  CHECK(At(w, kSeed) == 0);  // the record's, not the host's 9
}

TEST_CASE("join host items: what grew while he was away: the game's own fill for bags and magic only") {
  const SaveValues away{.rupee = 50, .life = 9, .max_life = 12, .mp = 10, .mp_max = 240, .rupee_cap = 200,
                        .bottle = 0, .bottle_valid = 0, .arrow_cap = 30, .arrow = 12};
  const SaveValues now{.rupee = 0, .life = 12, .max_life = 16, .mp = 0, .mp_max = 480, .rupee_cap = 500,
                       .bottle = 6, .bottle_valid = 1, .arrow_cap = 40, .arrow = 3};
  const Bytes host = FakeSave(now);
  int filled = -1;
  const auto values = save::rejoin_values(host, RecordOf(away), &filled);
  CHECK(filled == 2);  // arrows and magic
  Bytes w = host;
  save::put_own_values(w, values);
  CHECK(At(w, kArrow) == 40);   // a bigger quiver: full, as the game fills it
  CHECK(At(w, kRupee, 2) == 50);  // a bigger wallet: "No fill"
  CHECK(At(w, kMP) == 480);     // a bigger meter: full
  CHECK(At(w, kLife) == 9);     // a new heart: life kept
  CHECK(At(w, kBottleA) == coop::host::flag_hash("Empty"));  // a bottle he did not own: empty, not the host's fairy

  // An adopted old file has no cap lines: kept as they were, no growth rule.
  save::OwnRecord old = RecordOf(away);
  old.caps.clear();
  CHECK(save::rejoin_values(host, old, &filled) == old.values);
  CHECK(filled == 0);
}

TEST_CASE("join host items: one record per game id, a second host save is a first join") {
  Player p("coop-own-record-two-games-test");
  REQUIRE(save::save_own_record(p.records, kGameA, RecordOf({.rupee = 37, .life = 5})));
  save::OwnApplied applied;
  REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameA), &applied) == save::WriteResult::written);
  CHECK(applied.kept > 0);
  CHECK(At(Written(p), kRupee, 2) == 37);
  REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameB), &applied) == save::WriteResult::written);
  CHECK(applied.kept == -1);
  CHECK(At(Written(p), kRupee, 2) == 300);
  // Back to the first game: its record again.
  REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameA), &applied) == save::WriteResult::written);
  CHECK(At(Written(p), kRupee, 2) == 37);
}

TEST_CASE("join host items: record names: 16 lower hex or host-unknown, anything else refused") {
  const fs::path dir = "recs";
  CHECK(save::own_record_path(dir, kGameA) == dir / "0123456789abcdef.txt");
  CHECK(save::own_record_path(dir, "") == dir / "host-unknown.txt");
  for (const char* bad : {"../../evil000000", "0123456789ABCDEF", "0123456789abcde", "0123456789abcdef0",
                          "0123456789abcdeg", "01234567/9abcdef"}) {
    CHECK_FALSE(save::valid_game_id(bad));
    CHECK_FALSE(save::own_record_path(dir, bad));
  }
  CHECK_FALSE(save::own_record_path(fs::path{}, kGameA));

  Player p("coop-own-record-names-test");
  CHECK_FALSE(save::save_own_record(p.records, "../x", RecordOf({.rupee = 1})));
  REQUIRE(save::save_own_record(p.records, "", RecordOf({.rupee = 21})));  // an older host: the one shared record
  CHECK(fs::exists(p.records / "host-unknown.txt"));
  save::OwnApplied applied;
  REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(""), &applied) == save::WriteResult::written);
  CHECK(At(Written(p), kRupee, 2) == 21);
  int files = 0;
  for (const auto& e : fs::directory_iterator(p.records)) files += e.path().extension() == ".tmp" ? 100 : 1;
  CHECK(files == 1);  // (no temp file left behind)
}

TEST_CASE("join host items: an older version's kept values are adopted once, the old file renamed, never lost") {
  Player p("coop-own-record-adopt-test");
  // 0.14.2 left a co-op slot and its kept file behind.
  GameSaves(p.coop, "slot_00", {.rupee = 37, .bomb = 5, .life = 9, .max_life = 20}, 5);
  REQUIRE(save::keep_own_values(p.coop));
  save::OwnApplied applied;
  REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameA), &applied) == save::WriteResult::written);
  CHECK(applied.adopted);
  CHECK(applied.kept > 0);
  CHECK(At(Written(p), kRupee, 2) == 37);
  CHECK(At(Written(p), kBomb) == 5);
  CHECK_FALSE(fs::exists(p.coop / std::string(save::kOwnValuesFile)));
  CHECK(fs::file_size(p.coop / std::string(save::kOwnValuesAdopted)) > 0);
  const auto rec = save::load_own_record(p.records, kGameA);
  REQUIRE(rec);
  CHECK(rec->caps.empty());
  // A second host save: a first join (the slot now there is the first host's save, never taken as ours).
  REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameB), &applied) == save::WriteResult::written);
  CHECK_FALSE(applied.adopted);
  CHECK(applied.kept == -1);
  CHECK(At(Written(p), kRupee, 2) == 300);
}

TEST_CASE("join host items: adoption is settled at the first write, also when there was nothing or a record") {
  {
    Player p("coop-own-record-adopt-none-test");
    save::OwnApplied applied;
    REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameA), &applied) == save::WriteResult::written);
    CHECK_FALSE(applied.adopted);
    CHECK(fs::exists(p.coop / std::string(save::kOwnValuesAdopted)));  // (empty marker)
    REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameB), &applied) == save::WriteResult::written);
    CHECK(applied.kept == -1);  // the slot game A's first join left is not adopted for game B
  }
  {
    Player p("coop-own-record-adopt-record-test");
    GameSaves(p.coop, "slot_00", {.rupee = 37}, 5);
    REQUIRE(save::save_own_record(p.records, kGameA, RecordOf({.rupee = 12})));
    save::OwnApplied applied;
    REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameA), &applied) == save::WriteResult::written);
    CHECK_FALSE(applied.adopted);
    CHECK(At(Written(p), kRupee, 2) == 12);  // the record wins
    REQUIRE(save::write_coop_save(p.coop, Slot(kAdult), p.own, p.Game(kGameB), &applied) == save::WriteResult::written);
    CHECK(applied.kept == -1);
  }
}

TEST_CASE("join host items: record text: heads 1, 2 and 3 parse, caps only in head 3") {
  const save::OwnRecord rec = RecordOf(kAdult);
  CHECK_FALSE(rec.caps.empty());
  const std::string text = save::own_record_text(rec);
  CHECK(text.starts_with("coop-own-values 3\n"));
  CHECK(text.find("\ncap 0x") != std::string::npos);
  const auto back = save::parse_own_record(text);
  REQUIRE(back);
  CHECK(back->values == rec.values);
  CHECK(back->caps == rec.caps);
  CHECK(back->trusted);
  const auto h1 = save::parse_own_record("coop-own-values 1\n0xa77921d7 5\n");
  REQUIRE(h1);
  CHECK_FALSE(h1->trusted);
  CHECK(h1->caps.empty());
  const auto h2 = save::parse_own_record("coop-own-values 2\r\n0xa77921d7 5\r\n");
  REQUIRE(h2);
  CHECK(h2->trusted);
  CHECK((h2->values == std::vector<save::OwnValue>{{kRupee, 5}}));
  CHECK_FALSE(save::parse_own_record("coop-own-values 2\ncap 0xe0010a50 99\n"));
  CHECK_FALSE(save::parse_own_record("coop-own-values 4\n"));
  CHECK_FALSE(save::parse_own_record("coop-own-values 3\ncap 0xzz 1\n"));
  CHECK_FALSE(save::parse_own_record(""));
}

TEST_CASE("join host items: record_of: nothing for a dead Link or one whose life cannot be read") {
  CHECK_FALSE(save::record_of(save::save_reader(FakeSave({.life = 0}))));
  CHECK_FALSE(save::record_of(save::save_reader(Bytes(10, 0))));
  CHECK_FALSE(save::record_of({}));
  const auto rec = save::record_of(save::save_reader(FakeSave({.rupee = 7, .life = 3})));
  REQUIRE(rec);
  CHECK(std::find(rec->values.begin(), rec->values.end(), save::OwnValue{kRupee, 7}) != rec->values.end());
  CHECK(std::find(rec->caps.begin(), rec->caps.end(), save::OwnValue{kBottleAValid, 1}) != rec->caps.end());
}

TEST_CASE("join host items: Solo and the host's own folder are refused as before") {
  Player p("coop-own-record-solo-test");
  GameSaves(p.own, "slot_00", {.rupee = 99}, -100);
  const Bytes before = ReadFile(p.own / "slot_00" / "progress.sav");
  CHECK(save::write_coop_save(p.own, Slot(kAdult), p.own, p.Game(kGameA)) == save::WriteResult::not_coop);
  CHECK(save::write_coop_save(p.own, Slot(kAdult), p.coop, p.Game(kGameA)) == save::WriteResult::not_coop);
  CHECK(ReadFile(p.own / "slot_00" / "progress.sav") == before);
  CHECK_FALSE(fs::exists(p.records));
}

namespace {
// The module's list, set for one test and taken away after it (process-wide).
struct Extras {
  Extras() { save::set_extra_own_values({kPick, kOption}); }
  ~Extras() { save::set_extra_own_values({}); }
};
std::uint32_t PickIn(const fs::path& slot_dir) { return At(ReadFile(slot_dir / "progress.sav"), kPick); }
std::string KeptText(const fs::path& coop) {
  const Bytes b = ReadFile(coop / std::string(save::kOwnValuesFile));
  return std::string(b.begin(), b.end());
}
}  // namespace

TEST_CASE("own values 519: the extras list leaves out items, 0 and repeats, and is empty by default") {
  CHECK(save::extra_own_values().empty());
  save::set_extra_own_values({kPick, 0, kRupee, kPick, kOption});
  CHECK(save::extra_own_values() == std::vector<std::uint32_t>{kPick, kOption});
  save::set_extra_own_values({});
  CHECK(save::extra_own_values().empty());
}

TEST_CASE("own values 519: a guest's own pick: the solo save's at a first join, the record's at a rejoin, never the host's") {
  Extras extras;
  Player p("coop-own-values-519-test");
  GameSaves(p.own, "slot_00", {.rupee = 99, .pick = 5, .option = 1}, -100);   // (the pick made in its own game)
  const Bytes solo_before = ReadFile(p.own / "slot_00" / "progress.sav");

  // First join: no record: the pick from its own solo save, never the host's 0; the host's rupees.
  save::OwnApplied applied;
  REQUIRE(save::write_coop_save(p.coop, Slot({.rupee = 5, .pick = 0}), p.own, p.Game(kGameA), &applied) ==
          save::WriteResult::written);
  CHECK(applied.kept == -1);
  CHECK(PickIn(p.coop / "slot_00") == 5);
  CHECK(At(Written(p), kOption, save::kSaveTypeBool) == 1);
  CHECK(RupeesIn(p.coop / "slot_00") == 5);

  // It changes its character while playing co-op: the live game's record holds pick 6 (head 3: trusted).
  REQUIRE(save::save_own_record(p.records, kGameA, RecordOf({.rupee = 250, .pick = 6})));
  REQUIRE(save::write_coop_save(p.coop, Slot({.rupee = 5, .pick = 0, .option = 1}), p.own, p.Game(kGameA), &applied) ==
          save::WriteResult::written);
  CHECK(PickIn(p.coop / "slot_00") == 6);
  CHECK(RupeesIn(p.coop / "slot_00") == 250);
  CHECK(At(Written(p), kOption, save::kSaveTypeBool) == 0);
  CHECK(applied.kept >= 2);

  // Another host's save (no record for it): the solo save's pick again, never that host's 7.
  REQUIRE(save::write_coop_save(p.coop, Slot({.rupee = 777, .pick = 7}), p.own, p.Game(kGameB), &applied) ==
          save::WriteResult::written);
  CHECK(PickIn(p.coop / "slot_00") == 5);
  CHECK(ReadFile(p.own / "slot_00" / "progress.sav") == solo_before);   // (its own save never written)
}

TEST_CASE("own values 519: no own pick anywhere: Link (0), never the host's") {
  Extras extras;
  Player p("coop-own-values-519-none-test");
  fs::create_directories(p.own);   // (no solo save)
  REQUIRE(save::write_coop_save(p.coop, Slot({.pick = 7, .option = 1}), p.own, p.Game(kGameA)) ==
          save::WriteResult::written);
  CHECK(PickIn(p.coop / "slot_00") == 0);
  CHECK(At(Written(p), kOption, save::kSaveTypeBool) == 1);   // (only the pick has a floor)
}

TEST_CASE("own values 519: an older version's untrusted kept file is adopted, its pick never: the solo save's") {
  Player p("coop-own-values-519-old-test");
  GameSaves(p.own, "slot_00", {.pick = 5}, -100);
  // An older build: the host's pick 7 written into the co-op slot, saved by the game, kept with head 1.
  GameSaves(p.coop, "slot_01", {.rupee = 50, .pick = 7}, 5);
  REQUIRE(save::keep_own_values(p.coop));
  REQUIRE(KeptText(p.coop).rfind("coop-own-values 1\n", 0) == 0);
  Extras extras;
  save::OwnApplied applied;
  REQUIRE(save::write_coop_save(p.coop, Slot({.rupee = 5, .pick = 7}), p.own, p.Game(kGameA), &applied) ==
          save::WriteResult::written);
  CHECK(applied.adopted);
  CHECK(PickIn(p.coop / "slot_00") == 5);
  CHECK(RupeesIn(p.coop / "slot_00") == 50);
  // After the adoption a clear no longer keeps the slots' values (the live record is the one source).
  CHECK(save::clear_coop_slots(p.coop) > 0);
  CHECK_FALSE(fs::exists(p.coop / std::string(save::kOwnValuesFile)));
}

TEST_CASE("own values 519: an old slot with no solo save to read: Link (0)") {
  Player p("coop-own-values-519-old2-test");
  fs::create_directories(p.own);
  GameSaves(p.coop, "slot_01", {.rupee = 50, .pick = 7}, 5);
  REQUIRE(save::keep_own_values(p.coop));   // (head 1, an older build)
  Extras extras;
  REQUIRE(save::write_coop_save(p.coop, Slot({.rupee = 5, .pick = 7}), p.own, p.Game(kGameA)) ==
          save::WriteResult::written);
  CHECK(PickIn(p.coop / "slot_00") == 0);
  CHECK(RupeesIn(p.coop / "slot_00") == 50);
}

TEST_CASE("own values 519: a failed slot write: the next join still takes the solo save's pick") {
  Player p("coop-own-values-519-fail-test");
  GameSaves(p.own, "slot_00", {.pick = 5}, -100);
  GameSaves(p.coop, "slot_01", {.rupee = 50, .pick = 7}, 5);   // (an older build: the host's pick 7 in the co-op slot)
  REQUIRE(save::keep_own_values(p.coop));   // (head 1)
  Extras extras;
  save::SaveSlot bad = Slot({.rupee = 5, .pick = 7});
  bad.files.push_back({"not-a-slot-file.sav", Bytes(8, 1)});   // (a slot that cannot be written whole)
  CHECK(save::write_coop_save(p.coop, bad, p.own, p.Game(kGameA)) == save::WriteResult::failed);
  CHECK(PickIn(p.coop / "slot_01") == 7);   // (the old slot is still there)
  {
    const auto adopted = save::load_own_record(p.records, kGameA);   // (adopted untrusted: read back untrusted)
    REQUIRE(adopted);
    CHECK_FALSE(adopted->trusted);
  }
  REQUIRE(save::write_coop_save(p.coop, Slot({.rupee = 5, .pick = 7}), p.own, p.Game(kGameA)) ==
          save::WriteResult::written);
  CHECK(PickIn(p.coop / "slot_00") == 5);
}

TEST_CASE("own values 519: the save fix runs after our own values (a kept pick with no model is Link)") {
  Extras extras;
  Player p("coop-own-values-519-fix-test");
  GameSaves(p.own, "slot_00", {.pick = 9}, -100);
  int ran = 0;
  const auto fix = [&](Bytes& progress) {
    ++ran;
    const auto at = save::save_value_at(progress, kPick);
    REQUIRE(at);
    if (progress[at->offset] == 9) progress[at->offset] = 0;   // (pick 9 has no model here)
  };
  REQUIRE(save::write_coop_save(p.coop, Slot({.pick = 3}), p.own, p.Game(kGameA), nullptr, fix) ==
          save::WriteResult::written);
  CHECK(ran == 1);
  CHECK(PickIn(p.coop / "slot_00") == 0);
}

TEST_CASE("own values 519: no extras set: the host's pick is left as it is") {
  Player p("coop-own-values-519-off-test");
  GameSaves(p.own, "slot_00", {.pick = 5}, -100);
  REQUIRE(save::write_coop_save(p.coop, Slot({.pick = 7}), p.own, p.Game(kGameA)) == save::WriteResult::written);
  CHECK(PickIn(p.coop / "slot_00") == 7);
}

TEST_CASE("own values 519: both heads parse, head 2 is trusted") {
  const std::vector<save::OwnValue> v{{kRupee, 5}, {kPick, 3}};
  const auto one = save::parse_kept_values(save::own_values_text(v));
  const auto two = save::parse_kept_values(save::own_values_text(v, true));
  REQUIRE(one);
  REQUIRE(two);
  CHECK_FALSE(one->trusted);
  CHECK(two->trusted);
  CHECK(one->values == v);
  CHECK(two->values == v);
  CHECK(save::parse_own_values(save::own_values_text(v, true)) == v);
  CHECK_FALSE(save::parse_kept_values("coop-own-values 3\n0x1 2\n"));
}
