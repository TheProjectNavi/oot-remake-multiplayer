// How the co-op HUD draws a player's hearts (docs/overlay.md, "The look"):
// one picture per heart, each with 0 to 4 quarters filled, from PLAYER_LIFE's
// quarter hearts. Header only, standard C++ only, so the tests build it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace CoopHudHearts {

// Hearts in a row before the next row starts, as the game draws its own.
inline constexpr int kPerRow = 10;
// The most hearts drawn (a bad value cannot fill the screen).
inline constexpr int kMostHearts = 40;

// Quarters filled (0 to 4) in each heart: max_life / 4 hearts, rounded up;
// life beyond the max is drawn as the max.
inline std::vector<int> Quarters(int life, int max_life) {
    const int hearts = std::clamp((max_life + 3) / 4, 0, kMostHearts);
    life = std::clamp(life, 0, std::max(0, max_life));
    std::vector<int> out(static_cast<std::size_t>(hearts));
    for (int i = 0; i < hearts; ++i) {
        out[static_cast<std::size_t>(i)] = std::clamp(life - 4 * i, 0, 4);
    }
    return out;
}

// PlayerStatus.IsDefenseUP (docs/items.md): the Great Fairy's double defence, each game's own flag (OR-shared in co-op
// by game_items.cpp R::any; race mode shares no flag).
inline constexpr std::uint32_t kDefenceUpHash = 0x56bbe07cu;

// Whether another player's party hearts show double defence (design-race-hearts-dd): what that player's own game said
// (MOD_DATA coop/defence), or, in co-op only, our own flag (shared, so ours is theirs too; a 0.13.0 player says
// nothing and keeps today's look). Race mode: only what they said.
inline bool ShowsDefence(bool theirs_said, bool race, bool own_flag) {
    return theirs_said || (!race && own_flag);
}

// What our game last told the others about its own double defence. Step gets the flag each frame: nullopt when it
// cannot be read (no scene: the title, a load; there get_bool may read false), which keeps what was said. Returns the
// value to say now (a change), else nullopt.
class DefenceSaid {
public:
    std::optional<bool> Step(std::optional<bool> flag) {
        if (!flag || said_ == flag) return std::nullopt;
        said_ = flag;
        return flag;
    }
    std::optional<bool> said() const { return said_; }

private:
    std::optional<bool> said_;
};

} // namespace CoopHudHearts
