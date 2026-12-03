// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_pivot.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "coop_brain_state.h"

namespace CoopPivot {

namespace {

float Wrap(float deg) {
    float w = std::fmod(deg + 180.0f, 360.0f);
    if (w < 0.0f) {
        w += 360.0f;
    }
    return w - 180.0f;
}

} // namespace

float YawOfDir(int dir) {
    return Wrap(kStepDeg * static_cast<float>(dir % 8));
}

float Short(float a, float b) {
    return Wrap(b - a);
}

float Turn::At(std::uint64_t now_ms) const {
    if (ms == 0 || now_ms >= start_ms + ms) {
        return to;
    }
    const float t = now_ms <= start_ms ? 0.0f : static_cast<float>(now_ms - start_ms) / static_cast<float>(ms);
    return Wrap(from + Short(from, to) * t);
}

std::optional<Turn> Follower::Look(std::uint64_t now_ms, float yaw, std::optional<int> dir) {
    if (!std::isfinite(yaw)) {
        return std::nullopt;
    }
    if (driving_) {
        last_yaw_ = yaw;
        if (!driving_->Done(now_ms)) {
            return std::nullopt;  // ours moving it
        }
        driving_.reset();  // our writes stop here; still from now on
        still_ms_ = now_ms;
        return std::nullopt;
    }
    if (!last_yaw_ || std::fabs(Short(*last_yaw_, yaw)) > kStillDeg) {
        still_ms_ = 0;  // moving (our player's push, however slowly it starts), or not seen before
    } else if (still_ms_ == 0) {
        still_ms_ = now_ms;
    }
    last_yaw_ = yaw;
    if (!dir || still_ms_ == 0 || now_ms - still_ms_ < kOwnQuietMs) {
        return std::nullopt;
    }
    // Only from a resting place (a multiple of 45 degrees): a floor stopped part way is our player's own hold.
    const float rest = std::round(yaw / 45.0f) * 45.0f;
    if (std::fabs(Short(rest, yaw)) >= kSameDeg) {
        return std::nullopt;
    }
    const float to = YawOfDir(*dir);
    const float apart = std::fabs(Short(yaw, to));
    if (apart < kSameDeg) {
        return std::nullopt;
    }
    Turn t;
    t.from = yaw;
    t.to = to;
    t.start_ms = now_ms;
    t.ms = std::max<std::uint64_t>(300, static_cast<std::uint64_t>(static_cast<float>(kStepMs) * apart / 45.0f));
    driving_ = t;
    return t;
}

int DirOf(int dir) {
    return ((dir % kPushPerLap) + kPushPerLap) % kPushPerLap;
}

std::uint64_t BlackboardOf(const ReadFn& read, std::uint64_t actor) {
    namespace a = CoopBrainState::addr;
    std::uint64_t table = 0, holder = 0, board = 0;
    if (actor == 0 || !read(actor + a::kActorComponents, &table, 8) || table == 0 || !read(table, &holder, 8) ||
        holder == 0 || holder == ~0ull || !read(holder + a::kHolderBlackboard, &board, 8) || board == ~0ull) {
        return 0;
    }
    return board;
}

std::optional<BoardKey> FindKey(const ReadFn& read, std::uint64_t blackboard, std::string_view name, bool is_s32) {
    namespace a = CoopBrainState::addr;
    std::int32_t names = 0, values = 0;
    std::uint64_t names_at = 0, values_at = 0;
    if (blackboard == 0 || name.empty() ||
        !read(blackboard + (is_s32 ? a::kS32NameCount : a::kBoolNameCount), &names, 4) ||
        !read(blackboard + (is_s32 ? a::kS32ValueCount : a::kBoolValueCount), &values, 4) ||
        !read(blackboard + (is_s32 ? a::kS32Names : a::kBoolNames), &names_at, 8) ||
        !read(blackboard + (is_s32 ? a::kS32Values : a::kBoolValues), &values_at, 8) || names <= 0 ||
        names > a::kMaxNames || names_at == 0 || values_at == 0) {
        return std::nullopt;
    }
    std::string text(name.size() + 1, '\1');
    for (std::int32_t i = 0; i < names && i < values; ++i) {
        std::uint64_t at = 0;
        // The name and its end, so a longer key that starts the same is not taken for it.
        if (read(names_at + 8ull * i, &at, 8) && at != 0 && read(at, text.data(), text.size()) &&
            std::string_view(text.data(), name.size()) == name && text.back() == '\0') {
            return BoardKey{names_at + 8ull * i, values_at + (is_s32 ? 4ull : 1ull) * i};
        }
    }
    return std::nullopt;
}

std::string_view ActionName(std::int64_t type) {
    // The attention ActionType enum's names in their order in main (coop_enemy_forms.h).
    static constexpr std::array<std::string_view, 29> kNames{
        "None",       "Talk",          "Awake",          "Lift",       "OpenDoor",       "OpenShutter",
        "OpenTreasureBox", "PickUp",   "Take",           "Sleep",      "Check",          "Buy",
        "Ride",       "PullOut",       "Crawl",          "Grab",       "BringAlong",     "UseBeansHole",
        "Catch",      "PutIn",         "OpenForEvent",   "Rematch",    "Touch",          "GrabSword",
        "OpenChainLock", "BlueFireTarget", "FatalBlow",  "BlueFishTarget", "DiggingHoleTour"};
    return type >= 0 && type < static_cast<std::int64_t>(kNames.size()) ? kNames[static_cast<std::size_t>(type)]
                                                                         : std::string_view("?");
}

int GrabPick(const std::vector<std::int64_t>& types, std::optional<std::uint32_t> action) {
    if (std::find(types.begin(), types.end(), kActionGrab) == types.end()) {
        return kNoGrabNear;
    }
    return action ? static_cast<int>(*action) : -1;
}

void Follower::Reset() {
    last_yaw_.reset();
    still_ms_ = 0;
    driving_.reset();
}

} // namespace CoopPivot
