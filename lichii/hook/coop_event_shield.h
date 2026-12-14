// design-pause-run-v2 phase 1, rule 1: while our Link is held by an event and the world runs on (the event run's gate
// is live: Hookshot's patch 0067 wraps, hookshot/src/coop_event_run_module.cpp), he cannot be hurt or pushed, from the
// first frame the event holds him to the frame it lets go + kTailMs (a hit already in flight does not land on the
// release). The shield is the downed system's own: the game's no-reaction invincibility key (coop_dbno_body.h
// "Shield", Crawl::Wanted::shielded), one writer for both reasons. Header only: the emulator builds lichii/hook
// without hookshot/src; there GateLive() stays false and nothing changes.
//
// Also the frame's event word for the module's kept latch (coop_event_run.h KeptLatch): NoteEventRunning.
#pragma once

#include <atomic>
#include <cstdint>

namespace CoopEventShield {

inline constexpr std::uint64_t kTailMs = 500;

// The event run's gate answered in this process (its wrap ran with the option in force): set by the module.
inline std::atomic<bool>& GateLive() {
    static std::atomic<bool> live{false};
    return live;
}
// The game's event word this frame (PlayerReading::event_running), for the module's kept latch.
inline std::atomic<bool>& EventRunning() {
    static std::atomic<bool> running{false};
    return running;
}
inline void NoteEventRunning(bool running) { EventRunning().store(running, std::memory_order_relaxed); }

// The shield is on now (the dbno frame's want, for the module's log line).
inline std::atomic<bool>& ShieldOn() {
    static std::atomic<bool> on{false};
    return on;
}

// The pure rule: in force (the host's option, a session), the gate live, our Link held by an event of ours.
constexpr bool LinkShielded(bool in_force, bool gate_live, bool our_link_in_event) {
    return in_force && gate_live && our_link_in_event;
}

// The tail: on while held, and kTailMs after the last held frame. One caller (the dbno frame).
class Tail {
public:
    bool Frame(bool held, std::uint64_t now_ms) {
        if (held) last_ms_ = now_ms, any_ = true;
        return held || (any_ && now_ms - last_ms_ < kTailMs);
    }

private:
    std::uint64_t last_ms_ = 0;
    bool any_ = false;
};

}  // namespace CoopEventShield
