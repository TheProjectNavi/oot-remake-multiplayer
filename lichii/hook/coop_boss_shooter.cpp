// SPDX-License-Identifier: GPL-3.0-or-later
//
// The owner's game decides a boss's shots (rows 222, 286): coop_boss_shooter.h.
#include "coop_boss_shooter.h"

#include <algorithm>
#include <cstring>

namespace CoopBossShooter {

void Add(Shots& mine, Kind kind, std::uint32_t key, std::int32_t asked, std::int32_t index,
         const std::uint8_t* tail, std::size_t tail_size) {
    Shot s;
    s.seq = ++mine.seq;
    s.kind = kind;
    s.key = key;
    s.asked = asked;
    s.index = index;
    if (tail != nullptr) {
        std::memcpy(s.tail.data(), tail, std::min(tail_size, coop::protocol::BossShooterTailOnWire(kind)));
    }
    mine.recent.push_back(s);
    if (mine.recent.size() > kMaxShots) {
        mine.recent.erase(mine.recent.begin(), mine.recent.end() - static_cast<std::ptrdiff_t>(kMaxShots));
    }
}

namespace {

// The newest run of `recent` with no hole in its seqs (Add keeps the list whole; OwnerShots cuts only its oldest).
std::size_t WholeFrom(const std::vector<Shot>& recent) {
    std::size_t from = recent.size();
    while (from > 0 && (from == recent.size() || recent[from - 1].seq + 1 == recent[from].seq)) {
        --from;
    }
    return from;
}

}  // namespace

std::vector<Shot> OpenPrepares(const std::vector<Shot>& recent) {
    std::vector<Shot> open;
    for (std::size_t i = WholeFrom(recent); i < recent.size(); ++i) {
        const Shot& s = recent[i];
        // A prepare's record is its answer (index); a shoot's or sleep's is what was asked (< 0: the first of the key).
        const std::int32_t record = s.kind == Kind::prepare ? s.index : s.asked;
        auto same = open.end();
        if (record >= 0) {
            same = std::find_if(open.begin(), open.end(),
                                [&s, record](const Shot& o) { return o.key == s.key && o.index == record; });
        } else if (s.kind != Kind::prepare) {
            for (auto o = open.begin(); o != open.end(); ++o) {  // the lowest record of the key, as IndexMap
                if (o->key == s.key && (same == open.end() || o->index < same->index)) {
                    same = o;
                }
            }
        }
        if (same != open.end()) {
            open.erase(same);  // shot, slept, or prepared again: the older one is over
        }
        if (s.kind == Kind::prepare && record >= 0) {
            open.push_back(s);
        }
    }
    return open;
}

Planned Plan(const Shots& owner, std::uint32_t delivered, bool started) {
    Planned out;
    out.delivered = owner.seq;
    // A first sample or a new owner (its count behind ours): this owner's count from its start.
    const bool fresh = !started || owner.seq < delivered;
    const std::uint32_t from = fresh ? 1 : delivered + 1;
    if (!fresh && owner.seq == delivered) {
        return out;
    }
    out.restarted = fresh;
    if (owner.seq < from) {
        return out;  // an owner with no shot yet
    }
    // Covered: the list holds every seq from `from` to the newest. A fresh copy whose list holds the owner's first
    // shot on makes all of it (a new owner's first shots come in its first samples, rows 222, 286: twinrova-286).
    const std::uint32_t missing = owner.seq - from + 1;
    if (owner.recent.size() >= missing && owner.recent.back().seq == owner.seq &&
        owner.recent[owner.recent.size() - missing].seq == from) {
        out.make.assign(owner.recent.end() - static_cast<std::ptrdiff_t>(missing), owner.recent.end());
        return out;
    }
    // Not covered (shots before we came, or a gap): no old moment is made, but a prepare not shot or slept yet is
    // a bullet the owner holds awake now (state): it is made, so the owner's shoot of it that follows is made too.
    out.restarted = true;
    out.make = OpenPrepares(owner.recent);
    out.open = out.make.size();
    return out;
}

Answer OwnCall(Role role, Kind kind, bool our_call) {
    if (role != Role::copy || our_call) {
        return {};
    }
    return {true, kind == Kind::prepare ? ~std::uint64_t{0} : 0};  // -1, or false
}

std::vector<std::uint8_t> Rebased(const Template& t, std::uint64_t to) {
    std::vector<std::uint8_t> out = t.bytes;
    const std::uint64_t size = out.size();
    for (std::size_t i = 0; i + 8 <= out.size(); i += 8) {
        std::uint64_t v = 0;
        std::memcpy(&v, out.data() + i, 8);
        if (v >= t.at && v - t.at < size) {
            v = v - t.at + to;
            std::memcpy(out.data() + i, &v, 8);
        }
    }
    return out;
}

bool PatchPrepare(std::vector<std::uint8_t>& block, const Shot& shot) {
    if (shot.kind != Kind::prepare || block.size() < addr::kPrepareSize) {
        return false;
    }
    std::memcpy(block.data() + addr::kPrepareKey, &shot.key, 4);
    std::memcpy(block.data() + addr::kPrepareIndex, &shot.asked, 4);
    std::memcpy(block.data() + addr::kPrepareTail, shot.tail.data(), kPrepareTailSize);
    return true;
}

bool PatchShoot(std::vector<std::uint8_t>& block, const Shot& shot, std::int32_t local_index) {
    if (shot.kind != Kind::shoot || block.size() < addr::kShootTail + kShootTailSize) {
        return false;
    }
    std::memcpy(block.data() + addr::kShootKey, &shot.key, 4);
    std::memcpy(block.data() + addr::kShootIndex, &local_index, 4);
    std::memcpy(block.data() + addr::kShootTail, shot.tail.data(), kShootTailSize);
    return true;
}

void IndexMap::Took(std::uint32_t key, std::int32_t owner_index, std::int32_t local_index) {
    if (owner_index >= 0 && local_index >= 0) {
        map_[{key, owner_index}] = local_index;
    }
}

std::optional<std::int32_t> IndexMap::Local(std::uint32_t key, std::int32_t owner_index) const {
    if (owner_index < 0) {
        // "the first prepared one": only when we hold a prepared one of this key at all
        const auto it = map_.lower_bound({key, 0});
        return it != map_.end() && it->first.first == key ? std::optional<std::int32_t>(owner_index) : std::nullopt;
    }
    const auto it = map_.find({key, owner_index});
    return it == map_.end() ? std::nullopt : std::optional<std::int32_t>(it->second);
}

void IndexMap::Slept(std::uint32_t key, std::int32_t owner_index) { map_.erase({key, owner_index}); }

void IndexMap::Clear() { map_.clear(); }

}  // namespace CoopBossShooter
