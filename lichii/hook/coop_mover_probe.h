// design-looping-movers-phase-0143 phase 0, lines 3 and 4 (log only, never writes; runs only where the platform
// counters run: in a session with LICHII_COOP_PLATFORMS on or =probe). A spike (Obj_MoveSpike_*) runs its rail by an
// ExecuteRailMove node and a rock spawner (RollingRockSpawnActor_*) times its rocks by an
// ExecuteRollingRockSpawnActorControl node; neither node is named by any hook, so each is found from its actor by the
// GroundControl search (coop_platforms.h GroundNode::Search, AI-node form), a part a look. Then the node's float words
// are watched: the words that step steadily, a turn (a steady word steps the other way: the spike reversed) and a wrap
// (a steady rising word drops back: the spawner's timer). Rocks made are lines too (a new Obj_RollingRock_* in the
// walk, with the time since the last one). At most kLinesPerKind lines a kind a scene.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "coop_platforms.h"

namespace CoopMoverProbe {

inline constexpr std::uint64_t kRailMoveVtable = 0x49cf690;   // ExecuteRailMove (Obj_MoveSpike_A_01's rail)
inline constexpr std::uint64_t kRockSpawnVtable = 0x49d20b8;  // ExecuteRollingRockSpawnActorControl
inline constexpr std::uint64_t kWordsFrom = 0x10;             // the node's float words watched: +0x10 .. +0x200
inline constexpr std::uint64_t kWordsTo = 0x200;
inline constexpr std::size_t kLinesPerKind = 8;
inline constexpr std::uint64_t kLookEveryUs = 250'000;
inline constexpr std::uint64_t kRetryUs = 5'000'000;
inline constexpr int kTries = 3;
inline constexpr int kSteady = 3;  // steps of one sign in a row before a word counts as stepping

enum class Kind { spike = 0, rock = 1 };

inline std::optional<Kind> KindOf(std::string_view name) {
    if (name.starts_with("Obj_MoveSpike_")) {
        return Kind::spike;
    }
    if (name.starts_with("RollingRockSpawnActor_")) {
        return Kind::rock;
    }
    return std::nullopt;
}

inline bool IsRock(std::string_view name) { return name.starts_with("Obj_RollingRock_"); }

// One node's float words, a look at a time.
class Words {
public:
    struct Event {
        bool turn = false;  // else a wrap
        std::uint64_t offset = 0;
        float value = 0.0f;   // the word now
        float before = 0.0f;  // the word at the look before (a wrap: its high)
        float period_s = -1.0f;  // a wrap: since the word's last wrap (-1: its first)
    };
    // `floats`: offset -> value now. The turns and wraps of this look.
    std::vector<Event> Look(std::uint64_t now_us, const std::map<std::uint64_t, float>& floats) {
        std::vector<Event> out;
        for (const auto& [offset, v] : floats) {
            W& w = words_[offset];
            if (!w.seen) {
                w = W{};
                w.seen = true;
                w.last = v;
                continue;
            }
            const float d = v - w.last;
            const bool usable = std::isfinite(v) && std::isfinite(w.last) && std::fabs(v) < 1e6f && d != 0.0f;
            if (!usable) {
                w.steady = 0;
            } else if (w.steady >= kSteady && w.d * d < 0.0f && std::fabs(d) <= 3.0f * std::fabs(w.d) &&
                       std::fabs(d) * 3.0f >= std::fabs(w.d)) {
                out.push_back({true, offset, v, w.last, -1.0f});  // the same pace, the other way: a turn
                w.steady = 1;
            } else if (w.steady >= kSteady && w.d > 0.0f && d < 0.0f && v < w.last * 0.25f) {
                const float period = w.wrap_us != 0 ? static_cast<float>(now_us - w.wrap_us) / 1e6f : -1.0f;
                out.push_back({false, offset, v, w.last, period});  // rose steadily, dropped back: a wrap
                w.wrap_us = now_us;
                w.steady = 0;
            } else if (w.steady == 0 || w.d * d > 0.0f) {
                ++w.steady;
            } else {
                w.steady = 1;
            }
            if (usable) {
                w.d = d;
            }
            w.last = v;
        }
        return out;
    }
    // The words stepping now (offset, value, step a look), at most `most`.
    std::vector<std::pair<std::uint64_t, std::pair<float, float>>> Stepping(std::size_t most) const {
        std::vector<std::pair<std::uint64_t, std::pair<float, float>>> out;
        for (const auto& [offset, w] : words_) {
            if (w.steady >= kSteady && out.size() < most) {
                out.push_back({offset, {w.last, w.d}});
            }
        }
        return out;
    }

private:
    struct W {
        bool seen = false;
        float last = 0.0f;
        float d = 0.0f;
        int steady = 0;
        std::uint64_t wrap_us = 0;
    };
    std::map<std::uint64_t, W> words_;
};

struct Actor {
    std::uint64_t address = 0;
    std::string name;
    std::uint64_t hash = 0;
};

class Probe {
public:
    // One look: the walk's actors now. Reads only; the lines to log.
    std::vector<std::string> Look(const CoopPlatforms::GroundNode::ReadWord& read, std::uint64_t main,
                                  const std::string& scene, std::uint64_t now_us, const std::vector<Actor>& actors) {
        std::vector<std::string> lines;
        if (scene != scene_) {
            *this = Probe{};
            scene_ = scene;
        }
        if (Full()) {
            return lines;
        }
        if (last_look_us_ != 0 && now_us < last_look_us_ + kLookEveryUs) {
            return lines;
        }
        last_look_us_ = now_us;
        std::set<std::uint64_t> here;
        bool searched = false;  // one search step a look, for one actor (the reads of one look stay bounded)
        for (const Actor& a : actors) {
            here.insert(a.address);
            if (IsRock(a.name)) {
                if (rocks_.insert(a.address).second && rocks_seen_) {
                    const float since = last_rock_us_ != 0 ? static_cast<float>(now_us - last_rock_us_) / 1e6f : -1.0f;
                    Say(lines, Kind::rock, Text("rock made: %s, %.2f s since the last", a.name.c_str(),
                                                static_cast<double>(since)));
                    last_rock_us_ = now_us;
                }
                continue;
            }
            const auto kind = KindOf(a.name);
            if (!kind) {
                continue;
            }
            Node& n = nodes_[a.address];
            n.kind = *kind;
            if (n.hit) {
                if (!CoopPlatforms::GroundNode::IsAiNodeOf(read, n.hit->node, a.address, main, VtableOf(*kind))) {
                    n.hit.reset();  // gone or reused: found again
                    n.words = Words{};
                } else {
                    Watch(lines, read, a, n, now_us);
                    continue;
                }
            }
            if (searched || n.tries > kTries) {
                continue;
            }
            if (!n.search) {
                if (n.tries == kTries || now_us < n.next_try_us) {
                    if (n.tries == kTries) {
                        ++n.tries;
                        Say(lines, *kind, Text("%s %016llx: no %s node found (%d tries)", a.name.c_str(),
                                               static_cast<unsigned long long>(a.hash), ClassName(*kind), kTries));
                    }
                    continue;
                }
                ++n.tries;
                n.next_try_us = now_us + kRetryUs;
                n.search.emplace(a.address, main, VtableOf(*kind));
            }
            searched = true;
            n.hit = n.search->Step(read, CoopPlatforms::GroundNode::kReadsPerStep);
            if (n.hit) {
                Say(lines, *kind, Text("%s %016llx: its %s node at %#llx (%s, %zu objects looked at)", a.name.c_str(),
                                       static_cast<unsigned long long>(a.hash), ClassName(*kind),
                                       static_cast<unsigned long long>(n.hit->node), n.hit->path.c_str(),
                                       n.search->Looked()));
                n.search.reset();
            } else if (n.search->Done()) {
                n.search.reset();
            }
        }
        rocks_seen_ = true;  // the rocks of the first look were there before us: not "made"
        std::erase_if(nodes_, [&here](const auto& e) { return !here.contains(e.first); });
        std::erase_if(rocks_, [&here](std::uint64_t r) { return !here.contains(r); });
        return lines;
    }
    bool Full() const { return said_[0] >= kLinesPerKind && said_[1] >= kLinesPerKind; }

    static std::uint64_t VtableOf(Kind k) { return k == Kind::spike ? kRailMoveVtable : kRockSpawnVtable; }
    static const char* ClassName(Kind k) {
        return k == Kind::spike ? "ExecuteRailMove" : "ExecuteRollingRockSpawnActorControl";
    }

private:
    struct Node {
        Kind kind = Kind::spike;
        std::optional<CoopPlatforms::GroundNode::Search> search;
        std::optional<CoopPlatforms::GroundNode::Hit> hit;
        int tries = 0;
        std::uint64_t next_try_us = 0;
        Words words;
        bool stepping_said = false;
    };
    template <typename... Args>
    static std::string Text(const char* format, Args... args) {
        char text[400];
        std::snprintf(text, sizeof text, format, args...);
        return text;
    }
    void Say(std::vector<std::string>& lines, Kind k, std::string text) {
        std::size_t& said = said_[static_cast<std::size_t>(k)];
        if (said < kLinesPerKind) {
            ++said;
            lines.push_back(std::move(text));
        }
    }
    static std::string List(const std::vector<std::pair<std::uint64_t, std::pair<float, float>>>& words) {
        std::string text;
        for (const auto& [offset, vd] : words) {
            char part[64];
            std::snprintf(part, sizeof part, " +0x%llx %.3f (%+.4f a look)", static_cast<unsigned long long>(offset),
                          static_cast<double>(vd.first), static_cast<double>(vd.second));
            text += part;
        }
        return text.empty() ? " none" : text;
    }
    void Watch(std::vector<std::string>& lines, const CoopPlatforms::GroundNode::ReadWord& read, const Actor& a,
               Node& n, std::uint64_t now_us) {
        std::map<std::uint64_t, float> floats;
        for (std::uint64_t at = kWordsFrom; at < kWordsTo; at += 8) {
            const auto w = read(n.hit->node + at);
            if (!w) {
                break;
            }
            const auto lo = static_cast<std::uint32_t>(*w);
            const auto hi = static_cast<std::uint32_t>(*w >> 32);
            float f[2];
            std::memcpy(&f[0], &lo, 4);
            std::memcpy(&f[1], &hi, 4);
            floats[at] = f[0];
            floats[at + 4] = f[1];
        }
        for (const Words::Event& e : n.words.Look(now_us, floats)) {
            if (e.turn) {
                Say(lines, n.kind, Text("%s %016llx: turn at +0x%llx (%.3f after %.3f); stepping:%s", a.name.c_str(),
                                        static_cast<unsigned long long>(a.hash),
                                        static_cast<unsigned long long>(e.offset), static_cast<double>(e.value),
                                        static_cast<double>(e.before), List(n.words.Stepping(6)).c_str()));
            } else {
                Say(lines, n.kind, Text("%s %016llx: +0x%llx wraps (%.3f -> %.3f), %.2f s since its last wrap",
                                        a.name.c_str(), static_cast<unsigned long long>(a.hash),
                                        static_cast<unsigned long long>(e.offset), static_cast<double>(e.before),
                                        static_cast<double>(e.value), static_cast<double>(e.period_s)));
            }
        }
        if (!n.stepping_said) {
            if (const auto stepping = n.words.Stepping(6); !stepping.empty()) {
                n.stepping_said = true;
                Say(lines, n.kind, Text("%s %016llx: stepping (a guess, watched):%s", a.name.c_str(),
                                        static_cast<unsigned long long>(a.hash), List(stepping).c_str()));
            }
        }
    }
    std::string scene_;
    std::uint64_t last_look_us_ = 0;
    std::map<std::uint64_t, Node> nodes_;
    std::set<std::uint64_t> rocks_;
    bool rocks_seen_ = false;
    std::uint64_t last_rock_us_ = 0;
    std::size_t said_[2] = {0, 0};
};

}  // namespace CoopMoverProbe
