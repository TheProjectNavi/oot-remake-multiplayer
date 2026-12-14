// SPDX-License-Identifier: GPL-3.0-or-later
// Squadala!'s Discord status: the pipe (Windows) or Unix socket (Linux) to the Discord client and the thread that owns
// it (coop_discord_rpc.h). Longshot v3.2.0's host/discord_rpc.c transport as our patch 0026 left it, in the module.
#include "coop_discord_rpc.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>

#include "common/logging.h"
#include "coop_pause_files.h"
#include "coop_runtime.h"
#include "coop_window_brand.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdlib>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace CoopDiscordRpc {

namespace {

std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

std::atomic<bool> g_stop{false};
std::mutex g_mutex;   // (g_wake's, and Start / Stop's)
std::condition_variable g_wake;
std::thread g_thread;

// ---- the local connection: a named pipe on Windows, a Unix socket elsewhere ----
#ifdef _WIN32
using Ipc = HANDLE;
const Ipc kNone = INVALID_HANDLE_VALUE;
Ipc Connect(int i) {
    char name[48];
    std::snprintf(name, sizeof name, "\\\\.\\pipe\\discord-ipc-%d", i);
    // (identification only: another program that made a pipe of this name cannot act as this one)
    return CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
}
void Close(Ipc p) {
    CloseHandle(p);
}
bool Write(Ipc p, const std::string& d) {
    DWORD done = 0;
    return WriteFile(p, d.data(), static_cast<DWORD>(d.size()), &done, nullptr) && done == d.size();
}
// bytes read into out (0: none came before the deadline or Stop), -1 broken
int Read(Ipc p, char* out, std::size_t n, std::uint64_t deadline) {
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(p, nullptr, 0, nullptr, &avail, nullptr)) return -1;
        if (avail) {
            DWORD got = 0;
            if (!ReadFile(p, out, static_cast<DWORD>(n < avail ? n : avail), &got, nullptr)) return -1;
            return static_cast<int>(got);
        }
        if (NowMs() >= deadline || g_stop.load()) return 0;
        Sleep(10);
    }
}
unsigned long ProcessId() {
    return GetCurrentProcessId();
}
std::string ExeFileName() {
    wchar_t path[32768];
    const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (!n || n >= std::size(path)) return {};
    return CoopFiles::Utf8Path(std::filesystem::path(std::wstring(path, n)).filename());
}
#else
using Ipc = int;
const Ipc kNone = -1;
Ipc Connect(int i) {
    // (the folders of design-longshot4-install I5's list, Longshot 4's game/mods/discord/mod.toml:13-21: Discord's own,
    // Flatpak's and Snap's, under XDG_RUNTIME_DIR, TMPDIR and /tmp)
    const char* bases[] = {std::getenv("XDG_RUNTIME_DIR"), std::getenv("TMPDIR"), "/tmp"};
    const char* subs[] = {"", "app/com.discordapp.Discord/", "snap.discord/"};
    for (const char* base : bases) {
        if (!base || !*base) continue;
        for (const char* sub : subs) {
            sockaddr_un a{};
            a.sun_family = AF_UNIX;
            const int n = std::snprintf(a.sun_path, sizeof a.sun_path, "%s/%sdiscord-ipc-%d", base, sub, i);
            if (n <= 0 || static_cast<std::size_t>(n) >= sizeof a.sun_path) continue;
            const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (fd < 0) return kNone;
            if (!connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a)) return fd;
            close(fd);
        }
    }
    return kNone;
}
void Close(Ipc p) {
    close(p);
}
bool Write(Ipc p, const std::string& d) {
    const char* c = d.data();
    std::size_t n = d.size();
    while (n) {
        const ssize_t w = send(p, c, n, MSG_NOSIGNAL);
        if (w <= 0) return false;
        c += w, n -= static_cast<std::size_t>(w);
    }
    return true;
}
int Read(Ipc p, char* out, std::size_t n, std::uint64_t deadline) {
    for (;;) {
        const std::uint64_t t = NowMs();
        if (t >= deadline || g_stop.load()) return 0;
        pollfd f{p, POLLIN, 0};
        const std::uint64_t left = deadline - t;
        const int r = poll(&f, 1, static_cast<int>(left < 100 ? left : 100));   // (100 ms slices: Stop is not kept waiting)
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (!r) continue;
        const ssize_t got = recv(p, out, n, 0);
        return got > 0 ? static_cast<int>(got) : -1;
    }
}
unsigned long ProcessId() {
    return static_cast<unsigned long>(getpid());
}
std::string ExeFileName() {
    std::error_code ec;
    const auto p = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : p.filename().string();
}
#endif

// ---- frames ----
// The next frame that is not a Ping (echoed as a Pong) within ms: 1 got one, 0 none came, -1 broken (a Close too).
int ReadFrame(Ipc p, FrameReader& reader, FrameReader::Frame& out, unsigned ms) {
    const std::uint64_t deadline = NowMs() + ms;
    for (;;) {
        while (auto f = reader.Next()) {
            if (f->op == kPing) {
                if (!Write(p, EncodeFrame(kPong, f->json))) return -1;
                continue;
            }
            if (f->op == kClose) return -1;
            out = std::move(*f);
            return 1;
        }
        char tmp[512];
        const int n = Read(p, tmp, sizeof tmp, deadline);
        if (n < 0) return -1;
        if (n == 0) return 0;
        if (!reader.Feed(std::string_view(tmp, static_cast<std::size_t>(n)))) return -1;
    }
}

struct Connection {
    Ipc ipc = kNone;
    FrameReader reader;
};

bool ConnectClient(Connection& c) {
    for (int i = 0; i < 10 && !g_stop.load(); i++) {
        const Ipc p = Connect(i);
        if (p == kNone) continue;
        FrameReader reader;
        FrameReader::Frame answer;
        if (Write(p, EncodeFrame(kHandshake, HandshakeJson(kAppId))) && ReadFrame(p, reader, answer, 2000) == 1 &&
            answer.op == kFrame) {
            c.ipc = p;
            c.reader = std::move(reader);
            return true;
        }
        Close(p);
    }
    return false;
}

void Drop(Connection& c) {
    if (c.ipc != kNone) Close(c.ipc);
    c.ipc = kNone;
    c.reader = FrameReader{};
}

// The activity sent and its answer read: false when the connection broke.
bool SendActivity(Connection& c, const Settings& s, const std::string& title, const std::string& line,
                  long long started) {
    static unsigned nonce;
    if (!Write(c.ipc, EncodeFrame(kFrame, ActivityJson(s, title, line, started, ++nonce, ProcessId())))) return false;
    FrameReader::Frame answer;
    const int r = ReadFrame(c.ipc, c.reader, answer, 2000);
    static bool said;
    if (r == 1 && !said) {   // (Discord's answer, once: an ERROR event says why it took no status)
        said = true;
        if (answer.json.find("\"evt\":\"ERROR\"") != std::string::npos) {
            LOG_WARNING(Core, "coop: discord: the status was refused: {}", answer.json.substr(0, 300));
        } else {
            LOG_INFO(Core, "coop: discord: Squadala! status set");
        }
    }
    return r >= 0;
}

// The module's line; "" when there is none or it threw (nothing thrown leaves this thread).
std::string Line(LineFn line_fn) {
    try {
        return line_fn ? line_fn() : std::string();
    } catch (...) {
        return {};
    }
}

Settings ReadNow() {
    return ReadSettings(CoopFiles::ReadText(CoopFiles::CoopIni()));
}

void Run(LineFn line_fn) {
    const long long started = static_cast<long long>(std::time(nullptr));
    const std::string title = CoopWindowBrand::TitleOf(CoopRuntime::GameDir());
    Connection c;
    Settings s = ReadNow();
    std::string line = Line(line_fn);
    Clock clock;
    std::uint64_t reread_at = NowMs() + kReadSettingsEveryMs, look_at = NowMs() + kLookEveryMs;
    bool said_no_client = false, said_off = false;
    while (!g_stop.load()) {
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait_for(lock, std::chrono::milliseconds(500), [] { return g_stop.load(); });
        }
        if (g_stop.load()) break;
        clock.now = NowMs();
        if (clock.now >= reread_at) {   // (discord_status= or a word typed into coop.ini while the game runs)
            const Settings now = ReadNow();
            if (!(now == s)) s = now, clock.changed = true;
            reread_at = clock.now + kReadSettingsEveryMs;
        }
        if (clock.now >= look_at) {
            std::string now = Line(line_fn);
            if (now != line) line = std::move(now), clock.changed = true;
            look_at = clock.now + kLookEveryMs;
        }
        if (!s.on) {   // (coop.ini discord_status = 0: no connection, so Discord clears the status)
            if (c.ipc != kNone) Drop(c);
            clock.connected = false;
            if (!said_off) LOG_INFO(Core, "coop: discord: the status is off (coop.ini discord_status = 0)");
            said_off = true;
            continue;
        }
        said_off = false;
        switch (Next(s, clock)) {
        case Step::kIdle:
            break;
        case Step::kConnect:
            if (ConnectClient(c)) {
                LOG_INFO(Core, "coop: discord: connected (the Navi application {})", kAppId);
                clock.connected = true, clock.send_at = 0, clock.changed = true, said_no_client = false;
            } else {
                clock.retry_at = NowMs() + kRetryEveryMs;
                if (!said_no_client) LOG_INFO(Core, "coop: discord: no Discord client is running; trying again every 15 s");
                said_no_client = true;
            }
            break;
        case Step::kSend:
            if (SendActivity(c, s, title, line, started)) {
                clock.send_at = NowMs() + kSendEveryMs, clock.changed = false;
            } else {
                LOG_INFO(Core, "coop: discord: the connection broke; connecting again in 15 s");
                Drop(c);
                clock.connected = false, clock.retry_at = NowMs() + kRetryEveryMs;
            }
            break;
        }
    }
    Drop(c);   // (Discord clears the status when the pipe closes)
}

// The thread: nothing thrown ends the game (a std::thread that throws terminates the process).
void RunGuarded(LineFn line_fn) {
    try {
        Run(line_fn);
    } catch (...) {
        LOG_WARNING(Core, "coop: discord: the status thread stopped on an error; no Discord status this run");
    }
}

}  // namespace

void Start(LineFn line) {
    std::lock_guard lock(g_mutex);
    if (g_thread.joinable()) return;
    if (const std::string exe = ExeFileName(); !IsLongshot4Game(exe)) {   // (v3: patch 0026's host sends it)
        LOG_INFO(Core, "coop: discord: {} is not a Longshot 4 game: its own host sends the status", exe);
        return;
    }
    if (CoopFiles::Env("HOS_DISCORD") == "0") {   // (as v3's host/discord_rpc.c: HOS_DISCORD=0, no thread at all)
        LOG_INFO(Core, "coop: discord: HOS_DISCORD=0: no Discord status");
        return;
    }
    g_stop = false;
    try {
        g_thread = std::thread(RunGuarded, line);
    } catch (...) {
        LOG_WARNING(Core, "coop: discord: cannot start the status thread");
    }
}

void Stop() {
    std::thread t;
    {
        std::lock_guard lock(g_mutex);
        if (!g_thread.joinable()) return;
        g_stop = true;
        t = std::move(g_thread);
    }
    g_wake.notify_all();
    t.join();   // (before the module is unloaded: the thread runs the module's code; at most ~100 ms, a read's slice)
}

}  // namespace CoopDiscordRpc
