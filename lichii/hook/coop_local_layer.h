// SPDX-License-Identifier: GPL-3.0-or-later
//
// Split screen, step 3b research (LICHII_COOP_LOCAL_LAYER=1, docs/local-coop.md
// "The other players' views"): a second world layer, made the way the game
// makes its own at its set-up (main+0xe35a50), once, at a frame in play.
//
// - The maker main+0x1174620 (layer owner, descriptor; it runs
//   main+0x1174640 and clears the new layer's +0x92): what the creator
//   main+0x1174420 calls, with a 0x28-byte descriptor (heap, a 0x100-byte part
//   that starts with the scene name, 1, the layer name, the id). The creator
//   itself cannot be used: it finds layers by name and its table only names
//   Main_3D_0. The new layer is named "3D_0" (the tail of the game's own
//   "Main_3D_0" string, so the name lives as long as the game) with id 1.
// - Then main+0x11745c0 (layer, 0) as the creator does, and main+0x336f5a0,
//   which ties the layer to the render pipeline "GameScene" with the setup
//   "Master_Field", with the same 0x180-byte descriptor the set-up builds.
// - Each frame after: the layer's rect is the right half and its camera
//   (+0x78, a sead::LookAtCamera) looks at the first Link from in front of
//   it, so the two views differ (this run has no second player). The camera
//   gets its matrix at +0x8 (rows: right, up, back; as Hookshot's free view
//   writes it) and its eye and target as doubles at +96 and +120.
//
// It logs every step and every pointer. Research only: nothing here runs
// unless the switch is set.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "coop_local_view.h"

namespace CoopLocalLayer {

// main+ offsets (static reading of main, build e0f3ccfa).
inline constexpr std::uint64_t kMaker = 0x1174620;
inline constexpr std::uint64_t kSetShown = 0x11745c0;
inline constexpr std::uint64_t kBind = 0x336f5a0;
inline constexpr std::uint64_t kOwnerSlot = 0x4c7e880;   // [[[main+slot]] + 0x38]: the layers' owner
inline constexpr std::uint64_t kHeapSlot = 0x4c7e740;    // [[[main+slot]] + 0x200]: the heap
inline constexpr std::uint64_t kSceneMain = 0x3dc7946;   // "Main"
inline constexpr std::uint64_t kGameScene = 0x3d00948;   // "GameScene"
inline constexpr std::uint64_t kMasterField = 0x3caa19d; // "Master_Field"
inline constexpr std::uint64_t kName = 0x3f085b5;        // "3D_0" (inside "Main_3D_0" at main+0x3f085b0)
inline constexpr std::uint8_t kId = 1;
inline constexpr std::uint64_t kCamera = 0x78;
inline constexpr std::uint64_t kCameraMatrix = 0x8;
inline constexpr std::uint64_t kCameraEye = 96;
inline constexpr std::uint64_t kCameraTarget = 120;

inline constexpr std::size_t kMakerSize = 0x28 + 0x100;
inline constexpr std::size_t kBindSize = 0x180;

template <class T> void Put(std::vector<std::uint8_t>& b, std::size_t at, T v) { std::memcpy(b.data() + at, &v, sizeof v); }

// The maker's descriptor at guest address `at` (its 0x100-byte part right after it), as main+0x11744a8.. builds it.
inline std::vector<std::uint8_t> MakerDescriptor(std::uint64_t at, std::uint64_t main, std::uint64_t heap,
                                                 std::uint64_t name = kName, std::uint8_t id = kId) {
    std::vector<std::uint8_t> b(kMakerSize, 0);
    Put<std::uint64_t>(b, 0x00, heap);
    Put<std::uint64_t>(b, 0x08, at + 0x28);
    Put<std::uint32_t>(b, 0x10, 1);
    Put<std::uint64_t>(b, 0x18, main + name);
    Put<std::uint8_t>(b, 0x20, id);
    Put<std::uint64_t>(b, 0x28, main + kSceneMain);   // (the part: the scene name, then zeros)
    return b;
}

// The binder's descriptor at guest address `at`, as main+0xe35aa0..0xe35b14 builds it: four small strings (each a
// pointer to its own buffer, room 0x20, empty) and zeros.
inline std::vector<std::uint8_t> BindDescriptor(std::uint64_t at) {
    std::vector<std::uint8_t> b(kBindSize, 0);
    Put<std::uint64_t>(b, 0x08, 1);
    Put<std::uint8_t>(b, 0x10, 1);
    for (const std::size_t s : {0x18u, 0x48u, 0x78u, 0xa8u}) {
        Put<std::uint64_t>(b, s, at + s + 0xc);   // (its buffer)
        Put<std::uint32_t>(b, s + 8, 0x20);
    }
    return b;
}

using CoopLocalView::LookAt;
using CoopLocalView::Vec3;

struct Game {
    std::function<std::uint64_t()> main_base;
    std::function<bool(std::uint64_t, void*, std::size_t)> read;
    std::function<bool(std::uint64_t, const void*, std::size_t)> write;
    // Bytes in the game's stack for the next calls of this frame hook (patch 0004's scratch, at most 256 bytes):
    // their guest address, 0 when there is none.
    std::function<std::uint64_t(const std::vector<std::uint8_t>&)> scratch;
    // A game function (guest address) with x0-x7; its x0, nothing when it could not be called.
    std::function<std::optional<std::uint64_t>(std::uint64_t, const std::array<std::uint64_t, 8>&)> call;
    std::function<void(const std::string&)> log;
};

class Second {
public:
    explicit Second(Game game) : g_(std::move(game)) {}

    // The calc thread, a frame hook that may call (ctx); `first` = the first Link's place when in play.
    void Step(const std::optional<std::array<float, 3>>& first) {
        if (failed_ || !first || !g_.scratch || !g_.call) return;
        if (layer_ == 0) {
            if (++frames_in_play_ < 300) return;   // (5 s in play first)
            Make();
            return;
        }
        Follow(*first);
    }
    std::uint64_t Layer() const { return layer_; }
    // The calls that need the frame hook's context (set once; they read the current one).
    void Set(std::function<std::uint64_t(const std::vector<std::uint8_t>&)> scratch,
             std::function<std::optional<std::uint64_t>(std::uint64_t, const std::array<std::uint64_t, 8>&)> call) {
        g_.scratch = std::move(scratch);
        g_.call = std::move(call);
    }

private:
    std::uint64_t R64(std::uint64_t a) const {
        std::uint64_t v = 0;
        return g_.read(a, &v, 8) ? v : 0;
    }
    void Say(const std::string& s) const {
        if (g_.log) g_.log("local co-op: layer research: " + s);
    }
    static std::string Hex(std::uint64_t v) {
        char b[24];
        std::snprintf(b, sizeof b, "%#llx", static_cast<unsigned long long>(v));
        return b;
    }
    // [[[slot]] + field]: a global's object's field (slot: the global's pointer, as main's code loads it).
    std::uint64_t Field(std::uint64_t slot, std::uint64_t field) const {
        const std::uint64_t global = R64(slot);
        const std::uint64_t object = global ? R64(global) : 0;
        return object ? R64(object + field) : 0;
    }
    std::uint32_t Count() const {
        const std::uint64_t r = R64(g_.main_base() + CoopLocalView::kRenderer);
        std::uint32_t n = 0;
        if (r) g_.read(r + CoopLocalView::kLayerCount, &n, 4);
        return n;
    }
    std::uint64_t LayerAt(std::uint32_t id) const {
        const std::uint64_t r = R64(g_.main_base() + CoopLocalView::kRenderer);
        const std::uint64_t array = r ? R64(r + CoopLocalView::kLayerArray) : 0;
        return array ? R64(array + 8ull * id) : 0;
    }

    void Make() {
        failed_ = true;   // (one try only, whatever happens)
        const std::uint64_t main = g_.main_base();
        const std::uint64_t owner = Field(main + kOwnerSlot, 0x38), heap = Field(main + kHeapSlot, 0x200);
        Say("owner " + Hex(owner) + ", heap " + Hex(heap) + ", layers " + std::to_string(Count()) + ", id 1 holds " +
            Hex(LayerAt(kId)));
        if (owner == 0 || heap == 0 || LayerAt(kId) != 0) return Say("not made: no owner/heap, or id 1 is taken");
        const std::uint64_t at = g_.scratch(std::vector<std::uint8_t>(kMakerSize > 256 ? 256 : kMakerSize, 0));
        if (at == 0) return Say("not made: no scratch");
        // (the part runs past scratch's 256 bytes: the rest of the free stack above it, patch 0004's note)
        const std::vector<std::uint8_t> desc = MakerDescriptor(at, main, heap);
        if (!g_.write(at, desc.data(), desc.size())) return Say("not made: the descriptor was not written");
        const std::optional<std::uint64_t> layer = g_.call(main + kMaker, {owner, at, 0, 0, 0, 0, 0, 0});
        Say("maker: " + (layer ? Hex(*layer) : std::string("not called")) + ", layers " + std::to_string(Count()) +
            ", id 1 holds " + Hex(LayerAt(kId)));
        if (!layer || *layer == 0) return;
        g_.call(main + kSetShown, {*layer, 0, 0, 0, 0, 0, 0, 0});
        const std::uint64_t bind_at = g_.scratch(std::vector<std::uint8_t>(256, 0));
        const std::vector<std::uint8_t> bind = BindDescriptor(bind_at);
        if (bind_at == 0 || !g_.write(bind_at, bind.data(), bind.size())) return Say("not bound: no room");
        const std::uint64_t ptr_at = bind_at + kBindSize;   // (x3: a word holding "Main")
        const std::uint64_t main_name = main + kSceneMain;
        if (!g_.write(ptr_at, &main_name, 8)) return Say("not bound: no room for x3");
        const std::optional<std::uint64_t> bound =
            g_.call(main + kBind, {bind_at, main_name, main + kGameScene, ptr_at, main + kMasterField, 0, *layer, 0});
        layer_ = *layer;
        failed_ = false;
        const std::uint64_t camera = R64(layer_ + kCamera);
        Say(std::string("bound: ") + (bound ? "called" : "not called") + "; the layer's camera " + Hex(camera) +
            " (vtable " + Hex(camera ? R64(camera) - main : 0) + "), projection " +
            Hex(R64(layer_ + CoopLocalView::kLayerProjection)));
    }

    void Follow(const std::array<float, 3>& p) {
        CoopLocalView::Rect whole{};
        const std::uint64_t first = LayerAt(0);
        if (!first || !g_.read(first + CoopLocalView::kLayerWhole, &whole, sizeof whole) ||
            !CoopLocalView::Usable(whole))
            return;
        const float half = whole.min_x + whole.W() / 2.0f;
        const CoopLocalView::Rect right{half, whole.min_y, whole.max_x, whole.max_y};
        g_.write(layer_ + CoopLocalView::kLayerRect, &right, sizeof right);
        const std::uint64_t projection = R64(layer_ + CoopLocalView::kLayerProjection);
        if (projection) {
            const float ratio = right.W() / right.H();
            const std::uint8_t again = 1;
            g_.write(projection + CoopLocalView::kProjectionRatio, &ratio, 4);
            g_.write(projection + CoopLocalView::kProjectionDirty, &again, 1);
        }
        const std::uint64_t camera = R64(layer_ + kCamera);
        if (!camera) return;
        const Vec3 target{p[0], p[1] + 1.0, p[2]};
        const Vec3 eye{p[0], p[1] + 3.0, p[2] + 6.0};   // (in front of Link, a little above)
        const std::array<float, 12> m = LookAt(eye, target);
        g_.write(camera + kCameraMatrix, m.data(), sizeof m);
        g_.write(camera + kCameraEye, &eye, sizeof eye);
        g_.write(camera + kCameraTarget, &target, sizeof target);
        if (++follows_ == 1 || follows_ % 1200 == 0)
            Say("frame " + std::to_string(follows_) + ": layers " + std::to_string(Count()) + ", rect right half");
    }

    Game g_;
    std::uint64_t layer_ = 0;
    bool failed_ = false;
    int frames_in_play_ = 0;
    std::uint64_t follows_ = 0;
};

// ---- Split screen's views, the game's own way (patch 0052, wrap 34 on main+0xc5aa20) ----
//
// Why the research layer was never drawn (11-14): main+0x336f5a0 only fills the set-up's descriptor; the scene is set
// up by main+0xc5aa20 (system, descriptor), ONCE, from the descriptor's layer list (u32 +0x8 how many, up to 16, at
// +0xd8): each listed layer gets its draw steps (main+0xc5b000, steps 4 and 5) and its camera's index
// (main+0xc5a9a0), and the ModelScene is made for that many views (+0x8 goes into its create, main+0xc5ac5c). The
// world set-up (main+0xe35a50) lists Main_3D_0 alone, and runs main+0xc5aa20 only while the scene has none yet. A
// layer made later is in no scene. So for a split-screen start the other players' layers are made right before that
// set-up, the way the game's creator main+0x1174420 makes one (its descriptor on its own stack; the maker copies), and
// put in Main's list: the game then makes the N views itself.
inline constexpr std::uint64_t kSceneSetUp = 0xc5aa20;
inline constexpr std::uint64_t kDescCount = 0x8;    // u32: the layers (views) in the list
inline constexpr std::uint64_t kDescScene = 0xc;    // u32: the scene's index, 0 = Main
inline constexpr std::uint64_t kDescLayers = 0xd8;  // the list, 8 bytes each
inline constexpr std::uint64_t kMalloc = 0x14c6c90; // main+, as coop_puppet.h
inline constexpr std::uint32_t kMaxPlayers = 4;
// Each extra layer's name: a tail of the game's own "Main_3D_0" (main+0x3f085b0), so it lives as long as the game and
// is no other layer's name: player 2 "3D_0" (the research's), 3 "D_0", 4 "_0".
inline constexpr std::uint64_t NameOf(std::uint32_t player) { return 0x3f085b0 + 3 + player; }

// What a split-screen start got: Off (not asked), On (that many views), or Failed (why; the game keeps its one view).
struct SetUpResult {
    enum class State { Off, On, Failed } state = State::Off;
    std::uint32_t views = 1;
    std::string why;
    std::vector<std::uint64_t> layers;   // the extra players' layers, player 2 first
};

class SetUp {
public:
    // `players`: 2 to 4 for a split-screen start; anything else asks for nothing (the game's own set-up, untouched).
    SetUp(Game game, std::uint32_t players)
        : g_(std::move(game)), players_(players >= 2 && players <= kMaxPlayers ? players : 0) {}

    // Phase 0 of wrap 34 (x1 = `desc`), with a call() that may run game functions now. Acts once, for Main only; on
    // any failure the list is left as the game made it (one view) and Result() says why.
    void AtSetUp(std::uint64_t desc) {
        if (players_ == 0 || desc == 0 || !g_.call) return;
        std::uint32_t scene = 0, count = 0;
        if (!g_.read(desc + kDescScene, &scene, 4) || scene != 0) return;   // (UI_3D and others: not ours)
        if (done_) return Again(desc);
        done_ = true;
        if (!g_.read(desc + kDescCount, &count, 4) || count != 1)
            return Fail("the game's Main scene lists " + std::to_string(count) + " layers, not 1");
        if (R64(desc + kDescLayers) == 0) return Fail("the game's Main scene has no world layer");
        const std::uint64_t main = g_.main_base();
        const std::uint64_t owner = Field(main + kOwnerSlot, 0x38), heap = Field(main + kHeapSlot, 0x200);
        if (owner == 0 || heap == 0) return Fail("no layer owner or heap");
        for (std::uint32_t id = 1; id < players_; id++)
            if (LayerAt(id) != 0) return Fail("layer id " + std::to_string(id) + " is taken");
        const std::optional<std::uint64_t> buf = g_.call(main + kMalloc, {kMakerSize, 0, 0, 0, 0, 0, 0, 0});
        if (!buf || *buf == 0) return Fail("no memory for the layer descriptor");
        std::vector<std::uint64_t> made;
        for (std::uint32_t player = 2; player <= players_; player++) {
            const auto id = static_cast<std::uint8_t>(player - 1);
            const std::vector<std::uint8_t> d = MakerDescriptor(*buf, main, heap, NameOf(player), id);
            if (!g_.write(*buf, d.data(), d.size())) break;
            const std::optional<std::uint64_t> layer = g_.call(main + kMaker, {owner, *buf, 0, 0, 0, 0, 0, 0});
            if (!layer || *layer == 0) break;
            g_.call(main + kSetShown, {*layer, 0, 0, 0, 0, 0, 0, 0});   // (as the game's creator does after its maker)
            made.push_back(*layer);
        }
        if (made.size() + 1 != players_) {
            // (a layer the maker made stays in the renderer unused: no list holds it, so nothing draws it)
            return Fail("the game's maker made " + std::to_string(made.size()) + " of " + std::to_string(players_ - 1) +
                        " layers");
        }
        // (a list entry past the count is never read: on a failure here the game still reads its one layer)
        for (std::size_t i = 0; i < made.size(); i++) {
            if (!g_.write(desc + kDescLayers + 8 * (i + 1), &made[i], 8)) return Fail("the list was not written");
        }
        const std::uint32_t views = players_;
        if (!g_.write(desc + kDescCount, &views, 4)) return Fail("the count was not written");
        r_.state = SetUpResult::State::On;
        r_.views = views;
        r_.layers = made;
        Say("split screen: the game's Main scene is set up with " + std::to_string(views) + " views");
    }
    const SetUpResult& Result() const { return r_; }
    bool Asked() const { return players_ != 0; }

private:
    // A later set-up of a Main scene (the game made its scene again): the same layers go into its list again, while the
    // renderer still holds them under their ids. Nothing is made again; anything else keeps the game's one view.
    void Again(std::uint64_t desc) {
        if (r_.state != SetUpResult::State::On) return;
        std::uint32_t count = 0;
        if (!g_.read(desc + kDescCount, &count, 4) || count != 1 || R64(desc + kDescLayers) == 0) return;
        for (std::size_t i = 0; i < r_.layers.size(); i++) {
            if (LayerAt(static_cast<std::uint32_t>(i + 1)) != r_.layers[i]) {
                if (!again_failed_said_)
                    Say("split screen: a new Main scene, but the other players' layers are gone: one view");
                again_failed_said_ = true;
                return;
            }
        }
        for (std::size_t i = 0; i < r_.layers.size(); i++)
            if (!g_.write(desc + kDescLayers + 8 * (i + 1), &r_.layers[i], 8)) return;
        const std::uint32_t views = r_.views;
        if (!g_.write(desc + kDescCount, &views, 4)) return;
        if (++agains_ <= 3) Say("split screen: a new Main scene set up with " + std::to_string(views) + " views again");
    }
    void Fail(const std::string& why) {
        r_ = SetUpResult{};
        r_.state = SetUpResult::State::Failed;
        r_.why = why;
        Say("split screen not set up: " + why + "; local co-op plays in its own windows");
    }
    std::uint64_t R64(std::uint64_t a) const {
        std::uint64_t v = 0;
        return g_.read(a, &v, 8) ? v : 0;
    }
    std::uint64_t Field(std::uint64_t slot, std::uint64_t field) const {
        const std::uint64_t global = R64(slot);
        const std::uint64_t object = global ? R64(global) : 0;
        return object ? R64(object + field) : 0;
    }
    std::uint64_t LayerAt(std::uint32_t id) const {
        const std::uint64_t r = R64(g_.main_base() + CoopLocalView::kRenderer);
        const std::uint64_t array = r ? R64(r + CoopLocalView::kLayerArray) : 0;
        return array ? R64(array + 8ull * id) : 0;
    }
    void Say(const std::string& s) const {
        if (g_.log) g_.log("local co-op: " + s);
    }
    Game g_;
    std::uint32_t players_ = 0;
    bool done_ = false;
    bool again_failed_said_ = false;
    int agains_ = 0;
    SetUpResult r_;
};

// The kit's answer file beside the game (the launcher's fallback reads it): "on <views>" or "failed: <why>".
inline constexpr const char* kResultFile = "coop-local-split.txt";
inline std::string ResultLine(const SetUpResult& r) {
    if (r.state == SetUpResult::State::On) return "on " + std::to_string(r.views) + "\n";
    if (r.state == SetUpResult::State::Failed) return "failed: " + r.why + "\n";
    return "";
}

}  // namespace CoopLocalLayer
