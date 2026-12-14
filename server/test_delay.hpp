#pragma once

// TEST ONLY: a bad connection made inside coop_server (--test-delay-ms,
// --test-jitter-ms, --test-loss-pct, --test-rate-kbps; refused unless
// OOT_COOP_TEST=1). Hookshot and Longshot
// games cannot go through tools/netsim/netsim.py the way the emulator runs
// do, so the server itself holds each packet before handing it on: what a
// player sends waits before the session sees it, and what the session sends
// waits before ENet gets it. The same rules as netsim.py: the round trip is
// split half each way, every packet gets +- up to the jitter on top, and one
// connection's packets in one direction keep their order (as on one route),
// so reliable stays reliable and in order. Loss and a full rate queue drop
// only packets of the unreliable channels (3-5, docs/protocol.md): ENet
// already took a reliable one, and nothing above it would send it again.
// The rate is each connection's line each way, as netsim.py's --rate: a
// packet leaves when the ones before it on its lane have gone out, so the
// cap never reorders a lane. Never in a kit's start-server.

#include <cstddef>
#include <cstdint>
#include <map>
#include <random>
#include <utility>
#include <vector>

namespace coop::server {

struct TestDelay {
  std::uint32_t round_trip_ms = 0;  // added round trip: half each way
  std::uint32_t jitter_ms = 0;      // each packet +- up to this, each way
  std::uint64_t seed = 1;           // the jitter's random numbers
  std::uint32_t loss_pct = 0;       // unreliable packets lost, each way (0-100)
  std::uint32_t rate_kbps = 0;      // each lane's speed in kbit/s (0: no limit)
  bool on() const { return round_trip_ms != 0 || jitter_ms != 0 || loss_pct != 0 || rate_kbps != 0; }
};

// When each packet may go on. A lane is one connection in one direction;
// due() never gives a lane a time before the one it gave last, so a lane's
// packets leave in the order they came.
class DelayClock {
 public:
  // With a rate: the most an unreliable packet waits for the line before it is
  // dropped instead (netsim.py's default --queue).
  static constexpr std::uint64_t kQueueUs = 500'000;

  explicit DelayClock(TestDelay config)
      : config_(config), random_(config.seed), loss_random_(config.seed ^ 0x9e3779b97f4a7c15ull) {}

  // Whether a packet of `bytes` entering `lane` at `now_us` gets through:
  // false for a lost one (loss_pct) or one the rate's queue has no room for
  // (kQueueUs), only ever for an unreliable one. Call before due().
  bool pass(std::uint64_t lane, bool reliable, std::uint64_t now_us, std::size_t bytes);

  // The time (in the server's microseconds) a packet entering `lane` at
  // `now_us` may leave.
  // `bytes` takes its time on the lane's line when there is a rate.
  std::uint64_t due(std::uint64_t lane, std::uint64_t now_us, std::size_t bytes = 0);
  // The latest time a lane has handed out (0: none), for an event that
  // must come after everything queued on it.
  std::uint64_t last(std::uint64_t lane) const;
  void forget(std::uint64_t lane) {
    last_.erase(lane);
    free_.erase(lane);
  }

  std::uint64_t lost() const { return lost_; }                // dropped by loss_pct
  std::uint64_t queue_drops() const { return queue_drops_; }  // dropped by a full rate queue

 private:
  TestDelay config_;
  std::mt19937_64 random_;
  std::mt19937_64 loss_random_;  // its own, so a loss leaves the jitter's numbers as they were
  std::map<std::uint64_t, std::uint64_t> last_;
  std::map<std::uint64_t, std::uint64_t> free_;  // with a rate: when the lane's line has sent all it holds
  std::uint64_t lost_ = 0;
  std::uint64_t queue_drops_ = 0;
};

// Items held until their time, then given back in time order (and in the
// order they were put in for the same time).
template <typename T>
class DelayQueue {
 public:
  void push(std::uint64_t due_us, T item) { items_.emplace(Key{due_us, next_++}, std::move(item)); }

  std::vector<T> take_due(std::uint64_t now_us) {
    std::vector<T> out;
    auto it = items_.begin();
    while (it != items_.end() && it->first.due_us <= now_us) {
      out.push_back(std::move(it->second));
      it = items_.erase(it);
    }
    return out;
  }

  template <typename Pred>
  void drop_if(Pred pred) {
    std::erase_if(items_, [&](const auto& entry) { return pred(entry.second); });
  }

  std::size_t size() const { return items_.size(); }

 private:
  struct Key {
    std::uint64_t due_us;
    std::uint64_t order;
    bool operator<(const Key& o) const { return due_us != o.due_us ? due_us < o.due_us : order < o.order; }
  };
  std::map<Key, T> items_;
  std::uint64_t next_ = 0;
};

}  // namespace coop::server
