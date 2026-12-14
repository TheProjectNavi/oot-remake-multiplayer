// The game's camera, handed from the renderer (GPU thread) to the co-op hook
// (present thread). Built into the emulator's core library; the patched
// vk_rasterizer.cpp fills it through coop_camera_track.h. No emulator code.
#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "coop_fresh.h"

namespace CoopCamera {

struct Frame {
    // World to clip, row-major as the game's shader reads it (clip = m * p).
    std::array<float, 16> clip_from_world{};
    float width = 0.0f;   // the scene target the matrix was drawn into, pixels
    float height = 0.0f;
    // Clip y grows down the picture (the opposite of OpenGL), from the
    // viewport and window origin of the draw.
    bool y_down = false;
    std::uint64_t frame = 0;  // the renderer's frame counter
    std::chrono::steady_clock::time_point at{};
};

// Turned on by the hook while Ocarina is running with co-op on, so the
// renderer does nothing otherwise. Any thread.
void SetWanted(bool wanted);
// The play-test bridge's own want (coop_playtest.cpp), on while the bridge runs: `move` steers by the camera
// when solo or before a session too. The hook's SetWanted cannot turn it off. Any thread.
void SetToolWanted(bool wanted);
// The mods' labels' own want (hookshot coop_mod_labels.h, mod API v5), on while a mod has a label: they are placed
// by the camera with no session too. Neither other want turns it off. Any thread.
void SetLabelWanted(bool wanted);
bool Wanted();  // any of the three

// GPU thread. True when a camera from a target of this size would replace
// what `frame` already has (the largest scene target of a frame wins, as in
// the emulator's own DLSS path: reflections and half-size passes are smaller).
bool Better(std::uint64_t frame, float width, float height);
void Publish(std::uint64_t frame, const float* clip_from_world, float width, float height,
             bool y_down);

// The camera of the last finished frame, if any. Any thread.
std::optional<Frame> Latest();

// A camera older than this, while presents go on without a new one, is from a scene no longer drawn (a menu, a load).
inline constexpr auto kStale = std::chrono::milliseconds(250);
// Row 394: presents in a row with no new camera before it is dropped (with kStale): a frame or two left out after a
// hitch is no menu.
inline constexpr std::uint64_t kStalePresents = 4;
// Whether `camera` (Latest / Now) is of the scene drawn now, at `now`, present `present` (CoopFresh::Presents): by
// the game's own frames (CoopFresh::Serial on its frame counter), never the wall clock alone, so a frame hitch keeps
// the name tags, markers and puppets (row 394). `seen`: the reader's own. The reader's thread only.
inline bool Fresh(CoopFresh::Serial& seen, const std::optional<Frame>& camera, std::chrono::steady_clock::time_point now,
                  std::uint64_t present) {
    if (!camera) return false;
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - camera->at).count();
    return !seen.Stale(camera->frame, static_cast<std::uint64_t>(age < 0 ? 0 : age),
                       static_cast<std::uint64_t>(kStale.count()), present, kStalePresents);
}

// tags-jitter-0121: the gameplay view the game builds this frame (Hookshot's hos_coop_view, patch 0019, on the game's
// calc thread): its eye and target, the ones it draws with (after the module's own framing). The renderer's Latest is
// 1-3 frames older (the last FINISHED frame, read on another thread), so name tags placed by it alone lag the world
// by a varying number of frames while the camera moves: they jitter (the owner's rc-0121 report). The emulator has no
// such call: Now() is then Latest(). Any thread.
void NoteView(const double eye[3], const double target[3]);
// Forgets the noted view (tests; co-op turned off).
void ForgetView();

// How Now() came by its matrix.
enum class Rebased { none, rebased, refused };
// A noted view: the eye and target the game gave hos_coop_view.
struct Look {
    std::array<double, 3> eye{}, target{};
};
// `clip_from_world` (a finished frame's, row-major, clip = m * p), drawn while the game's noted view was `then`, moved
// by how that view changed since: m * V(then)^-1 * V(now), V built as Hookshot builds the gameplay view (patch 0019
// oot_coop_view: right, up, back rows, no roll). Only the change is used. tag-pos-384: the game's drawn camera need
// not face exactly from its noted eye to its noted target (the owner's Kakariko shot, rc17s: tag ~150 px right of B
// with the camera at rest, when the frame's lens was put onto V(now) itself); any such difference stays as the frame
// drew it, and a camera at rest (then == now) gives the frame's own matrix back. Nothing when either view looks
// straight up or down, the frame's matrix has no eye or facing, or `then` is not the frame's camera (its eye more
// than kRebaseMoveM from the frame's, or its facing more than kRebaseTurnCos turned: another camera drew the frame,
// or other units), or `now` is not `then` a few frames on (the same limits: a cut). The finished frame's matrix is
// then the best there is. Pure.
inline constexpr double kRebaseMoveM = 4.0;
inline constexpr double kRebaseTurnCos = 0.7071;   // 45 degrees
std::optional<std::array<float, 16>> Rebase(const std::array<float, 16>& clip_from_world, const Look& then,
                                            const Look& now);
// A noted view this old or older is not used (the game stopped building it: a pause, a load, a cutscene's camera).
inline constexpr std::chrono::milliseconds kViewStale{100};
// The views kept (NoteView) to find the one a finished frame was drawn from: the renderer is 1-3 frames behind.
inline constexpr std::size_t kViewsKept = 8;
// Latest(), its matrix moved onto the view the game noted last (NoteView) when that is fresh and Rebase takes it:
// the camera of the frame the game is building, for anything placed over the game's world (name tags, edge arrows).
// The frame's own view (`then`) is the kept view noted no later than the frame whose eye and facing are nearest the
// frame's. `how` (optional) says which. Any thread.
std::optional<Frame> Now(Rebased* how = nullptr);

} // namespace CoopCamera
