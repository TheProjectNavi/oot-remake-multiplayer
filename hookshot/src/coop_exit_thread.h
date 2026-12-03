// SPDX-License-Identifier: GPL-3.0-or-later
// A std::thread for the module's own lifetime (a namespace-scope global): destroyed while still joinable it lets go of
// the thread instead of ending the process.
//
// Why (rc17, crash-age-0130): Longshot ends the game with ExitProcess (host/hos_relaunch.c hos_window_closed_exit) when
// the window is closed. That skips the C runtime's atexit list, so hos_coop_stop (registered there, coop_bridge.c at_exit)
// never runs, and StopModule-style joins never happen. ExitProcess ends every other thread, then unloads this DLL, whose
// static destructors run: a plain std::thread still joinable calls std::terminate -> abort -> fail fast 0xC0000409
// (WER dumps 18224 / 77988 / 74676 on 11-30 and 8 on 11-29: one thread left, ucrtbase abort under the dynamic atexit
// destructor of coop_look_live.cpp's g_worker). Its thread is already gone by then, so letting go of it is all there is
// to do; joining instead could wait under the loader lock if the DLL were ever unloaded with the thread alive.
#pragma once

#include <thread>
#include <utility>

namespace CoopExitThread {

class Thread : public std::thread {
public:
    Thread() noexcept = default;
    template <typename F, typename... Args>
    explicit Thread(F&& f, Args&&... args) : std::thread(std::forward<F>(f), std::forward<Args>(args)...) {}
    Thread(Thread&&) noexcept = default;
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;
    // (as std::thread's: a joinable *this is still the caller's mistake there; only the destructor changes)
    Thread& operator=(Thread&& other) noexcept {
        std::thread::operator=(std::move(other));
        return *this;
    }
    Thread& operator=(std::thread&& other) noexcept {
        std::thread::operator=(std::move(other));
        return *this;
    }
    ~Thread() {
        if (joinable()) {
            detach();
        }
    }
};

}  // namespace CoopExitThread
