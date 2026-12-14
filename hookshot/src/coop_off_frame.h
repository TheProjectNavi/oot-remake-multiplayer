#pragma once

// Row 292: slow reads that co-op does now and then (this PC's networks, the process's memory) are done here, on a
// thread of their own, never in the frame hook or the host's service loop. A player's host stalled the game's main
// thread ~850 ms every 30 s (Longshot's "sead::MainThread held it 849.6 ms" lines) while the LAN announcement read
// the PC's network adapters (GetAdaptersAddresses) in the frame.
// Off the frame is not enough for every read: a heap walk (HeapSummary) here still froze all of the game's threads
// 80-100 ms each time (fps-spike-0121), so the memory line reads counters only and the heap split is opt-in.
//
// A Slot runs one job at a time. Start never waits for a job: while one still runs it says false and the caller
// keeps what it had (so jobs never pile up behind a slow read). The Slot's end waits for a job still running.
//
// Row 694: a Slot may be called from more than one thread at once. hos_coop_frame runs on both sead::MainThread and
// the Presentation Thread, so CoopWindowBrand's once-a-second Start ran on both at the same edge: both joined the same
// std::thread (MSVC: system_error "no such process", 'hos_coop_frame threw') or one assigned onto a still-joinable
// thread (std::terminate). So Start, Join and the end take a mutex; Start only try_locks it (another caller in Start
// -> false at once: the frame never waits). The job's thread never takes it, so the end's wait cannot deadlock.

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace CoopOffFrame {

class Slot {
public:
    Slot() = default;
    Slot(const Slot&) = delete;
    Slot& operator=(const Slot&) = delete;
    ~Slot() {
        std::lock_guard<std::mutex> lock(mutex_);
        Join();
    }

    // Starts `job` on its own thread; false (and `job` not run) while the last one still runs or no thread starts.
    bool Start(std::function<void()> job) {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock()) return false;   // (another thread is starting one now)
        if (busy_.load(std::memory_order_acquire)) return false;
        Join();   // (the last one is done: its thread ends at once)
        busy_.store(true, std::memory_order_release);
        try {
            thread_ = std::thread([this, job = std::move(job)] {
                try {
                    job();
                } catch (...) {
                }
                busy_.store(false, std::memory_order_release);
            });
        } catch (...) {
            busy_.store(false, std::memory_order_release);
            return false;
        }
        return true;
    }
    bool Busy() const { return busy_.load(std::memory_order_acquire); }

private:
    void Join() {   // (mutex_ held)
        if (thread_.joinable()) thread_.join();
    }
    std::mutex mutex_;
    std::atomic<bool> busy_{false};
    std::thread thread_;
};

}  // namespace CoopOffFrame
