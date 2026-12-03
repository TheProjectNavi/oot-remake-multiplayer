// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Possession: a player takes over an enemy and fights with it (Navi's INVASION.md, "Possession").
//
//   /possess            takes the nearest enemy our game owns, within kReachM of our Link
//   /possess <name>     the same, only enemies whose name has <name> in it (any case: "wolfos", "ironknuckle")
//   /release            lets it go (its own AI runs again)
//
// How: our Link stays our Link (the stick, the sword, the shield, the camera all work as always) and the enemy is
// put where our Link stands, facing the way it faces, every frame, as the objects sync's test drive puts an enemy
// (coop_objects.cpp Drive, seen in a two-game test 2026-11-09). Our game owns the enemy, so its samples carry the
// place to every other game and everyone sees it move. Our sword's hits are our Link's own, so they count as they
// always do: on enemies by the objects sync, on players by PvP.
//
// Only an enemy our game owns can be taken: the objects sync gives each enemy one owner (the player fighting it or
// nearest it), and two games must never both move it. One that another game owns is refused with a line that says
// why. A boss is never taken (its fight has its own rules, coop_boss*). It is let go when it dies or goes, when
// another game becomes its owner, when we change scene, or when our Link is down.
//
// No game here: Step works on what the frame read (tests in Navi/tests/module/possess_test.cpp). The game side is
// in coop_objects.cpp (Objects::Possess) and coop_hook.cpp (the chat and the lines).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CoopPossess {

inline constexpr float kReachM = 6.0f;   // how near our Link an enemy must be to be taken

// The look of a possessed enemy and of an invader (INVASION.md, "The look"): near black with a red glow.
inline constexpr std::uint32_t kShadowColour = 0x141018;   // 0xRRGGBB
inline constexpr std::uint32_t kGlowColour = 0xE01818;

struct Vec {
    float x = 0, y = 0, z = 0;
};
float Distance(const Vec& a, const Vec& b);

// A chat line that is one of the commands, or nothing (chat).
struct Command {
    enum class Kind : std::uint8_t { possess, release } kind = Kind::possess;
    std::string filter;   // possess: a part of the name, lower case; "" for any
};
std::optional<Command> Parse(std::string_view text);

// An enemy the game can be possessed: "Enemy_" names that are not a boss or a part of one.
bool Possessable(std::string_view name);

// What the frame read of one shared enemy.
struct Candidate {
    std::uint64_t address = 0;
    std::string name;
    Vec position;
    bool alive = true;
    bool ours = false;   // our game owns it (the objects sync)
};

// Where to put a possessed enemy: our Link's place and its 3x3 rotation (rows of 3, as the game keeps them).
struct Pose {
    std::uint64_t address = 0;
    Vec position;
    std::array<float, 9> rotation{};
};

class Possessor {
public:
    struct In {
        std::uint64_t now_ms = 0;
        std::optional<std::string> scene;
        std::optional<Vec> link;                      // nothing: our Link not read this frame
        std::optional<std::array<float, 9>> link_rotation;
        bool link_down = false;                       // our Link at 0 hearts (or down but not out)
        bool busy = false;                            // an event or a menu: no pose this frame, kept
        std::vector<Candidate> enemies;               // the shared enemies loaded here
    };
    struct Out {
        std::optional<Pose> pose;                     // write this pose this frame
        std::vector<std::string> lines;               // for the chat, once each
    };

    // A command from the chat (any thread is the caller's to guard).
    void Ask(const Command& command);
    Out Step(const In& in);

    std::uint64_t Target() const { return target_; }
    const std::string& TargetName() const { return name_; }

private:
    void Let(Out& out, std::string why);
    std::optional<Command> asked_;
    std::uint64_t target_ = 0;
    std::string name_;
    std::optional<std::string> scene_;
};

// ---- the game side (coop_possess.cpp): one Possessor for this game ----

// A chat line: true when it was one of the commands (the answer comes as chat notices).
bool OnChat(std::string_view text);
// Each frame, from the objects sync (coop_objects.cpp): the pose to write, if any.
std::optional<Pose> Frame(const Possessor::In& in);
// The enemy possessed now (0: none), for the look and the log.
std::uint64_t Possessed();
// Lines for the chat, once each.
std::vector<std::string> TakeLines();

}  // namespace CoopPossess
