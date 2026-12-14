// TEST ONLY delay (server/test_delay.hpp): when each held packet may go on.

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "options.hpp"
#include "test_delay.hpp"

using namespace coop::server;

TEST_CASE("test delay: half the round trip each way without jitter") {
  DelayClock clock(TestDelay{250, 0, 1});
  CHECK(clock.due(0, 1'000'000) == 1'125'000);
  CHECK(clock.due(1, 1'000'000) == 1'125'000);
  CHECK(clock.due(0, 1'010'000) == 1'135'000);
  CHECK(clock.last(0) == 1'135'000);
  CHECK(clock.last(7) == 0);
}

TEST_CASE("test delay: jitter stays in its range and never reorders a lane") {
  DelayClock clock(TestDelay{250, 60, 3});
  std::uint64_t now = 5'000'000;
  std::uint64_t last_a = 0;
  std::uint64_t last_b = 0;
  bool varied = false;
  std::uint64_t first = 0;
  for (int i = 0; i < 2000; ++i) {
    now += 1000 + static_cast<std::uint64_t>(i % 7) * 500;  // 1 to 4 ms apart
    const std::uint64_t a = clock.due(10, now);
    const std::uint64_t b = clock.due(11, now);
    CHECK(a >= last_a);
    CHECK(b >= last_b);
    CHECK(a >= now + 125'000 - 60'000);
    // Later than its own draw only by waiting for the one before it.
    CHECK(a <= (std::max)(now + 125'000 + 60'000, last_a));
    if (i == 0) first = a - now;
    if (a - now != first) varied = true;
    last_a = a;
    last_b = b;
  }
  CHECK(varied);
}

TEST_CASE("test delay: jitter larger than the delay never goes before now") {
  DelayClock clock(TestDelay{0, 40, 9});
  for (std::uint64_t now = 1'000; now < 200'000; now += 1'000) {
    CHECK(clock.due(0, now) >= now);
  }
  clock.forget(0);
  CHECK(clock.last(0) == 0);
}

TEST_CASE("test delay: the queue gives items back in time order, ties in push order") {
  DelayQueue<std::string> queue;
  queue.push(300, "c");
  queue.push(100, "a");
  queue.push(300, "d");
  queue.push(200, "b");
  CHECK(queue.take_due(50).empty());
  CHECK(queue.take_due(200) == std::vector<std::string>{"a", "b"});
  CHECK(queue.size() == 2);
  queue.push(250, "x");
  queue.drop_if([](const std::string& s) { return s == "x"; });
  CHECK(queue.take_due(1000) == std::vector<std::string>{"c", "d"});
  CHECK(queue.size() == 0);
}

TEST_CASE("command line: --test-delay-ms and --test-jitter-ms") {
  std::string error;
  auto none = parse_command_line({}, error);
  REQUIRE(none.has_value());
  CHECK(!none->test_delay.on());

  auto set = parse_command_line({"--test-delay-ms", "250", "--test-jitter-ms", "60"}, error);
  REQUIRE(set.has_value());
  CHECK(set->test_delay.round_trip_ms == 250u);
  CHECK(set->test_delay.jitter_ms == 60u);
  CHECK(set->test_delay.on());

  CHECK(!parse_command_line({"--test-delay-ms"}, error).has_value());
  CHECK(!parse_command_line({"--test-delay-ms", "x"}, error).has_value());
  CHECK(!parse_command_line({"--test-jitter-ms", "10001"}, error).has_value());
  CHECK(!parse_command_line({"--relay", "--test-delay-ms", "100"}, error).has_value());
  CHECK(error.find("not --relay") != std::string::npos);
  CHECK(!parse_command_line({"--join", "1.2.3.4:27510", "--test-jitter-ms", "5"}, error).has_value());
}

TEST_CASE("test loss: about the asked share of unreliable packets is lost, reliable ones never") {
  DelayClock clock(TestDelay{0, 0, 11, 10, 0});
  int passed_unreliable = 0;
  int passed_reliable = 0;
  constexpr int kPackets = 10'000;
  for (int i = 0; i < kPackets; ++i) {
    const std::uint64_t now = 1'000'000 + static_cast<std::uint64_t>(i) * 1000;
    if (clock.pass(3 + static_cast<std::uint64_t>(i % 3), false, now, 200)) ++passed_unreliable;  // channels 3-5
    if (clock.pass(0 + static_cast<std::uint64_t>(i % 3), true, now, 200)) ++passed_reliable;     // channels 0-2
  }
  const int lost = kPackets - passed_unreliable;
  CHECK(lost >= 900);  // 10 % within 1 % of the packets
  CHECK(lost <= 1100);
  CHECK(clock.lost() == static_cast<std::uint64_t>(lost));
  CHECK(passed_reliable == kPackets);
  CHECK(clock.queue_drops() == 0);
}

TEST_CASE("test loss: no loss asked, nothing lost, and the jitter's numbers stay as without loss") {
  DelayClock plain(TestDelay{100, 30, 4});
  DelayClock lossy(TestDelay{100, 30, 4, 50, 0});
  for (std::uint64_t now = 1'000'000; now < 1'200'000; now += 1000) {
    CHECK(plain.pass(0, false, now, 100));
    (void)lossy.pass(0, false, now, 100);
    CHECK(plain.due(0, now) == lossy.due(0, now));
  }
  CHECK(plain.lost() == 0);
  CHECK(lossy.lost() > 0);
}

TEST_CASE("test rate: each packet takes its size's time on the lane's line, in order") {
  DelayClock clock(TestDelay{100, 0, 1, 0, 80});  // 80 kbit/s: 1000 bytes take 100 ms
  CHECK(clock.due(1, 1'000'000, 1000) == 1'000'000 + 100'000 + 50'000);
  CHECK(clock.due(1, 1'000'000, 1000) == 1'000'000 + 200'000 + 50'000);
  CHECK(clock.due(2, 1'000'000, 500) == 1'000'000 + 50'000 + 50'000);  // another lane has its own line
  // Once the line has emptied a packet waits only for itself.
  CHECK(clock.due(1, 2'000'000, 100) == 2'000'000 + 10'000 + 50'000);
  CHECK(clock.due(1, 2'000'000, 0) == 2'000'000 + 10'000 + 50'000);  // a leave or drop has no size: after the lane
  clock.forget(1);
  CHECK(clock.due(1, 2'000'000, 1000) == 2'000'000 + 100'000 + 50'000);
}

TEST_CASE("test rate: a full queue drops unreliable packets only") {
  DelayClock clock(TestDelay{0, 0, 1, 0, 80});
  const std::uint64_t now = 1'000'000;
  int queued = 0;
  while (clock.pass(0, false, now, 1000)) {
    (void)clock.due(0, now, 1000);
    ++queued;
    REQUIRE(queued < 100);
  }
  CHECK(queued == 6);  // 100 ms each: the 7th would wait 600 ms, more than kQueueUs
  CHECK(clock.queue_drops() == 1);
  CHECK(clock.pass(0, true, now, 1000));  // reliable: ENet already took it
  CHECK(clock.pass(0, false, now + 200'000, 1000));  // the line has sent some since
}

TEST_CASE("test loss and rate with jitter: a lane's packets that pass still leave in order") {
  DelayClock clock(TestDelay{150, 60, 21, 20, 256});
  std::uint64_t last = 0;
  int passed = 0;
  for (int i = 0; i < 5000; ++i) {
    const std::uint64_t now = 3'000'000 + static_cast<std::uint64_t>(i) * 2000;
    const std::size_t bytes = 40 + static_cast<std::size_t>((i * 37) % 900);
    const bool reliable = i % 4 == 0;
    if (!clock.pass(5, reliable, now, bytes)) continue;
    const std::uint64_t at = clock.due(5, now, bytes);
    CHECK(at >= last);
    CHECK(at >= now + 75'000 - 60'000);
    last = at;
    ++passed;
  }
  CHECK(passed > 0);
  CHECK(clock.lost() + clock.queue_drops() + static_cast<std::uint64_t>(passed) == 5000u);
}

TEST_CASE("command line: --test-loss-pct and --test-rate-kbps") {
  std::string error;
  auto set = parse_command_line({"--test-loss-pct", "5", "--test-rate-kbps", "256"}, error);
  REQUIRE(set.has_value());
  CHECK(set->test_delay.loss_pct == 5u);
  CHECK(set->test_delay.rate_kbps == 256u);
  CHECK(set->test_delay.round_trip_ms == 0u);
  CHECK(set->test_delay.on());
  auto loss_only = parse_command_line({"--test-loss-pct", "3"}, error);
  REQUIRE(loss_only.has_value());
  CHECK(loss_only->test_delay.on());

  CHECK(!parse_command_line({"--test-loss-pct"}, error).has_value());
  CHECK(!parse_command_line({"--test-loss-pct", "101"}, error).has_value());
  CHECK(!parse_command_line({"--test-rate-kbps", "x"}, error).has_value());
  CHECK(!parse_command_line({"--test-rate-kbps", "1000001"}, error).has_value());
  CHECK(!parse_command_line({"--relay", "--test-loss-pct", "5"}, error).has_value());
  CHECK(error.find("not --relay") != std::string::npos);
  CHECK(!parse_command_line({"--join", "1.2.3.4:27510", "--test-rate-kbps", "64"}, error).has_value());
}
