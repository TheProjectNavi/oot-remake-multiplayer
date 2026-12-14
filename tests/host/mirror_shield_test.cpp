#include <doctest/doctest.h>

// fix-twinrova-0140: the Mirror Shield chain (coop/host/mirror_shield.hpp) over a fake guest memory, laid out as the
// game's main+0x3062350 reads it.

#include <cstdint>
#include <optional>

#include "coop/host/mirror_shield.hpp"
#include "fake_memory.hpp"

using namespace coop::host;
using namespace coop::host::test;
namespace ms = coop::host::mirror_shield;

namespace {

constexpr std::uint64_t kLink = 0x10000;     // the Link actor
constexpr std::uint64_t kParts = 0x20000;    // its parts table
constexpr std::uint64_t kEquip = 0x30000;    // its EquipmentUser
constexpr std::uint64_t kHolder = 0x40000;   // the shield's holder
constexpr std::uint64_t kShield = 0x50000;   // the shield actor
constexpr std::uint64_t kSParts = 0x60000;   // the shield's parts table
constexpr std::uint64_t kComp = 0x70000;     // the shield's state object
constexpr std::uint64_t kTarget = 0x80000;   // the query's link to the Link
constexpr std::uint64_t kLHolder = 0x90000;  // the Link's holder
constexpr std::uint64_t kStack = 0xa0000;    // the wrap's x0
constexpr std::uint64_t kSlot = kEquip + ms::kEquipSlots + ms::kSlotStride * ms::kShieldSlot;

struct Game {
  FakeMemory m;
  Game() {
    m.put_u64(kLink + ms::kActorParts, kParts);
    m.put_u32(kLink + ms::kActorState, 4);
    m.put_u64(kParts + ms::kPartsEquipmentUser, kEquip);
    m.put_u64(kSlot + ms::kLinkHolder, kHolder);
    m.put_u32(kSlot + ms::kLinkId, 77);
    m.put_u32(kHolder + ms::kHolderId, 77);
    m.put_u64(kHolder + ms::kHolderActor, kShield);
    m.put_u32(kShield + ms::kActorState, 4);
    m.put_u64(kShield + ms::kActorParts, kSParts);
    m.put_u64(kSParts + ms::kPartsShield, kComp);
    m.put_u32(kComp + ms::kShieldState, 3);
    m.put_u64(kStack, kTarget);
    m.put_u64(kTarget + ms::kLinkHolder, kLHolder);
    m.put_u32(kTarget + ms::kLinkId, 5);
    m.put_u32(kLHolder + ms::kHolderId, 5);
    m.put_u64(kLHolder + ms::kHolderActor, kLink);
  }
  auto reader() {
    return [this](std::uint64_t a, void* out, std::size_t n) {
      return m.read(a, std::span<std::uint8_t>(static_cast<std::uint8_t*>(out), n));
    };
  }
};

}  // namespace

TEST_CASE("mirror shield: the state of the actor's shield, as main+0x3062350 reads it") {
  Game g;
  const auto read = g.reader();
  CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(3));
  g.m.put_u32(kComp + ms::kShieldState, 0);
  CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(0));
}

TEST_CASE("mirror shield: no shield, an empty or stale slot, a shield going away: 0, as the game answers") {
  Game g;
  const auto read = g.reader();
  SUBCASE("empty slot") {
    g.m.put_u32(kSlot + ms::kLinkId, ~std::uint32_t{0});
    CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(0));
  }
  SUBCASE("a holder reused for another actor") {
    g.m.put_u32(kHolder + ms::kHolderId, 78);
    CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(0));
  }
  SUBCASE("the shield is going away") {
    g.m.put_u32(kShield + ms::kActorState, ms::kStateGoneFirst);
    CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(0));
    g.m.put_u32(kShield + ms::kActorState, ms::kStateGoneLast);
    CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(0));
  }
  SUBCASE("no EquipmentUser, no state object, no actor") {
    g.m.put_u64(kSParts + ms::kPartsShield, 0);
    CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(0));
    g.m.put_u64(kParts + ms::kPartsEquipmentUser, 0);
    CHECK(ms::state_of(read, kLink) == std::optional<std::uint32_t>(0));
    CHECK(ms::state_of(read, 0) == std::optional<std::uint32_t>(0));
  }
}

TEST_CASE("mirror shield: a failed read is no state (never a made-up 0)") {
  Game g;
  const auto read = g.reader();
  g.m.erase(kComp + ms::kShieldState, 4);
  CHECK_FALSE(ms::state_of(read, kLink).has_value());
  CHECK_FALSE(ms::state_of(read, 0x123000).has_value());  // nothing mapped there
}

TEST_CASE("mirror shield: the wrap's x0 points at the target's link: the actor it resolves to") {
  Game g;
  const auto read = g.reader();
  CHECK(ms::target_of(read, kStack) == std::optional<std::uint64_t>(kLink));
  CHECK(ms::target_of(read, 0) == std::nullopt);
  g.m.put_u32(kLHolder + ms::kHolderId, 6);  // stale
  CHECK(ms::target_of(read, kStack) == std::optional<std::uint64_t>(0));
  g.m.put_u32(kLHolder + ms::kHolderId, 5);
  g.m.put_u32(kLink + ms::kActorState, 9);  // going away
  CHECK(ms::target_of(read, kStack) == std::optional<std::uint64_t>(0));
}
