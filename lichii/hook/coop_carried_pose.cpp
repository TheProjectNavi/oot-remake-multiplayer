// SPDX-License-Identifier: GPL-3.0-or-later
//
// lift-anim-0131: our own carried Link's pose on our own screen (coop_carried_pose.h has the rules).

#include "coop_carried_pose.h"

#include <array>
#include <cstring>

#include "common/logging.h"
#include "coop_dbno_body.h"
#include "coop_lift_player.h"
#include "coop_puppet.h"

namespace CoopCarriedPose {

static_assert(kPose == CoopLiftPlayer::kCarriedPose, "our own screen plays the pose the copies play");

namespace {
// Our block in guest memory: the play request (0x30, as the puppets' kPlayAs one), then the command's name.
constexpr std::size_t kPlaySize = 0x30;
constexpr std::size_t kTextAt = kPlaySize;
constexpr std::size_t kTextSize = 0x10;
constexpr std::size_t kBlockSize = kTextAt + kTextSize;
static_assert(kPose.size() < kTextSize);
static_assert(kHeld.size() < kTextSize);
}  // namespace

std::optional<CoopPuppet::Call> Body::Play(CoopPuppet::Guest& guest, std::uint64_t actor, std::uint64_t main_base) {
    // (the lock is held; the block exists) As the downed pose's play (CoopDbno::Body::Crawl::Play): +0 actor, +8 the
    // name, +0x10 slot 0, +0x14 rate 1, +0x18 DefaultMorphFrame -1 (unset), +0x1c ForceFadeInFrame (the game's
    // default fade at rate 1, CoopPuppet::addr::FadeInFrames), +0x20 skip-if-same 0.
    std::array<char, kTextSize> name{};
    std::memcpy(name.data(), kHeld.data(), kHeld.size());  // (carry-fable-6: the stand)
    const std::uint64_t text = block_ + kTextAt;
    std::array<std::uint8_t, kPlaySize> request{};
    const float rate = 1.0f;
    const float unset = -1.0f;
    const float fade_in = CoopPuppet::addr::FadeInFrames(rate);
    const std::int32_t slot = 0;
    std::memcpy(request.data() + 0x00, &actor, 8);
    std::memcpy(request.data() + 0x08, &text, 8);
    std::memcpy(request.data() + 0x10, &slot, 4);
    std::memcpy(request.data() + CoopPuppet::addr::kPlayRate, &rate, 4);
    std::memcpy(request.data() + CoopPuppet::addr::kPlayDefaultMorph, &unset, 4);
    std::memcpy(request.data() + CoopPuppet::addr::kPlayFadeIn, &fade_in, 4);
    if (!guest.Write(text, name.data(), name.size()) || !guest.Write(block_, request.data(), request.size())) {
        return std::nullopt;
    }
    CoopPuppet::Call c;
    c.function = main_base + CoopPuppet::addr::kPlayAs;
    c.x[0] = block_;
    pending_ = Pending::play;
    return c;
}

std::optional<CoopPuppet::Call> Body::Next(CoopPuppet::Guest& guest, bool after_call, std::uint64_t result,
                                           std::uint64_t main_base, bool carried, std::uint64_t actor,
                                           bool other_hold) {
    std::lock_guard lock(mutex_);
    // A new game process (another main): the old block is not its memory; a malloc asked of the old one is dropped.
    if (main_base != 0 && main_base != block_main_) {
        block_main_ = main_base;
        block_ = 0;
        pending_ = Pending::none;
    }
    const Pending was = std::exchange(pending_, Pending::none);
    if (!after_call) {
        tried_ = false;
    } else if (was == Pending::malloc) {
        const std::array<std::uint8_t, kBlockSize> clean{};
        block_ = result != 0 && guest.Write(result, clean.data(), clean.size()) ? result : 0;
        if (block_ == 0) return std::nullopt;  // (no memory: next frame)
    }
    if (main_base == 0 || std::exchange(tried_, true)) {
        return std::nullopt;  // one step a frame
    }
    const bool want = carried && actor != 0 && !other_hold;
    if (want && block_ == 0) {
        tried_ = false;  // the step runs after the malloc's answer
        if (after_call) return std::nullopt;
        CoopPuppet::Call c;
        c.function = main_base + CoopPuppet::addr::kMalloc;
        c.x[0] = kBlockSize;
        pending_ = Pending::malloc;
        return c;
    }
    std::optional<std::string> slot0;
    if (want) {
        if (const auto s = CoopDbno::Body::ReadSlot0(guest, actor)) slot0 = s->name;
    }
    const std::uint64_t held_before = rule_.Held();
    const Rule::Do d = rule_.Frame(carried, actor, other_hold, slot0, kHeld);
    const std::uint64_t held = rule_.Held();
    if (held != held_before) {
        // The controller first (SkipSlotPlay compares it), then the actor: a game thread sees both or the old pair.
        held_controller_.store(held != 0 ? CoopDbno::Body::ReadAsController(guest, held) : 0,
                               std::memory_order_release);
        held_actor_.store(held, std::memory_order_release);
        if (held != 0) {
            skipped_ = 0;
            skip_said_ = false;
            last_seen_ = slot0.value_or("(not read)");
            LOG_INFO(Core, "coop: lift: carried pose: our Link held in '{}' on slot 0 (was '{}')", kHeld, last_seen_);
        }
    } else if (held != 0 && held_controller_.load(std::memory_order_relaxed) == 0) {
        held_controller_.store(CoopDbno::Body::ReadAsController(guest, held), std::memory_order_release);
    }
    switch (d) {
    case Rule::Do::nothing:
        return std::nullopt;
    case Rule::Do::release:
        LOG_INFO(Core, "coop: lift: carried pose: released ({} game plays skipped, {} replays); the game's own plays go on",
                 skipped_, rule_.Replays());
        return std::nullopt;
    case Rule::Do::refused:
        LOG_WARNING(Core, "coop: lift: carried pose: slot 0 never showed '{}' (it shows '{}'): left to the game this carry",
                    kHeld, slot0.value_or("?"));
        return std::nullopt;
    case Rule::Do::flicker:
        LOG_WARNING(Core,
                    "coop: lift: carried pose: the game put '{}' on slot 0 past the skips {} times: left to the game "
                    "this carry (no flashing)",
                    slot0.value_or("?"), kMaxReplays);
        return std::nullopt;
    case Rule::Do::play:
        return Play(guest, held, main_base);
    }
    return std::nullopt;
}

bool Body::SkipPlay(std::uint64_t actor, std::int32_t slot, std::string_view command) {
    if (actor == 0 || slot != 0 || actor != held_actor_.load(std::memory_order_acquire)) {
        return false;  // (every other play: one compare)
    }
    std::lock_guard lock(mutex_);
    if (actor != rule_.Held() || !rule_.Skips(slot, command)) {
        return false;
    }
    ++skipped_;
    if (!std::exchange(skip_said_, true)) {  // (once a carry)
        LOG_INFO(Core, "coop: lift: carried pose: the game's play of '{}' on slot 0 skipped (our Link is held in '{}')",
                 command, kHeld);
    }
    return true;
}

bool Body::SkipSlotPlay(std::uint64_t controller, std::int32_t slot, std::string_view command) {
    if (controller == 0 || slot != 0 || controller != held_controller_.load(std::memory_order_acquire)) {
        return false;
    }
    return SkipPlay(held_actor_.load(std::memory_order_acquire), slot, command);
}

Body& TheBody() {
    static Body body;
    return body;
}

}  // namespace CoopCarriedPose
