// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_map_refresh.h"

#include <algorithm>
#include <utility>

namespace CoopMapRefresh {

void Refresher::Want(std::uint64_t now_ms) {
    std::lock_guard lock(mutex_);
    due_ms_ = now_ms + kDelayMs;  // a later arrival moves it: one refresh after the last
}

void Refresher::Want(std::uint64_t now_ms, std::uint32_t item, std::uint32_t value) {
    std::lock_guard lock(mutex_);
    const auto [it, fresh] = given_.try_emplace(item, value);
    if (!fresh && it->second == value) return;  // (rows 363 / 360: this value was asked for in this window)
    it->second = value;
    due_ms_ = now_ms + kDelayMs;
}

void Refresher::WantNow(std::uint64_t now_ms) {
    std::lock_guard lock(mutex_);
    now_ = true;
    due_ms_ = now_ms + kDelayMs;  // and once more after the setter's usual delay
}

void Refresher::SetInPlay(bool in_play, std::uint64_t now_ms) {
    std::lock_guard lock(mutex_);
    if (in_play_ && !in_play) off_ms_ = now_ms;
    // (back in play after a load, the title, a reload: the game read its copy in again; a new window. A short gap
    // in Link's reading is not one: a gap resetting the count would let a loop blink forever)
    if (!in_play_ && in_play && (now_ms == 0 || off_ms_ == 0 || now_ms < off_ms_ || now_ms - off_ms_ >= kLoadMs)) {
        window_asks_ = 0;
        given_.clear();
        capped_ = capped_said_ = false;
    }
    in_play_ = in_play;
}

bool Refresher::Due(std::uint64_t now_ms) {
    std::lock_guard lock(mutex_);
    if (!in_play_) return false;
    const bool wanted = now_ || (due_ms_ != 0 && now_ms >= due_ms_);
    if (!wanted) return false;
    if (window_asks_ >= kMaxPerWindow) {  // (rows 363 / 360: held back until the game's own next refresh)
        now_ = false, due_ms_ = 0;
        if (!capped_said_) capped_ = capped_said_ = true;
        return false;
    }
    // (the gap holds timed asks only: a put-back's WantNow is asked on this Due, in the same game frame as its
    // setter, row 140; it still counts toward kMaxPerWindow. A held one is never pulled earlier)
    if (!now_ && last_ask_ms_ != 0 && now_ms >= last_ask_ms_ && now_ms - last_ask_ms_ < kMinGapMs) {
        due_ms_ = std::max(due_ms_, last_ask_ms_ + kMinGapMs);
        return false;
    }
    if (now_) {
        now_ = false;  // (its follow-up at due_ms_ stays)
    } else {
        due_ms_ = 0;
    }
    ++window_asks_;
    last_ask_ms_ = now_ms;
    return true;
}

bool Refresher::TakeCapped() {
    std::lock_guard lock(mutex_);
    return std::exchange(capped_, false);
}

int Refresher::WindowAsks() {
    std::lock_guard lock(mutex_);
    return window_asks_;
}

Refresher& TheRefresher() {
    static Refresher refresher;
    return refresher;
}

}  // namespace CoopMapRefresh
