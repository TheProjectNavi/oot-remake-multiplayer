// SPDX-License-Identifier: GPL-3.0-or-later
// The Squadala window's endpoint: the server thread (coop_ui_ipc.h). Windows: an overlapped named pipe and a stop
// event. Elsewhere: a unix socket, poll() and a wake pipe.
#include "coop_ui_ipc.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace CoopUiIpc {

namespace {

std::atomic<LogFn> g_log{nullptr};

void Log(const std::string& line) {
    if (const LogFn f = g_log.load()) f(line.c_str());
}

// No window after 30 s (owner5b 5a): a Longshot program built without game/mods/squadala starts no window, so the
// endpoint listens for a client that never comes. Said once per server when nothing connected by then; until then
// the server's wait uses WaitMs as its timeout. The server thread alone uses it (made before the thread starts).
class FirstClientWatch {
public:
    void Connected() { connected_ = true; }
    // How long the wait may sleep before Check is due; -1: no limit (a window connected, or it was said).
    int WaitMs() const {
        if (connected_ || said_) return -1;
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                              since_ + std::chrono::seconds(30) - std::chrono::steady_clock::now()).count();
        return left > 0 ? static_cast<int>(left) : 0;
    }
    void Check() {
        if (connected_ || said_ || std::chrono::steady_clock::now() - since_ < std::chrono::seconds(30)) return;
        said_ = true;
        Log("coop: Squadala window: no client after 30 s (system/squadala not in this Longshot?)");
    }

private:
    std::chrono::steady_clock::time_point since_ = std::chrono::steady_clock::now();
    bool connected_ = false;
    bool said_ = false;
};

#ifdef _WIN32

// A pipe this user alone may open (the DACL), made the first instance of its name (no other program got there first),
// and refusing clients from another PC.
struct Pipe {
    HANDLE h = INVALID_HANDLE_VALUE;
    ~Pipe() {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
};

// "D:P(A;;GA;;;<this user's SID>)": the pipe's DACL. Empty when the SID cannot be had (then the pipe's default DACL,
// which already gives a pipe to its creator's user, LocalSystem and the administrators only).
std::wstring UserOnlySddl() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    std::wstring sddl;
    DWORD need = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &need);
    if (need > 0) {
        auto buf = std::make_unique<std::uint8_t[]>(need);
        if (GetTokenInformation(token, TokenUser, buf.get(), need, &need)) {
            LPWSTR sid = nullptr;
            if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.get())->User.Sid, &sid)) {
                sddl = L"D:P(A;;GA;;;" + std::wstring(sid) + L")";
                LocalFree(sid);
            }
        }
    }
    CloseHandle(token);
    return sddl;
}

std::wstring Wide(const std::string& s) {
    return std::wstring(s.begin(), s.end());   // (the name is ASCII: squadala-ui-<digits>-<digits>)
}

class Server {
public:
    Server(MenuCalls menu, std::string name) : session_(std::move(menu), "squadala-ui 1"), name_(std::move(name)) {}
    ~Server() { Stop(); }

    bool Start() {
        stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (stop_ == nullptr) return false;
        path_ = "\\\\.\\pipe\\" + name_;
        if (!MakePipe()) return false;
        thread_ = std::thread([this] { Run(); });
        return true;
    }
    void Stop() {
        if (stop_ != nullptr) SetEvent(stop_);
        if (thread_.joinable()) thread_.join();
        if (stop_ != nullptr) {
            CloseHandle(stop_);
            stop_ = nullptr;
        }
    }
    const std::string& path() const { return path_; }

private:
    bool MakePipe() {
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, FALSE};
        PSECURITY_DESCRIPTOR sd = nullptr;
        const std::wstring sddl = UserOnlySddl();
        if (!sddl.empty() &&
            ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) {
            sa.lpSecurityDescriptor = sd;
        }
        pipe_.h = CreateNamedPipeW(Wide(path_).c_str(),
                                   PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                   PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                                   64 * 1024, 64 * 1024, 0, &sa);
        if (sd != nullptr) LocalFree(sd);
        if (pipe_.h == INVALID_HANDLE_VALUE) {
            Log("coop: Squadala window: the pipe " + path_ + " cannot be made (error " +
                std::to_string(GetLastError()) + "): no window (a sandboxed game may refuse it)");
            return false;
        }
        return true;
    }

    // Waits for a client; false: stopping.
    bool Accept() {
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (ov.hEvent == nullptr) return false;
        bool ok = false;
        if (ConnectNamedPipe(pipe_.h, &ov)) {
            ok = true;
        } else {
            const DWORD e = GetLastError();
            if (e == ERROR_PIPE_CONNECTED) {
                ok = true;
            } else if (e == ERROR_IO_PENDING) {
                HANDLE w[2] = {stop_, ov.hEvent};
                DWORD r = WAIT_TIMEOUT;
                for (;;) {
                    const int ms = first_.WaitMs();
                    r = WaitForMultipleObjects(2, w, FALSE, ms < 0 ? INFINITE : static_cast<DWORD>(ms));
                    if (r != WAIT_TIMEOUT) break;
                    first_.Check();
                }
                if (r == WAIT_OBJECT_0 + 1) {
                    DWORD n = 0;
                    ok = GetOverlappedResult(pipe_.h, &ov, &n, FALSE) != 0;
                } else {
                    CancelIoEx(pipe_.h, &ov);
                    DWORD n = 0;
                    GetOverlappedResult(pipe_.h, &ov, &n, TRUE);
                }
            }
        }
        CloseHandle(ov.hEvent);
        return ok;
    }

    void Serve() {
        first_.Connected();
        Log("coop: Squadala window: connected (" + path_ + ")");
        FrameReader reader;
        OVERLAPPED rov{}, wov{};
        rov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        wov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        char rbuf[16 * 1024];
        std::string wbuf;   // the frame being written
        bool reading = false, writing = false, alive = rov.hEvent != nullptr && wov.hEvent != nullptr;
        ULONGLONG last_tick = 0;
        while (alive && WaitForSingleObject(stop_, 0) != WAIT_OBJECT_0) {
            if (!reading) {
                ResetEvent(rov.hEvent);
                DWORD n = 0;
                if (ReadFile(pipe_.h, rbuf, sizeof rbuf, &n, &rov)) {
                    SetEvent(rov.hEvent);   // (done at once: taken below)
                } else if (GetLastError() != ERROR_IO_PENDING) {
                    break;
                }
                reading = true;
            }
            if (!writing && !session_.out().Empty()) {
                wbuf = session_.out().Pop();
                ResetEvent(wov.hEvent);
                if (!WriteFile(pipe_.h, wbuf.data(), static_cast<DWORD>(wbuf.size()), nullptr, &wov) &&
                    GetLastError() != ERROR_IO_PENDING) {
                    break;
                }
                writing = true;
            }
            HANDLE w[3] = {stop_, rov.hEvent, wov.hEvent};
            const DWORD r = WaitForMultipleObjects(writing ? 3 : 2, w, FALSE, kTickMs);
            if (r == WAIT_OBJECT_0) break;
            if (r == WAIT_OBJECT_0 + 1) {
                DWORD n = 0;
                if (!GetOverlappedResult(pipe_.h, &rov, &n, FALSE)) break;   // (the mod went)
                reading = false;
                if (!reader.Feed(rbuf, n)) {
                    Log("coop: Squadala window: a frame over 60000 bytes; the connection is closed");
                    break;
                }
                bool bad = false;
                while (auto f = reader.Next()) {
                    if (!session_.Receive(*f)) {
                        bad = true;
                        break;
                    }
                }
                if (bad || reader.failed()) {
                    Log("coop: Squadala window: a frame that is no JSON object; the connection is closed");
                    break;
                }
            } else if (r == WAIT_OBJECT_0 + 2) {
                DWORD n = 0;
                if (!GetOverlappedResult(pipe_.h, &wov, &n, FALSE)) break;
                writing = false;
            }
            const ULONGLONG now = GetTickCount64();
            if (now - last_tick >= static_cast<ULONGLONG>(kTickMs)) {
                last_tick = now;
                session_.Tick();
            }
        }
        if (reading || writing) {
            CancelIoEx(pipe_.h, nullptr);
            DWORD n = 0;
            if (reading) GetOverlappedResult(pipe_.h, &rov, &n, TRUE);
            if (writing) GetOverlappedResult(pipe_.h, &wov, &n, TRUE);
        }
        if (rov.hEvent != nullptr) CloseHandle(rov.hEvent);
        if (wov.hEvent != nullptr) CloseHandle(wov.hEvent);
        session_.Close();
        DisconnectNamedPipe(pipe_.h);
        Log("coop: Squadala window: disconnected");
    }

    void Run() {
        while (WaitForSingleObject(stop_, 0) != WAIT_OBJECT_0) {
            if (!Accept()) {
                if (WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0) break;
                DisconnectNamedPipe(pipe_.h);   // (a client that came and went before the accept: listen again)
                continue;
            }
            Serve();
        }
    }

    Session session_;
    std::string name_, path_;
    Pipe pipe_;
    HANDLE stop_ = nullptr;
    FirstClientWatch first_;
    std::thread thread_;
};

#else

class Server {
public:
    Server(MenuCalls menu, std::string name) : session_(std::move(menu), "squadala-ui 1"), name_(std::move(name)) {}
    ~Server() { Stop(); }

    bool Start() {
        if (pipe(wake_) != 0) return false;
        for (const int fd : wake_) fcntl(fd, F_SETFD, FD_CLOEXEC);
        fcntl(wake_[0], F_SETFL, O_NONBLOCK);
        for (const std::string& dir : SocketDirs(std::getenv("XDG_RUNTIME_DIR"), std::getenv("TMPDIR"))) {
            if (Listen(dir + "/" + name_)) {
                thread_ = std::thread([this] { Run(); });
                return true;
            }
        }
        Log("coop: Squadala window: no folder takes the socket " + name_ + " (" + std::strerror(errno) +
            "): no window");
        return false;
    }
    void Stop() {
        stopping_ = true;
        if (wake_[1] >= 0) {
            const char b = 1;
            [[maybe_unused]] const auto n = write(wake_[1], &b, 1);
        }
        if (thread_.joinable()) thread_.join();
        if (listen_ >= 0) {
            close(listen_);
            listen_ = -1;
            unlink(path_.c_str());
        }
        for (int& fd : wake_) {
            if (fd >= 0) close(fd);
            fd = -1;
        }
    }
    const std::string& path() const { return path_; }

private:
    bool Listen(const std::string& path) {
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        if (path.size() >= sizeof a.sun_path) return false;
        std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
        const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return false;
        unlink(path.c_str());   // (a dead game's socket of the same pid)
        const mode_t old = umask(0177);   // (made 0600: this user alone)
        const int b = bind(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a);
        umask(old);
        if (b != 0 || chmod(path.c_str(), 0600) != 0 || listen(fd, 1) != 0) {
            const int e = errno;
            close(fd);
            if (b == 0) unlink(path.c_str());
            errno = e;
            return false;
        }
        listen_ = fd;
        path_ = path;
        return true;
    }

    bool Woken() {
        char b[16];
        return read(wake_[0], b, sizeof b) > 0;
    }

    void Serve(int fd) {
        first_.Connected();
        Log("coop: Squadala window: connected (" + path_ + ")");
        fcntl(fd, F_SETFL, O_NONBLOCK);
        FrameReader reader;
        std::string wbuf;
        std::size_t wat = 0;
        auto last = std::chrono::steady_clock::now() - std::chrono::milliseconds(kTickMs);
        for (;;) {
            if (wat >= wbuf.size() && !session_.out().Empty()) {
                wbuf = session_.out().Pop();
                wat = 0;
            }
            pollfd p[2] = {{wake_[0], POLLIN, 0}, {fd, static_cast<short>(POLLIN | (wat < wbuf.size() ? POLLOUT : 0)), 0}};
            const int r = poll(p, 2, kTickMs);
            if (r < 0 && errno != EINTR) break;
            if (r > 0 && (p[0].revents & POLLIN) != 0 && Woken()) break;
            if (r > 0 && (p[1].revents & (POLLERR | POLLNVAL)) != 0) break;
            if (r > 0 && (p[1].revents & (POLLIN | POLLHUP)) != 0) {
                char buf[16 * 1024];
                const ssize_t n = recv(fd, buf, sizeof buf, 0);
                if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) break;   // (the mod went)
                if (n > 0) {
                    if (!reader.Feed(buf, static_cast<std::size_t>(n))) {
                        Log("coop: Squadala window: a frame over 60000 bytes; the connection is closed");
                        break;
                    }
                    bool bad = false;
                    while (auto f = reader.Next()) {
                        if (!session_.Receive(*f)) {
                            bad = true;
                            break;
                        }
                    }
                    if (bad || reader.failed()) {
                        Log("coop: Squadala window: a frame that is no JSON object; the connection is closed");
                        break;
                    }
                }
            }
            if (r > 0 && (p[1].revents & POLLOUT) != 0 && wat < wbuf.size()) {
                const ssize_t n = send(fd, wbuf.data() + wat, wbuf.size() - wat, MSG_NOSIGNAL);
                if (n < 0 && errno != EAGAIN && errno != EINTR) break;
                if (n > 0) wat += static_cast<std::size_t>(n);
            }
            const auto now = std::chrono::steady_clock::now();
            if (now - last >= std::chrono::milliseconds(kTickMs)) {
                last = now;
                session_.Tick();
            }
        }
        close(fd);
        session_.Close();
        Log("coop: Squadala window: disconnected");
    }

    void Run() {
        for (;;) {
            pollfd p[2] = {{wake_[0], POLLIN, 0}, {listen_, POLLIN, 0}};
            const int r = poll(p, 2, first_.WaitMs());
            if (r < 0 && errno == EINTR) continue;
            if (r == 0) {   // (the first client's wait only)
                first_.Check();
                continue;
            }
            if (r < 0 || (p[0].revents & POLLIN) != 0) break;
            if ((p[1].revents & POLLIN) != 0) {
                const int fd = accept4(listen_, nullptr, nullptr, SOCK_CLOEXEC);
                if (fd >= 0) Serve(fd);
                if (stopping_) break;   // (stopped while serving: Serve took the wake byte)
            }
        }
    }

    Session session_;
    std::string name_, path_;
    int listen_ = -1;
    int wake_[2] = {-1, -1};
    std::atomic<bool> stopping_{false};
    FirstClientWatch first_;
    std::thread thread_;
};

#endif

std::mutex g_mutex;
std::unique_ptr<Server> g_server;

}  // namespace

void SetLog(LogFn log) {
    g_log = log;
}

bool StartServerAt(MenuCalls menu, const std::string& name) {
    std::lock_guard lock(g_mutex);
    if (g_server) return true;
    auto s = std::make_unique<Server>(std::move(menu), name);
    if (!s->Start()) return false;
    Log("coop: Squadala window: listening at " + s->path());
    g_server = std::move(s);
    return true;
}

bool StartServer(MenuCalls menu) {
#ifdef _WIN32
    const auto pid = static_cast<std::uint32_t>(GetCurrentProcessId());
#else
    const auto pid = static_cast<std::uint32_t>(getpid());
#endif
    return StartServerAt(std::move(menu), EndpointName(pid));
}

std::string ServingAt() {
    std::lock_guard lock(g_mutex);
    return g_server ? g_server->path() : std::string();
}

void StopServer() {
    std::unique_ptr<Server> s;
    {
        std::lock_guard lock(g_mutex);
        s = std::move(g_server);
    }
    s.reset();   // (joins the thread, outside the lock)
}

}  // namespace CoopUiIpc
