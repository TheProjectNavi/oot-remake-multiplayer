// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Effect Runner's pure rules (coop_rogue_effects.h).
#include "coop_rogue_effects.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace CoopRogueEffects {

std::size_t LiveCap(std::size_t players) {
    const std::size_t others = players > 1 ? players - 1 : 1;
    return std::max<std::size_t>(1, kCapAll / others);
}

Runner::Armed Runner::Arm(std::string_view id, int level) {
    const Row* row = CoopRogueArsenal::Find(id);
    if (row == nullptr) {
        return Armed::unknown;
    }
    if (!row->live || row->block != CoopRogueArsenal::Block::make) {
        return Armed::not_live;  // (P0a: only make rows the table marks live)
    }
    row_ = row;
    level_ = CoopRogueArsenal::ClampLevel(*row, level);
    last_.reset();
    return Armed::ok;
}

void Runner::Disarm() {
    row_ = nullptr;
    level_ = 1;
    last_.reset();
}

void Runner::Rearm(std::uint64_t now_ms) {
    if (row_ != nullptr) {
        last_ = now_ms;
    }
}

std::optional<Fire> Runner::Step(std::uint64_t now_ms, const Hold& hold, std::size_t live, std::size_t cap) {
    if (row_ == nullptr || hold.Any()) {
        return std::nullopt;
    }
    const std::uint32_t cooldown = CoopRogueArsenal::At(*row_, row_->cooldown_ms, level_);
    if (last_ && now_ms - *last_ < cooldown) {
        return std::nullopt;
    }
    if (live >= cap) {
        return std::nullopt;  // over the cap: skipped, the timer kept ready
    }
    Fire f;
    f.row = row_;
    f.level = level_;
    f.count = std::min<std::uint32_t>(CoopRogueArsenal::At(*row_, row_->count, level_),
                                      static_cast<std::uint32_t>(cap - live));
    f.pct = CoopRogueArsenal::At(*row_, row_->pct, level_);
    last_ = now_ms;
    return f;
}

namespace {

float Dist(const Vec3& a, const Vec3& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

bool Finite(const Vec3& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

// Foes within kAimRangeM of `link`, nearest first (ties: list order): their indices.
std::vector<int> Near(const Vec3& link, const std::vector<Vec3>& foes) {
    std::vector<std::pair<float, int>> in;
    for (std::size_t i = 0; i < foes.size(); ++i) {
        if (!Finite(foes[i])) {
            continue;
        }
        const float d = Dist(link, foes[i]);
        if (d <= kAimRangeM) {
            in.emplace_back(d, static_cast<int>(i));
        }
    }
    std::stable_sort(in.begin(), in.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<int> out;
    out.reserve(in.size());
    for (const auto& p : in) {
        out.push_back(p.second);
    }
    return out;
}

// The k-th side step: 0, +1, -1, +2, -2 ... spreads.
float Side(std::uint32_t round) {
    if (round == 0) {
        return 0.0f;
    }
    const float step = static_cast<float>((round + 1) / 2) * kSpreadM;
    return (round % 2 == 1) ? step : -step;
}

}  // namespace

std::vector<int> Targets(const Vec3& link, const std::vector<Vec3>& foes, std::uint32_t count) {
    const std::vector<int> near = Near(link, foes);
    std::vector<int> out;
    for (std::uint32_t k = 0; k < count; ++k) {
        out.push_back(near.empty() ? -1 : near[k % near.size()]);
    }
    return out;
}

std::vector<Vec3> Places(const Vec3& link, std::optional<float> facing_yaw, const std::vector<Vec3>& foes,
                         std::uint32_t count) {
    const std::vector<int> near = Near(link, foes);
    const float yaw = facing_yaw && std::isfinite(*facing_yaw) ? *facing_yaw : 0.0f;
    const float fx = std::sin(yaw), fz = std::cos(yaw);  // Link's forward (rows[2], rows[8])
    std::vector<Vec3> out;
    out.reserve(count);
    for (std::uint32_t k = 0; k < count; ++k) {
        if (near.empty()) {
            // Ahead of Link's feet; more than one: side by side across his forward.
            const float side = Side(k);
            out.push_back({link[0] + fx * kAheadM + fz * side, link[1], link[2] + fz * kAheadM - fx * side});
            continue;
        }
        const Vec3& foe = foes[static_cast<std::size_t>(near[k % near.size()])];
        const auto round = static_cast<std::uint32_t>(k / near.size());
        // Toward Link from the enemy (flat); an enemy on Link's feet: Link's own backward.
        float dx = link[0] - foe[0], dz = link[2] - foe[2];
        float flat = std::sqrt(dx * dx + dz * dz);
        if (flat < 1e-3f) {
            dx = -fx;
            dz = -fz;
            flat = 0.0f;
        } else {
            dx /= flat;
            dz /= flat;
        }
        const float front = std::min(kInFrontM, flat);
        const float side = Side(round);
        out.push_back({foe[0] + dx * front + dz * side, foe[1], foe[2] + dz * front - dx * side});
    }
    return out;
}

std::int32_t Scaled(std::int32_t sum, std::uint32_t pct) {
    if (sum <= 0 || pct == 100) {
        return sum;
    }
    const double v = std::floor(static_cast<double>(sum) * pct / 100.0 + 0.5);
    const double capped = std::min(v, 2147483647.0);
    return std::max<std::int32_t>(1, static_cast<std::int32_t>(capped));
}

void Attribution::Made(std::uint64_t actor, std::uint64_t fire, std::uint32_t pct) {
    if (actor != 0) {
        made_[actor] = Entry{fire, pct};
    }
}

void Attribution::Gone(std::uint64_t actor) {
    made_.erase(actor);
}

Judged Attribution::Judge(std::uint64_t life, std::uint64_t attacker, std::int32_t sum, std::uint64_t our_link_life,
                          bool pvp) const {
    Judged j;
    j.sum = sum;
    if (attacker == 0 || sum <= 0) {
        return j;
    }
    const auto it = made_.find(attacker);
    if (it == made_.end()) {
        return j;  // an enemy's (or anything else's) hit: the game's own, untouched
    }
    j.fire = it->second.fire;
    if (life != 0 && life == our_link_life) {
        if (pvp) {
            j.why = Judged::Why::pvp;  // PvP on: our blast is a native hit like any bomb (design 4.4)
            return j;
        }
        j.why = Judged::Why::self_dropped;
        j.sum = 0;
        return j;
    }
    j.why = Judged::Why::enemy_hit;
    j.sum = Scaled(sum, it->second.pct);
    return j;
}

namespace {

std::vector<std::string_view> Words(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
        std::size_t j = i;
        while (j < text.size() && text[j] != ' ' && text[j] != '\t') ++j;
        if (j > i) out.push_back(text.substr(i, j - i));
        i = j;
    }
    return out;
}

}  // namespace

std::optional<Command> ParseCommand(std::string_view text) {
    const std::vector<std::string_view> w = Words(text);
    if (w.empty() || w[0] != "/rogue") {
        return std::nullopt;
    }
    Command c;
    if (w.size() == 1) {
        c.kind = Command::Kind::show;
        return c;
    }
    if (w[1] == "off" && w.size() == 2) {
        c.kind = Command::Kind::off;
        return c;
    }
    if (w[1] != "effect" || w.size() < 3 || w.size() > 4) {
        c.kind = Command::Kind::bad;
        return c;
    }
    if (w[2] == "off" && w.size() == 3) {
        c.kind = Command::Kind::off;
        return c;
    }
    c.kind = Command::Kind::effect;
    c.id = std::string(w[2]);
    if (w.size() == 4) {
        const std::string_view l = w[3];
        if (l.size() != 1 || l[0] < '1' || l[0] > '0' + CoopRogueArsenal::kMaxLevel) {
            c.kind = Command::Kind::bad;
            return c;
        }
        c.level = l[0] - '0';
    }
    return c;
}

std::string Usage() {
    return "rogue (dev): /rogue effect <id> [level 1-5], /rogue effect off; ids: " + [] {
        std::string ids;
        for (const Row& r : CoopRogueArsenal::kRows) {
            if (r.live) ids += (ids.empty() ? "" : ", ") + std::string(r.id);
        }
        return ids;
    }();
}

}  // namespace CoopRogueEffects
