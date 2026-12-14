#pragma once

// fix-net-stall-drop-0143 (rows 615 646 690 701): ENet judges its time-outs before it reads the socket. In
// enet_host_service (ENet v1.3.18 protocol.c) each pass runs enet_protocol_send_outgoing_commands with its time-out
// check (enet_protocol_check_timeouts) first and enet_protocol_receive_incoming_commands after it. A round that starts
// late (this thread stood still: a long load, a busy PC) would drop a peer whose acknowledgements are already waiting
// in the socket: on the server every player at once, on a guest the server.
//
// LateRound: before the round's first enet_host_service, a round that began kLateRoundMs or more after the last one
// widens every live peer's time-out by how late it is, so that round reads the socket first; after the round the
// time-outs go back. A peer that really sent nothing keeps its oldest unacknowledged message, so it still leaves at
// the next round (at its limit, plus the one round). Every platform (ENet only); a round on time changes nothing.

#include <enet/enet.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace coop::net {

// ENet's own ENET_TIME_DIFFERENCE (enet/time.h, not in enet.h's public part): the distance between two of its times,
// either order, its clock's wrap taken into account.
inline enet_uint32 enet_time_distance(enet_uint32 a, enet_uint32 b) {
  constexpr enet_uint32 kOverflow = 86400000;  // ENET_TIME_OVERFLOW
  return a - b >= kOverflow ? b - a : a - b;
}

// A round this much later than the one before it counts as late (the network threads' row 544 line uses the same).
inline constexpr enet_uint32 kLateRoundMs = 1000;

// Whether ENet's time-out check would drop the peer at now_ms with its time-outs as they are
// (enet_protocol_check_timeouts, v1.3.18).
inline bool enet_would_time_out(const ENetPeer& peer, enet_uint32 now_ms) {
  if (peer.earliestTimeout != 0 && enet_time_distance(now_ms, peer.earliestTimeout) >= peer.timeoutMaximum) {
    return true;
  }
  ENetListNode* end = const_cast<ENetListNode*>(&peer.sentReliableCommands.sentinel);
  for (ENetListNode* node = end->next; node != end; node = node->next) {
    const auto* command = reinterpret_cast<const ENetOutgoingCommand*>(node);
    const enet_uint32 age = enet_time_distance(now_ms, command->sentTime);
    if (age < command->roundTripTimeout) continue;
    if (age >= peer.timeoutMaximum) return true;
    if (command->sendAttempts > 0 && command->sendAttempts <= 31 &&
        (enet_uint32{1} << (command->sendAttempts - 1)) >= peer.timeoutLimit && age >= peer.timeoutMinimum) {
      return true;
    }
  }
  return false;
}

class LateRound {
 public:
  // Before the round's first enet_host_service (now_ms: enet_time_get()). How late this round began (0: on time).
  enet_uint32 begin(ENetHost* host, enet_uint32 now_ms) {
    widened_.clear();
    const bool first = !started_;
    const enet_uint32 late = first ? 0 : enet_time_distance(now_ms, last_ms_);
    started_ = true;
    last_ms_ = now_ms;
    if (host == nullptr || late < kLateRoundMs) return 0;
    for (std::size_t i = 0; i < host->peerCount; ++i) {
      ENetPeer& peer = host->peers[i];
      if (peer.state == ENET_PEER_STATE_DISCONNECTED || peer.state == ENET_PEER_STATE_ZOMBIE) continue;
      Widened w{&peer, peer.timeoutMinimum, peer.timeoutMaximum, 0, 0, enet_would_time_out(peer, now_ms)};
      w.wide_minimum = add(peer.timeoutMinimum, late);
      w.wide_maximum = add(peer.timeoutMaximum, late);
      peer.timeoutMinimum = w.wide_minimum;
      peer.timeoutMaximum = w.wide_maximum;
      widened_.push_back(w);
    }
    late_ms_ = late;
    return late;
  }

  // After the round's last enet_host_service / enet_host_check_events: the time-outs go back. How many peers the
  // late round alone would have dropped and that are kept, as what came for them in this round was read.
  std::size_t end(enet_uint32 now_ms) {
    std::size_t kept = 0;
    for (const Widened& w : widened_) {
      ENetPeer& peer = *w.peer;
      // A peer ENet reset meanwhile (or set again) keeps what it has now.
      if (peer.timeoutMinimum != w.wide_minimum || peer.timeoutMaximum != w.wide_maximum) continue;
      peer.timeoutMinimum = w.minimum;
      peer.timeoutMaximum = w.maximum;
      if (w.would_drop && peer.state != ENET_PEER_STATE_DISCONNECTED && peer.state != ENET_PEER_STATE_ZOMBIE &&
          !enet_would_time_out(peer, now_ms)) {
        ++kept;
      }
    }
    widened_.clear();
    kept_total_ += kept;
    return kept;
  }

  enet_uint32 last_late_ms() const { return late_ms_; }    // the last late round's lateness
  std::uint64_t kept_total() const { return kept_total_; }  // peers kept by late rounds, all told

 private:
  struct Widened {
    ENetPeer* peer;
    enet_uint32 minimum, maximum;
    enet_uint32 wide_minimum, wide_maximum;
    bool would_drop;
  };
  static enet_uint32 add(enet_uint32 a, enet_uint32 b) {
    return a > std::numeric_limits<enet_uint32>::max() - b ? std::numeric_limits<enet_uint32>::max() : a + b;
  }
  bool started_ = false;
  enet_uint32 last_ms_ = 0;
  enet_uint32 late_ms_ = 0;
  std::uint64_t kept_total_ = 0;
  std::vector<Widened> widened_;
};

}  // namespace coop::net
