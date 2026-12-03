// SPDX-License-Identifier: GPL-3.0-or-later
//
// Split screen, step 3a: the world layer's viewport (docs/local-coop.md "Views").
//
// The game sets a layer's viewport itself with its AI node OneShotLayerViewport
// (main+0x28e70e0, the write at main+0x28e7248): on the layer it writes
// min x, min y at +0x30 and max x, max y at +0x38 (in the layer's pixels,
// 0 0 1280 720 for the whole picture), and on the layer's projection
// (layer +0x80) the ratio w / h at +0xb0 and 1 at +0x8 (made again). This
// file does the same write, for the world layer Main_3D_0 (layer id 0 in the
// renderer at main+0x4e81cf0: count +0x20, array +0x28), so player 1's view
// is its own rect of the split. The engine then culls and draws only that
// rect, at that ratio.
//
// Each frame (the calc thread) Step reads the layer's rect and writes only
// when it is not the one wanted, so a scene that sets its own viewport is
// put back at once, and nothing is written while local co-op is off except
// once to give the whole picture back. Plain logic behind two functions (the
// game's memory), tested without a game.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_local_layout.h"

namespace CoopLocalView {

inline constexpr std::uint64_t kRenderer = 0x4e81cf0;   // main+: the renderer's pointer
inline constexpr std::uint64_t kLayerCount = 0x20;      // u32
inline constexpr std::uint64_t kLayerArray = 0x28;      // layer pointers, by id
inline constexpr std::uint64_t kLayerRect = 0x30;       // f32 min x, min y, max x, max y
// f32 min x, min y, max x, max y: the layer's whole picture. The game writes the same rect at +0x30 and here
// (docs/local-coop.md, "Views"); OneShotLayerViewport and this file change only +0x30, so +0x58 stays whole while the
// views are split.
inline constexpr std::uint64_t kLayerWhole = 0x58;
inline constexpr std::uint64_t kLayerProjection = 0x80;
inline constexpr std::uint64_t kProjectionDirty = 0x8;  // u8: 1 = made again
inline constexpr std::uint64_t kProjectionRatio = 0xb0; // f32 w / h

struct Rect {
    float min_x = 0.0f, min_y = 0.0f, max_x = 0.0f, max_y = 0.0f;
    bool operator==(const Rect&) const = default;
    float W() const { return max_x - min_x; }
    float H() const { return max_y - min_y; }
};

// A layout rect (in a picture of `whole`'s size, from 0) as the layer's rect.
inline Rect Of(const CoopLocalLayout::Rect& r, const Rect& whole) {
    return {whole.min_x + static_cast<float>(r.x), whole.min_y + static_cast<float>(r.y),
            whole.min_x + static_cast<float>(r.x + r.w), whole.min_y + static_cast<float>(r.y + r.h)};
}

inline bool Usable(const Rect& r) {
    return std::isfinite(r.min_x) && std::isfinite(r.min_y) && std::isfinite(r.max_x) && std::isfinite(r.max_y) &&
           r.W() >= 4.0f && r.H() >= 4.0f && r.W() <= 16384.0f && r.H() <= 16384.0f;
}

// What the views should be this frame.
struct Want {
    int players = 0;   // local players in play (0 or 1: the whole picture)
    CoopLocalLayout::Split split = CoopLocalLayout::Split::Side;
};

struct Memory {
    std::function<std::uint64_t()> main_base;
    std::function<bool(std::uint64_t, void*, std::size_t)> read;
    std::function<bool(std::uint64_t, const void*, std::size_t)> write;
    std::function<void(const std::string&)> log;
};

class Views {
public:
    explicit Views(Memory memory) : m_(std::move(memory)) {}

    // The calc thread, each frame.
    void Step(const Want& want) {
        const std::uint64_t layer = WorldLayer();
        if (layer == 0) return;
        if (layer != layer_) {   // (a new world layer: its rect while nobody split it is the whole picture)
            layer_ = layer;
            whole_.reset();
            written_ = false;
        }
        Rect now{};
        if (!m_.read(layer + kLayerRect, &now, sizeof now) || !Usable(now)) return;
        const bool split = want.players >= 2;
        if (!whole_) {
            if (split && written_) return;   // (never take our own split rect for the whole picture)
            whole_ = now;
        }
        if (!split) {
            placed_ = {};
            if (written_) {
                if (now != *whole_) Put(layer, *whole_, "the whole picture again");
                written_ = false;
            } else {
                whole_ = now;   // (follows the game's own changes while nobody splits)
            }
            return;
        }
        CoopLocalLayout::Views views = Layout(want);
        if (views.count < 1) return;
        Rect mine = Of(views.rect[0], *whole_);
        if (written_ && now != mine && now != last_) {
            // Neither our split nor what we wrote last: the game set it (its picture changed size, or a scene set its
            // own viewport). That is the whole picture now; split it again.
            whole_ = now;
            views = Layout(want);
            if (views.count < 1) return;
            mine = Of(views.rect[0], *whole_);
        }
        if (now != mine) Put(layer, mine, "player 1's view");
        last_ = mine;
        written_ = true;
        placed_ = views;
    }

    std::optional<Rect> Whole() const { return whole_; }
    // View `index`'s rect (0 = player 1's) of the last split step, in the layer's pixels; nothing while not split.
    std::optional<Rect> ViewRect(int index) const {
        if (!written_ || !whole_ || index < 0 || index >= placed_.count) return std::nullopt;
        return Of(placed_.rect[static_cast<std::size_t>(index)], *whole_);
    }

private:
    std::uint64_t WorldLayer() const {
        const std::uint64_t base = m_.main_base ? m_.main_base() : 0;
        std::uint64_t renderer = 0, array = 0, layer = 0;
        std::uint32_t count = 0;
        if (base == 0 || !m_.read(base + kRenderer, &renderer, 8) || renderer == 0) return 0;
        if (!m_.read(renderer + kLayerCount, &count, 4) || count == 0) return 0;
        if (!m_.read(renderer + kLayerArray, &array, 8) || array == 0) return 0;
        if (!m_.read(array, &layer, 8)) return 0;   // (id 0: Main_3D_0)
        return layer;
    }

    CoopLocalLayout::Views Layout(const Want& want) const {
        return CoopLocalLayout::Place(want.players, want.split, static_cast<int>(whole_->W()),
                                      static_cast<int>(whole_->H()));
    }

    void Put(std::uint64_t layer, const Rect& r, const char* what) {
        std::uint64_t projection = 0;
        const float ratio = r.W() / r.H();
        const std::uint8_t again = 1;
        bool ok = m_.write(layer + kLayerRect, &r, sizeof r);
        if (ok && m_.read(layer + kLayerProjection, &projection, 8) && projection != 0)
            ok = m_.write(projection + kProjectionRatio, &ratio, 4) && m_.write(projection + kProjectionDirty, &again, 1);
        if (m_.log && (++puts_ <= 8 || puts_ % 600 == 0))
            m_.log("local co-op: views: " + std::string(what) + " (" + std::to_string(static_cast<int>(r.min_x)) + " " +
                   std::to_string(static_cast<int>(r.min_y)) + " " + std::to_string(static_cast<int>(r.max_x)) + " " +
                   std::to_string(static_cast<int>(r.max_y)) + ")" + (ok ? "" : ": not written") +
                   (puts_ > 8 ? " (" + std::to_string(puts_) + " times: the game sets it back)" : ""));
    }

    Memory m_;
    std::uint64_t layer_ = 0;
    std::optional<Rect> whole_;
    bool written_ = false;
    Rect last_{};                        // what the last split step wanted (written, or already there)
    CoopLocalLayout::Views placed_{};    // the last split step's layout
    std::uint64_t puts_ = 0;
};

// ---- The other players' views (split screen with one world layer per player: coop_local_layer.h SetUp) ----
//
// Each extra layer gets its view's rect of the same split as player 1's (CoopLocalLayout::Place over the same whole
// picture), and its camera (layer +0x78, a sead::LookAtCamera: its matrix at +0x8, rows right, up, back, as Hookshot's
// free view writes it; eye and target as doubles at +96 and +120) behind its own Link, turning after the way it faces.
// With no Link for the view (its player has not joined yet, a load, the title) the layer shows what player 1's camera
// shows. Written only while the renderer still holds that layer under its id.
inline constexpr std::uint64_t kLayerCamera = 0x78;
inline constexpr std::uint64_t kCameraMatrix = 0x8;   // 3 rows of 4 f32
inline constexpr std::uint64_t kCameraEye = 96;       // 3 f64
inline constexpr std::uint64_t kCameraTarget = 120;   // 3 f64
inline constexpr std::size_t kCameraMatrixSize = 48;
inline constexpr std::size_t kCameraPlaceSize = 48;   // eye and target
// Where an extra view's camera sits from its Link, world units (metres, as CoopLocalGame::kBeside), and how fast it
// turns after the way the Link faces (the part of the turn left that it makes each frame).
inline constexpr double kBehind = 5.0;
inline constexpr double kAbove = 2.2;
inline constexpr double kLookAbove = 1.3;
inline constexpr double kTurn = 0.12;

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

// A view matrix (3 rows of 4 floats: right, up, back; translation -axis.eye) for a camera at `eye` looking at
// `target`, as Hookshot's free view builds it.
inline std::array<float, 12> LookAt(const Vec3& eye, const Vec3& target) {
    const double dx = eye.x - target.x, dy = eye.y - target.y, dz = eye.z - target.z;
    const double yaw = std::atan2(dx, dz), pitch = std::atan2(dy, std::hypot(dx, dz));
    const double sy = std::sin(yaw), cy = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    const double axes[3][3] = {{cy, 0, -sy}, {-sp * sy, cp, -sp * cy}, {cp * sy, sp, cp * cy}};
    std::array<float, 12> m{};
    for (int r = 0; r < 3; r++) {
        const double* a = axes[r];
        m[r * 4 + 0] = static_cast<float>(a[0]);
        m[r * 4 + 1] = static_cast<float>(a[1]);
        m[r * 4 + 2] = static_cast<float>(a[2]);
        m[r * 4 + 3] = static_cast<float>(-(a[0] * eye.x + a[1] * eye.y + a[2] * eye.z));
    }
    return m;
}

// A Link this frame: its place (actor +0x31c) and rotation (actor +0x328, 3 rows of 3; it faces column 2).
struct Body {
    std::array<float, 3> at{};
    std::array<float, 9> rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};
};

// The camera's eye and target behind a Link facing `yaw` (atan2 of its facing x, z).
inline std::pair<Vec3, Vec3> Behind(const std::array<float, 3>& at, double yaw) {
    const Vec3 target{at[0], at[1] + kLookAbove, at[2]};
    const Vec3 eye{at[0] - std::sin(yaw) * kBehind, at[1] + kAbove, at[2] - std::cos(yaw) * kBehind};
    return {eye, target};
}

// `from` turned toward `to` (radians) by `part` of the turn, the short way round.
inline double TurnToward(double from, double to, double part) {
    constexpr double kPi = 3.14159265358979323846;
    double d = std::fmod(to - from, 2 * kPi);
    if (d > kPi) d -= 2 * kPi;
    if (d < -kPi) d += 2 * kPi;
    return from + d * part;
}

class Others {
public:
    explicit Others(Memory memory) : m_(std::move(memory)) {}

    // The extra players' layers, player 2 first (renderer ids 1, 2, 3). Empty: nothing is ever written.
    void Use(std::vector<std::uint64_t> layers) {
        layers_ = std::move(layers);
        yaw_.assign(layers_.size(), std::nullopt);
        gone_said_.assign(layers_.size(), false);
    }
    bool Any() const { return !layers_.empty(); }
    std::size_t Count() const { return layers_.size(); }

    // The calc thread, each frame: `views` (2 to 4) split `whole` (player 1's layer's whole picture) as `split`;
    // bodies[i] = the Link of layers[i]'s player (none: show player 1's camera).
    void Step(int views, CoopLocalLayout::Split split, const Rect& whole,
              const std::vector<std::optional<Body>>& bodies) {
        if (layers_.empty() || !Usable(whole)) return;
        const CoopLocalLayout::Views placed =
            CoopLocalLayout::Place(views, split, static_cast<int>(whole.W()), static_cast<int>(whole.H()));
        const std::uint64_t first = LayerOf(0);
        for (std::size_t i = 0; i < layers_.size(); i++) {
            const std::uint64_t layer = layers_[i];
            if (LayerOf(static_cast<std::uint32_t>(i + 1)) != layer) {
                if (!gone_said_[i] && m_.log)
                    m_.log("local co-op: views: player " + std::to_string(i + 2) +
                           "'s layer is no longer the renderer's; left alone");
                gone_said_[i] = true;
                continue;
            }
            gone_said_[i] = false;
            if (static_cast<int>(i + 1) < placed.count) PutRect(layer, Of(placed.rect[i + 1], whole));
            const std::optional<Body> body = i < bodies.size() ? bodies[i] : std::nullopt;
            if (body) {
                Aim(i, *body);
            } else {
                yaw_[i].reset();
                Copy(first, layer);
            }
        }
        if (++steps_ == 1 && m_.log)
            m_.log("local co-op: views: " + std::to_string(layers_.size()) + " more views follow their players");
    }

private:
    std::uint64_t LayerOf(std::uint32_t id) const {
        const std::uint64_t base = m_.main_base ? m_.main_base() : 0;
        std::uint64_t renderer = 0, array = 0, layer = 0;
        std::uint32_t count = 0;
        if (base == 0 || !m_.read(base + kRenderer, &renderer, 8) || renderer == 0) return 0;
        if (!m_.read(renderer + kLayerCount, &count, 4) || count <= id) return 0;
        if (!m_.read(renderer + kLayerArray, &array, 8) || array == 0) return 0;
        if (!m_.read(array + 8ull * id, &layer, 8)) return 0;
        return layer;
    }
    std::uint64_t CameraOf(std::uint64_t layer) const {
        std::uint64_t camera = 0;
        return layer && m_.read(layer + kLayerCamera, &camera, 8) ? camera : 0;
    }
    void PutRect(std::uint64_t layer, const Rect& r) {
        Rect now{};
        if (m_.read(layer + kLayerRect, &now, sizeof now) && now == r) return;
        if (!m_.write(layer + kLayerRect, &r, sizeof r)) return;
        std::uint64_t projection = 0;
        if (m_.read(layer + kLayerProjection, &projection, 8) && projection != 0) {
            const float ratio = r.W() / r.H();
            const std::uint8_t again = 1;
            m_.write(projection + kProjectionRatio, &ratio, 4);
            m_.write(projection + kProjectionDirty, &again, 1);
        }
    }
    void Aim(std::size_t i, const Body& b) {
        const std::uint64_t camera = CameraOf(layers_[i]);
        if (camera == 0) return;
        const double facing = std::atan2(b.rotation[2], b.rotation[8]);
        yaw_[i] = yaw_[i] ? TurnToward(*yaw_[i], facing, kTurn) : facing;
        const auto [eye, target] = Behind(b.at, *yaw_[i]);
        const std::array<float, 12> m = LookAt(eye, target);
        m_.write(camera + kCameraMatrix, m.data(), sizeof m);
        m_.write(camera + kCameraEye, &eye, sizeof eye);
        m_.write(camera + kCameraTarget, &target, sizeof target);
    }
    void Copy(std::uint64_t from_layer, std::uint64_t to_layer) {
        const std::uint64_t from = CameraOf(from_layer), to = CameraOf(to_layer);
        if (from == 0 || to == 0 || from == to) return;
        std::array<std::uint8_t, kCameraMatrixSize> matrix{};
        std::array<std::uint8_t, kCameraPlaceSize> place{};
        if (m_.read(from + kCameraMatrix, matrix.data(), matrix.size()))
            m_.write(to + kCameraMatrix, matrix.data(), matrix.size());
        if (m_.read(from + kCameraEye, place.data(), place.size()))
            m_.write(to + kCameraEye, place.data(), place.size());
    }

    Memory m_;
    std::vector<std::uint64_t> layers_;
    std::vector<std::optional<double>> yaw_;
    std::vector<bool> gone_said_;
    std::uint64_t steps_ = 0;
};

}  // namespace CoopLocalView
