// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Possession (coop_possess.h).
#include "coop_possess.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <mutex>
#include <utility>

namespace CoopPossess {
namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

// The parts of a name that say it is a boss, a boss's part, or a thing an enemy makes, never an enemy to take.
constexpr std::array<std::string_view, 12> kNotTaken = {
    "dungeonboss", "ghostpictureperformer", "attention", "battlemanager", "_beam", "shockwave",
    "_egg",        "spawn",                 "bossappear", "deadhand",     "_hand", "_shot"};

}  // namespace

float Distance(const Vec& a, const Vec& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::optional<Command> Parse(std::string_view text) {
    text = Trim(text);
    const std::string low = Lower(text);
    const auto word_is = [&](std::string_view word) {
        return low.size() >= word.size() && low.compare(0, word.size(), word) == 0 &&
               (low.size() == word.size() || std::isspace(static_cast<unsigned char>(low[word.size()])));
    };
    if (word_is("/release")) {
        return Command{Command::Kind::release, {}};
    }
    if (word_is("/possess")) {
        Command c;
        c.filter = std::string(Trim(std::string_view(low).substr(std::string_view("/possess").size())));
        return c;
    }
    return std::nullopt;
}

bool Possessable(std::string_view name) {
    if (name.substr(0, 6) != "Enemy_") {
        return false;
    }
    const std::string low = Lower(name);
    return std::none_of(kNotTaken.begin(), kNotTaken.end(),
                        [&](std::string_view part) { return low.find(part) != std::string::npos; });
}

void Possessor::Ask(const Command& command) { asked_ = command; }

void Possessor::Let(Out& out, std::string why) {
    if (target_ != 0) {
        out.lines.push_back("possess: you let go of " + name_ + " (" + why + ")");
    }
    target_ = 0;
    name_.clear();
    scene_.reset();
}

Possessor::Out Possessor::Step(const In& in) {
    Out out;
    if (asked_) {
        const Command c = *std::exchange(asked_, std::nullopt);
        if (c.kind == Command::Kind::release) {
            if (target_ == 0) {
                out.lines.push_back("possess: you hold no enemy");
            } else {
                Let(out, "asked");
            }
        } else if (!in.link) {
            out.lines.push_back("possess: your Link is not in the world");
        } else if (in.link_down) {
            out.lines.push_back("possess: not while you are down");
        } else {
            // The nearest enemy that can be taken; the nearest one another game owns, to say why.
            const Candidate* best = nullptr;
            const Candidate* theirs = nullptr;
            for (const Candidate& e : in.enemies) {
                if (!e.alive || !Possessable(e.name) || e.address == target_) continue;
                if (!c.filter.empty() && Lower(e.name).find(c.filter) == std::string::npos) continue;
                const float d = Distance(e.position, *in.link);
                if (d > kReachM) continue;
                const Candidate*& slot = e.ours ? best : theirs;
                if (!slot || d < Distance(slot->position, *in.link)) slot = &e;
            }
            if (best) {
                if (target_ != 0) Let(out, "you took another");
                target_ = best->address;
                name_ = best->name;
                scene_ = in.scene;
                out.lines.push_back("possess: you are " + name_ + " now; /release lets it go");
            } else if (theirs) {
                out.lines.push_back("possess: " + theirs->name +
                                    " is another player's to move: fight it until your game owns it");
            } else {
                out.lines.push_back(c.filter.empty()
                                        ? "possess: no enemy near you to take"
                                        : "possess: no \"" + c.filter + "\" near you to take");
            }
        }
    }
    if (target_ == 0) {
        return out;
    }
    const auto it = std::find_if(in.enemies.begin(), in.enemies.end(),
                                 [&](const Candidate& e) { return e.address == target_; });
    if (in.scene != scene_) {
        Let(out, "you left the area");
    } else if (it == in.enemies.end()) {
        Let(out, "it is gone");
    } else if (!it->alive) {
        Let(out, "it fell");
    } else if (!it->ours) {
        Let(out, "another game moves it now");
    } else if (in.link_down) {
        Let(out, "you are down");
    } else if (!in.busy && in.link && in.link_rotation) {
        out.pose = Pose{target_, *in.link, *in.link_rotation};
    }
    return out;
}

// ---- the game side ----
namespace {
struct Game {
    std::mutex mutex;
    Possessor possessor;
    std::vector<std::string> lines;
};
Game& TheGame() {
    static Game game;
    return game;
}
}  // namespace

bool OnChat(std::string_view text) {
    const auto c = Parse(text);
    if (!c) return false;
    Game& g = TheGame();
    std::lock_guard lock(g.mutex);
    g.possessor.Ask(*c);
    return true;
}

std::optional<Pose> Frame(const Possessor::In& in) {
    Game& g = TheGame();
    std::lock_guard lock(g.mutex);
    Possessor::Out out = g.possessor.Step(in);
    for (auto& line : out.lines) g.lines.push_back(std::move(line));
    return out.pose;
}

std::uint64_t Possessed() {
    Game& g = TheGame();
    std::lock_guard lock(g.mutex);
    return g.possessor.Target();
}

std::vector<std::string> TakeLines() {
    Game& g = TheGame();
    std::lock_guard lock(g.mutex);
    return std::exchange(g.lines, {});
}

}  // namespace CoopPossess
