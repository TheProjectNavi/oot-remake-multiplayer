#include "coop_camera.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace CoopCamera {
namespace {

std::atomic<bool> g_wanted{false};       // the hook: name tags while Ocarina runs with co-op on
std::atomic<bool> g_tool_wanted{false};  // the play-test bridge's `move` (coop_playtest.cpp)
std::atomic<bool> g_label_wanted{false}; // the mods' labels (hookshot coop_mod_labels.h), solo too
std::mutex g_mutex;
std::optional<Frame> g_pending;  // the frame the renderer is drawing
std::optional<Frame> g_latest;   // the last finished one

// Forgets the camera once neither side wants it, so a stale one is never steered or drawn by.
void Turned(std::atomic<bool>& mine, bool wanted) {
    if (mine.exchange(wanted) && !wanted && !g_wanted.load() && !g_tool_wanted.load() && !g_label_wanted.load()) {
        std::lock_guard lock(g_mutex);
        g_pending.reset();
        g_latest.reset();
    }
}

} // namespace

void SetWanted(bool wanted) {
    Turned(g_wanted, wanted);
}

void SetToolWanted(bool wanted) {
    Turned(g_tool_wanted, wanted);
}

void SetLabelWanted(bool wanted) {
    Turned(g_label_wanted, wanted);
}

bool Wanted() {
    return g_wanted.load(std::memory_order_relaxed) || g_tool_wanted.load(std::memory_order_relaxed) ||
           g_label_wanted.load(std::memory_order_relaxed);
}

bool Better(std::uint64_t frame, float width, float height) {
    std::lock_guard lock(g_mutex);
    return !g_pending || g_pending->frame != frame ||
           width * height > g_pending->width * g_pending->height;
}

void Publish(std::uint64_t frame, const float* clip_from_world, float width, float height,
             bool y_down) {
    Frame f;
    std::copy_n(clip_from_world, 16, f.clip_from_world.begin());
    f.width = width;
    f.height = height;
    f.y_down = y_down;
    f.frame = frame;
    f.at = std::chrono::steady_clock::now();
    std::lock_guard lock(g_mutex);
    if (g_pending && g_pending->frame != frame) {
        g_latest = g_pending;  // a new frame began: the last one is finished
    }
    g_pending = f;
}

std::optional<Frame> Latest() {
    std::lock_guard lock(g_mutex);
    return g_latest;
}

namespace {

struct View {
    Look look;
    std::chrono::steady_clock::time_point at{};
};
std::mutex g_view_mutex;
std::array<View, kViewsKept> g_views{};   // a ring, the newest at g_view_next - 1
std::size_t g_view_next = 0;
std::size_t g_view_count = 0;

using Rows = std::array<std::array<double, 4>, 4>;
using Vec = std::array<double, 3>;

// Hookshot's gameplay view rows for a camera facing away from `back` (unit, eye minus target): patch 0019's
// oot_coop_view (yaw atan2(x, z), pitch atan2(y, hypot(x, z))) without the trigonometry.
std::optional<std::array<std::array<double, 3>, 3>> Axes(const Vec& back) {
    const double h = std::hypot(back[0], back[2]);
    if (!(h > 1e-6)) return std::nullopt;
    const double sy = back[0] / h, cy = back[2] / h, sp = back[1], cp = h;
    return std::array<std::array<double, 3>, 3>{{{cy, 0.0, -sy}, {-sp * sy, cp, -sp * cy}, {cp * sy, sp, cp * cy}}};
}

std::optional<Vec> Unit(const Vec& v) {
    const double n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(n > 1e-9) || !std::isfinite(n)) return std::nullopt;
    return Vec{v[0] / n, v[1] / n, v[2] / n};
}

std::optional<Vec> Back(const Look& l) {
    return Unit({l.eye[0] - l.target[0], l.eye[1] - l.target[1], l.eye[2] - l.target[2]});
}

double Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

double Distance(const Vec& a, const Vec& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

double Det3(double a, double b, double c, double d, double e, double f, double g, double h, double i) {
    return a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
}

Rows Matrix(const std::array<float, 16>& m) {
    Rows r{};
    for (int i = 0; i < 4; ++i) {
        for (int c = 0; c < 4; ++c) r[i][c] = m[i * 4 + c];
    }
    return r;
}

// The frame's own camera: its eye (x, y and w are all 0 there: rows 0, 1, 3 at (e, 1), by Cramer's rule) and its
// facing (w grows in front of the eye, so `back` is against the w row).
struct Solved {
    Vec eye{}, back{};
};
std::optional<Solved> Solve(const Rows& m) {
    const int rows[3] = {0, 1, 3};
    double a[3][3], b[3];
    for (int i = 0; i < 3; ++i) {
        for (int c = 0; c < 3; ++c) a[i][c] = m[rows[i]][c];
        b[i] = -m[rows[i]][3];
    }
    const double det = Det3(a[0][0], a[0][1], a[0][2], a[1][0], a[1][1], a[1][2], a[2][0], a[2][1], a[2][2]);
    if (!(std::fabs(det) > 1e-12) || !std::isfinite(det)) return std::nullopt;
    Solved s;
    for (int k = 0; k < 3; ++k) {
        double t[3][3];
        for (int i = 0; i < 3; ++i) {
            for (int c = 0; c < 3; ++c) t[i][c] = c == k ? b[i] : a[i][c];
        }
        s.eye[k] = Det3(t[0][0], t[0][1], t[0][2], t[1][0], t[1][1], t[1][2], t[2][0], t[2][1], t[2][2]) / det;
    }
    const auto back = Unit({-m[3][0], -m[3][1], -m[3][2]});
    if (!back) return std::nullopt;
    s.back = *back;
    return s;
}

// Whether `b` is `a` a frame or so on (the same camera): the eyes within kRebaseMoveM, the facings within
// kRebaseTurnCos.
bool Near(const Vec& eye_a, const Vec& back_a, const Vec& eye_b, const Vec& back_b) {
    return Distance(eye_a, eye_b) <= kRebaseMoveM && Dot(back_a, back_b) >= kRebaseTurnCos;
}

} // namespace

std::optional<std::array<float, 16>> Rebase(const std::array<float, 16>& clip_from_world, const Look& then,
                                            const Look& now) {
    const Rows m = Matrix(clip_from_world);
    const auto frame = Solve(m);
    const auto back0 = Back(then);
    const auto back1 = Back(now);
    if (!frame || !back0 || !back1) return std::nullopt;
    if (!Near(frame->eye, frame->back, then.eye, *back0) || !Near(then.eye, *back0, now.eye, *back1)) {
        return std::nullopt;
    }
    const auto r0 = Axes(*back0);
    const auto r1 = Axes(*back1);
    if (!r0 || !r1) return std::nullopt;
    // t = V(then)^-1 * V(now): a world point p goes to the point that sits, for the camera then, where p sits for the
    // camera now. V^-1 = [R^T | e]; V = [R | -R e]. The frame's matrix m = D * V(then), D whatever the game draws with
    // around its noted view (the lens, the picture's shape, any roll or turn off the noted facing); m * t = D * V(now).
    Rows v1{}, inv0{};
    for (int r = 0; r < 3; ++r) {
        double d = 0.0;
        for (int c = 0; c < 3; ++c) {
            v1[r][c] = (*r1)[r][c];
            d += (*r1)[r][c] * now.eye[c];
            inv0[r][c] = (*r0)[c][r];
        }
        v1[r][3] = -d;
        inv0[r][3] = then.eye[r];
    }
    v1[3] = {0.0, 0.0, 0.0, 1.0};
    inv0[3] = {0.0, 0.0, 0.0, 1.0};
    auto mul = [](const Rows& x, const Rows& y) {
        Rows z{};
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                double s = 0.0;
                for (int k = 0; k < 4; ++k) s += x[r][k] * y[k][c];
                z[r][c] = s;
            }
        }
        return z;
    };
    const Rows out = mul(m, mul(inv0, v1));
    std::array<float, 16> f{};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (!std::isfinite(out[r][c])) return std::nullopt;
            f[r * 4 + c] = static_cast<float>(out[r][c]);
        }
    }
    return f;
}

void NoteView(const double eye[3], const double target[3]) {
    View v;
    std::copy_n(eye, 3, v.look.eye.begin());
    std::copy_n(target, 3, v.look.target.begin());
    v.at = std::chrono::steady_clock::now();
    std::lock_guard lock(g_view_mutex);
    g_views[g_view_next] = v;
    g_view_next = (g_view_next + 1) % kViewsKept;
    g_view_count = std::min(g_view_count + 1, kViewsKept);
}

void ForgetView() {
    std::lock_guard lock(g_view_mutex);
    g_view_next = 0;
    g_view_count = 0;
}

std::optional<Frame> Now(Rebased* how) {
    if (how) *how = Rebased::none;
    auto frame = Latest();
    if (!frame) return frame;
    std::array<View, kViewsKept> views{};
    std::size_t count = 0;
    {
        std::lock_guard lock(g_view_mutex);
        count = g_view_count;
        for (std::size_t i = 0; i < count; ++i) {   // newest first
            views[i] = g_views[(g_view_next + kViewsKept - 1 - i) % kViewsKept];
        }
    }
    if (count == 0 || std::chrono::steady_clock::now() - views[0].at >= kViewStale) return frame;
    // The view the frame was drawn from: noted no later than the frame, its eye and facing nearest the frame's (the
    // renderer is 1-3 frames behind; a camera at rest has them all alike, any one gives the frame back).
    const auto solved = Solve(Matrix(frame->clip_from_world));
    const View* then = nullptr;
    double best = 0.0;
    for (std::size_t i = 0; solved && i < count; ++i) {
        const auto back = Back(views[i].look);
        if (views[i].at > frame->at || !back) continue;
        const double cost = Distance(solved->eye, views[i].look.eye) +
                            std::acos(std::clamp(Dot(solved->back, *back), -1.0, 1.0));
        if (!then || cost < best) then = &views[i], best = cost;
    }
    const auto moved = then ? Rebase(frame->clip_from_world, then->look, views[0].look) : std::nullopt;
    if (!moved) {
        if (how) *how = Rebased::refused;
        return frame;
    }
    frame->clip_from_world = *moved;
    if (how) *how = Rebased::rebased;
    return frame;
}

} // namespace CoopCamera
