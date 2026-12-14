// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bean spots (reports/design-bean-plants-shared-0143.md; docs/world.md, "Bean
// spots"): a Magic Bean one player plants as a child is planted in every game,
// so every adult finds the same leaf lift.
//
// Read from the romfs (1.1.1; GameDataList, Banc, the soil and lift packs;
// tools/puppet_pack/bean_spots.py prints the table below and fails on a member
// with no soil or a Bool that is not saved):
// - A soil (Obj_SmallFarm_A_01, Zora's River Obj_SmallFarm_A_02; child only)
//   keeps "planted" in a saved Bool (ResetTypeValue 24), one per soil, a member
//   of the GameDataList struct IsPlantedMagicBean_SmallFarm:
//   IsPlantedMagicBean_SmallFarm.<the soil placement's hash, decimal>. The
//   struct has exactly these 11 members.
// - The soil's event graph (EventSmallFarmPlantedBeans -> OneShotSetGameDataBool)
//   is the only writer, and only writes true. The soil's root AI reads it (sprout
//   woken, the plant prompt only while not planted), and the adult's lift
//   (Obj_SmallFarm_A_03, Banc link "Plant" to the soil) reads the same Bool and
//   grows its leaf. So each game's own actors show a shared Bool themselves:
//   nothing is spawned, removed or animated by us.
// Shared as a pickup (FlagWatcher::share_pickup_named, as a chest's opened
// Bool): 0 to 1 goes out, a 1 never goes back to 0, a joiner's own 1 stays his.
// The bean count (PouchData.Item_MagicBean.StockNum) stays each player's own.
// Spot 11 (the second Kokiri Forest soil) has no Presence and no linked lift;
// it is a member of the same struct and shared by the same rule.
// Off with LICHII_COOP_BEANS=0. Pure: tested in tests/lichii/bean_spots_test.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace CoopBeanSpots {

struct Spot {
    std::uint32_t flag;       // the planted Bool: Murmur3 x86 32, seed 0, of its name
    std::uint64_t placement;  // the soil's Banc placement hash
    std::string_view area;    // the Banc folder (Lake Hylia's soil is in HyruleField's)
};

inline constexpr std::string_view kStruct = "IsPlantedMagicBean_SmallFarm";

inline constexpr std::array<Spot, 11> kSpots{{  // by planted Bool (bean_spots.py)
    {0x274b7e3d, 0xf2ddb69c4fb84d45ULL, "Graveyard"},            // -12.1, 103.1, -12.2
    {0x2a1c58ce, 0xc83ecf87be2b0886ULL, "DesertColossus"},       // -157.5, 95.4, 17.2
    {0x50a1775e, 0x96ae62bf11d410d7ULL, "GerudoValley"},         // -11.0, 47.8, 2.4
    {0x562fab76, 0xa7268760e39c8fbeULL, "DeathMountainCrater"},  // 3.8, 110.9, -0.8
    {0x5ebf7c8b, 0x48a64c7346c62c51ULL, "LostWood"},             // -33.2, 99.9, 31.4 ("LostWood02")
    {0x5eea40a6, 0xed33bcd7f15cbac0ULL, "ZoraRiver"},            // -54.6, 100.3, -11.9 Obj_SmallFarm_A_02
    {0x610eb13c, 0x0272bbd7298beaa1ULL, "LostWood"},             // 10.9, 99.5, -52.1 ("LostWood01")
    {0xb0377637, 0x5ed586d79f090861ULL, "HyruleField"},          // -167.7, 137.6, 413.5 (Lake Hylia)
    {0xb55acadd, 0x548d80c51011dd32ULL, "KokiriForest"},         // 8.2, 112.4, -23.3
    {0xe7bb7f2f, 0x8a726d99552e91e7ULL, "KokiriForest"},         // -116.1, 119.3, -56.4 (no lift)
    {0xf2ceba92, 0xfea9dd3f7283625cULL, "DeathMountainTrail"},   // -45.5, 108.9, -20.2
}};

// The spot whose planted Bool is `flag`, or null.
inline constexpr const Spot* SpotOf(std::uint32_t flag) {
    for (const Spot& s : kSpots) {
        if (s.flag == flag) return &s;
    }
    return nullptr;
}

} // namespace CoopBeanSpots
