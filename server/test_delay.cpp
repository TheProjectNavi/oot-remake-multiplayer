#include "test_delay.hpp"

#include <algorithm>

namespace coop::server {

bool DelayClock::pass(std::uint64_t lane, bool reliable, std::uint64_t now_us, std::size_t bytes) {
  if (reliable) return true;
  if (config_.loss_pct != 0 &&
      std::uniform_int_distribution<std::uint32_t>(0, 99)(loss_random_) < config_.loss_pct) {
    ++lost_;
    return false;
  }
  if (config_.rate_kbps != 0 && bytes != 0) {
    auto it = free_.find(lane);
    if (it != free_.end() && it->second > now_us + kQueueUs) {
      ++queue_drops_;
      return false;
    }
  }
  return true;
}

std::uint64_t DelayClock::due(std::uint64_t lane, std::uint64_t now_us, std::size_t bytes) {
  // With a rate: the packet leaves the line once all before it and itself are sent.
  if (config_.rate_kbps != 0 && bytes != 0) {
    std::uint64_t& free = free_[lane];
    free = (std::max)(free, now_us) + static_cast<std::uint64_t>(bytes) * 8'000 / config_.rate_kbps;
    now_us = free;
  }
  // Half the round trip each way, in microseconds, then +- the jitter.
  std::int64_t wait = std::int64_t{config_.round_trip_ms} * 500;
  if (config_.jitter_ms != 0) {
    const std::int64_t j = std::int64_t{config_.jitter_ms} * 1000;
    wait += std::uniform_int_distribution<std::int64_t>(-j, j)(random_);
  }
  std::uint64_t at = now_us + static_cast<std::uint64_t>((std::max<std::int64_t>)(wait, 0));
  std::uint64_t& last = last_[lane];
  at = (std::max)(at, last);  // jitter alone never reorders a lane
  last = at;
  return at;
}

std::uint64_t DelayClock::last(std::uint64_t lane) const {
  auto it = last_.find(lane);
  return it == last_.end() ? 0 : it->second;
}

}  // namespace coop::server
