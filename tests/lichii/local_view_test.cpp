// Tests for split screen's views (lichii/hook/coop_local_view.h, coop_local_layer.h).
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "coop_local_layer.h"
#include "coop_local_view.h"

using CoopLocalView::Rect;
using CoopLocalView::Views;
using CoopLocalView::Want;
using CoopLocalLayout::Split;

namespace {

constexpr std::uint64_t kBase = 0x80020000;
constexpr std::uint64_t kRendererAt = 0x9000000;
constexpr std::uint64_t kArray = 0x9100000;
constexpr std::uint64_t kLayer = 0x9200000;
constexpr std::uint64_t kProjection = 0x9300000;

// Guest memory, byte by byte; anything never set is unmapped.
struct Game {
    std::map<std::uint64_t, std::uint8_t> bytes;
    std::vector<std::string> log;
    int writes = 0;

    void Put(std::uint64_t a, const void* in, std::size_t n) {
        for (std::size_t i = 0; i < n; i++) bytes[a + i] = static_cast<const std::uint8_t*>(in)[i];
    }
    template <class T> void Set(std::uint64_t a, T v) { Put(a, &v, sizeof v); }
    template <class T> T Get(std::uint64_t a) const {
        T v{};
        for (std::size_t i = 0; i < sizeof v; i++) reinterpret_cast<std::uint8_t*>(&v)[i] = bytes.at(a + i);
        return v;
    }
    bool Read(std::uint64_t a, void* out, std::size_t n) const {
        for (std::size_t i = 0; i < n; i++) {
            const auto it = bytes.find(a + i);
            if (it == bytes.end()) return false;
            static_cast<std::uint8_t*>(out)[i] = it->second;
        }
        return true;
    }
    Game() {
        Set<std::uint64_t>(kBase + CoopLocalView::kRenderer, kRendererAt);
        Set<std::uint32_t>(kRendererAt + CoopLocalView::kLayerCount, 32);
        Set<std::uint64_t>(kRendererAt + CoopLocalView::kLayerArray, kArray);
        Set<std::uint64_t>(kArray, kLayer);
        Set(kLayer + CoopLocalView::kLayerRect, Rect{0, 0, 1280, 720});
        Set<std::uint64_t>(kLayer + CoopLocalView::kLayerProjection, kProjection);
        Set<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty, 0);
        Set<float>(kProjection + CoopLocalView::kProjectionRatio, 1280.0f / 720.0f);
    }
    CoopLocalView::Memory Memory() {
        CoopLocalView::Memory m;
        m.main_base = [] { return kBase; };
        m.read = [this](std::uint64_t a, void* out, std::size_t n) { return Read(a, out, n); };
        m.write = [this](std::uint64_t a, const void* in, std::size_t n) {
            if (!Read(a, std::vector<std::uint8_t>(n).data(), n)) return false;
            Put(a, in, n);
            writes++;
            return true;
        };
        m.log = [this](const std::string& line) { log.push_back(line); };
        return m;
    }
    Rect LayerRect() const { return Get<Rect>(kLayer + CoopLocalView::kLayerRect); }
    float Ratio() const { return Get<float>(kProjection + CoopLocalView::kProjectionRatio); }
};

}  // namespace

TEST_CASE("local views: one player writes nothing, two side by side put player 1 in the left half, as the game's node does") {
    Game g;
    Views views(g.Memory());
    views.Step(Want{1, Split::Side});
    views.Step(Want{0, Split::Side});
    CHECK(g.writes == 0);
    views.Step(Want{2, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 640, 720});
    CHECK(g.Ratio() == doctest::Approx(640.0 / 720.0));
    CHECK(g.Get<std::uint8_t>(kProjection + CoopLocalView::kProjectionDirty) == 1);
    const int writes = g.writes;
    views.Step(Want{2, Split::Side});   // (already right: nothing written)
    CHECK(g.writes == writes);
}

TEST_CASE("local views: stacked, quarters, the game setting it back, and the whole picture given back once") {
    Game g;
    Views views(g.Memory());
    views.Step(Want{2, Split::Stacked});
    CHECK(g.LayerRect() == Rect{0, 0, 1280, 360});
    CHECK(g.Ratio() == doctest::Approx(1280.0 / 360.0));
    views.Step(Want{4, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 640, 360});
    // A scene sets its own viewport back: put back the next frame.
    g.Set(kLayer + CoopLocalView::kLayerRect, Rect{0, 0, 1280, 720});
    views.Step(Want{4, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 640, 360});
    // Local co-op off: the whole picture again, then nothing more is written.
    views.Step(Want{0, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 1280, 720});
    CHECK(g.Ratio() == doctest::Approx(1280.0 / 720.0));
    const int writes = g.writes;
    views.Step(Want{0, Split::Side});
    views.Step(Want{1, Split::Side});
    CHECK(g.writes == writes);
}

TEST_CASE("local views: the whole picture follows the game while nobody splits, a new layer, no layer, a broken rect") {
    Game g;
    Views views(g.Memory());
    g.Set(kLayer + CoopLocalView::kLayerRect, Rect{0, 0, 1920, 1080});   // (the game's own picture size)
    views.Step(Want{1, Split::Side});
    views.Step(Want{2, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 960, 1080});
    REQUIRE(views.Whole().has_value());
    CHECK(*views.Whole() == Rect{0, 0, 1920, 1080});
    // A new world layer (a reload): its own rect is its whole picture.
    constexpr std::uint64_t kOther = 0x9400000;
    g.Set(kOther + CoopLocalView::kLayerRect, Rect{0, 0, 1280, 720});
    g.Set<std::uint64_t>(kOther + CoopLocalView::kLayerProjection, 0);   // (no projection yet: the rect alone)
    g.Set<std::uint64_t>(kArray, kOther);
    views.Step(Want{2, Split::Side});
    CHECK(g.Get<Rect>(kOther + CoopLocalView::kLayerRect) == Rect{0, 0, 640, 720});
    // No layer, or a rect that is not a rect: nothing written.
    g.Set<std::uint64_t>(kArray, 0);
    const int writes = g.writes;
    views.Step(Want{2, Split::Side});
    g.Set<std::uint64_t>(kArray, kOther);
    g.Set(kOther + CoopLocalView::kLayerRect, Rect{0, 0, 0, 0});
    views.Step(Want{2, Split::Side});
    CHECK(g.writes == writes);
}

// ---- coop_local_layer.h (step 3b research) ----

namespace {
template <class T> T At(const std::vector<std::uint8_t>& b, std::size_t at) {
    T v{};
    std::memcpy(&v, b.data() + at, sizeof v);
    return v;
}
}  // namespace

TEST_CASE("local layer: the maker's and the binder's descriptors are the game's own") {
    constexpr std::uint64_t at = 0x5000, main = kBase;
    const auto m = CoopLocalLayer::MakerDescriptor(at, main, 0x7777);
    REQUIRE(m.size() == 0x128);
    CHECK(At<std::uint64_t>(m, 0x00) == 0x7777);
    CHECK(At<std::uint64_t>(m, 0x08) == at + 0x28);
    CHECK(At<std::uint32_t>(m, 0x10) == 1);
    CHECK(At<std::uint64_t>(m, 0x18) == main + 0x3f085b5);
    CHECK(At<std::uint8_t>(m, 0x20) == 1);
    CHECK(At<std::uint64_t>(m, 0x28) == main + 0x3dc7946);
    for (std::size_t i = 0x30; i < m.size(); i++) CHECK(m[i] == 0);
    const auto b = CoopLocalLayer::BindDescriptor(at);
    REQUIRE(b.size() == 0x180);
    CHECK(At<std::uint64_t>(b, 0x00) == 0);
    CHECK(At<std::uint64_t>(b, 0x08) == 1);
    CHECK(At<std::uint8_t>(b, 0x10) == 1);
    for (const std::size_t s : {0x18u, 0x48u, 0x78u, 0xa8u}) {
        CHECK(At<std::uint64_t>(b, s) == at + s + 0xc);
        CHECK(At<std::uint32_t>(b, s + 8) == 0x20);
        CHECK(b[s + 0xc] == 0);
    }
    for (std::size_t i = 0xd8; i < b.size(); i++) CHECK(b[i] == 0);
}

TEST_CASE("local layer: the camera matrix maps the eye to the origin and the target straight ahead") {
    const CoopLocalLayer::Vec3 eye{1, 3, 6}, target{1, 1, 0};
    const auto m = CoopLocalLayer::LookAt(eye, target);
    const auto apply = [&](const CoopLocalLayer::Vec3& p, int r) {
        return m[r * 4] * p.x + m[r * 4 + 1] * p.y + m[r * 4 + 2] * p.z + m[r * 4 + 3];
    };
    for (int r = 0; r < 3; r++) CHECK(apply(eye, r) == doctest::Approx(0.0).epsilon(1e-5));
    // The target is in front: x 0, y 0, z = -distance (the back row points from the target to the eye).
    CHECK(apply(target, 0) == doctest::Approx(0.0).epsilon(1e-5));
    CHECK(apply(target, 1) == doctest::Approx(0.0).epsilon(1e-5));
    CHECK(apply(target, 2) == doctest::Approx(-std::sqrt(40.0)).epsilon(1e-5));
}

TEST_CASE("local layer: one try, after 5 s in play, and nothing without the calls") {
    Game g;
    int calls = 0;
    CoopLocalLayer::Game game;
    game.main_base = [] { return kBase; };
    game.read = [&g](std::uint64_t a, void* out, std::size_t n) { return g.Read(a, out, n); };
    game.write = [&g](std::uint64_t a, const void* in, std::size_t n) { g.Put(a, in, n); return true; };
    std::vector<std::string> log;
    game.log = [&log](const std::string& s) { log.push_back(s); };
    CoopLocalLayer::Second second(game);
    const std::array<float, 3> here{0, 0, 0};
    for (int i = 0; i < 400; i++) second.Step(here);   // (no calls set: nothing)
    CHECK(log.empty());
    second.Set([](const std::vector<std::uint8_t>&) { return std::uint64_t{0x6000}; },
               [&calls](std::uint64_t, const std::array<std::uint64_t, 8>&) -> std::optional<std::uint64_t> {
                   calls++;
                   return std::nullopt;
               });
    for (int i = 0; i < 299; i++) second.Step(here);
    CHECK(log.empty());
    second.Step(std::nullopt);   // (out of play: no count)
    CHECK(log.empty());
    second.Step(here);
    REQUIRE_FALSE(log.empty());   // (no owner in this memory: said, and not made)
    CHECK(log.back().find("not made") != std::string::npos);
    const std::size_t said = log.size();
    for (int i = 0; i < 400; i++) second.Step(here);
    CHECK(log.size() == said);
    CHECK(calls == 0);
    CHECK(second.Layer() == 0);
}

// ---- Split screen's views at the game's scene set-up (patch 0052, wrap 34) ----
namespace {
struct SetUpGame {
    std::map<std::uint64_t, std::uint8_t> mem;
    std::uint64_t next_layer = 0xA000000, next_alloc = 0xB000000;
    std::vector<std::pair<std::uint64_t, std::array<std::uint64_t, 8>>> calls;
    bool maker_fails = false;
    std::vector<std::string> log;
    void Put64(std::uint64_t a, std::uint64_t v) {
        for (int i = 0; i < 8; i++) mem[a + i] = static_cast<std::uint8_t>(v >> (8 * i));
    }
    void Put32(std::uint64_t a, std::uint32_t v) {
        for (int i = 0; i < 4; i++) mem[a + i] = static_cast<std::uint8_t>(v >> (8 * i));
    }
    std::uint64_t Get(std::uint64_t a, int n) const {
        std::uint64_t v = 0;
        for (int i = 0; i < n; i++) v |= std::uint64_t(mem.at(a + i)) << (8 * i);
        return v;
    }
    CoopLocalLayer::Game Make() {
        CoopLocalLayer::Game g;
        g.main_base = [] { return kBase; };
        g.read = [this](std::uint64_t a, void* out, std::size_t n) {
            for (std::size_t i = 0; i < n; i++) {
                const auto it = mem.find(a + i);
                if (it == mem.end()) return false;
                static_cast<std::uint8_t*>(out)[i] = it->second;
            }
            return true;
        };
        g.write = [this](std::uint64_t a, const void* in, std::size_t n) {
            for (std::size_t i = 0; i < n; i++) mem[a + i] = static_cast<const std::uint8_t*>(in)[i];
            return true;
        };
        g.call = [this](std::uint64_t f, const std::array<std::uint64_t, 8>& x) -> std::optional<std::uint64_t> {
            calls.emplace_back(f, x);
            if (f == kBase + CoopLocalLayer::kMalloc) return next_alloc;
            if (f == kBase + CoopLocalLayer::kMaker) {
                if (maker_fails) return std::uint64_t{0};
                return next_layer += 0x1000;
            }
            return std::uint64_t{0};
        };
        g.log = [this](const std::string& s) { log.push_back(s); };
        return g;
    }
    // The game's world: the renderer with layer 0 only, the owner and heap globals, a descriptor at `desc`.
    void World(std::uint64_t desc, std::uint32_t scene = 0, std::uint32_t count = 1) {
        Put64(kBase + CoopLocalView::kRenderer, kRendererAt);
        Put64(kRendererAt + CoopLocalView::kLayerArray, kArray);
        for (int id = 0; id < 5; id++) Put64(kArray + 8 * id, id == 0 ? kLayer : 0);
        Put64(kBase + CoopLocalLayer::kOwnerSlot, 0xC000000);
        Put64(0xC000000, 0xC100000);
        Put64(0xC100000 + 0x38, 0xC200000);   // the owner
        Put64(kBase + CoopLocalLayer::kHeapSlot, 0xD000000);
        Put64(0xD000000, 0xD100000);
        Put64(0xD100000 + 0x200, 0xD200000);  // the heap
        Put32(desc + CoopLocalLayer::kDescCount, count);
        Put32(desc + CoopLocalLayer::kDescScene, scene);
        for (int i = 0; i < 16; i++) Put64(desc + CoopLocalLayer::kDescLayers + 8 * i, i == 0 ? kLayer : 0);
    }
};
constexpr std::uint64_t kDesc = 0xE000000;
}  // namespace

TEST_CASE("local layers: a 3-player split start puts layers 1 and 2 in Main's set-up list, made the creator's way") {
    SetUpGame f;
    f.World(kDesc);
    CoopLocalLayer::SetUp s(f.Make(), 3);
    s.AtSetUp(kDesc);
    REQUIRE(s.Result().state == CoopLocalLayer::SetUpResult::State::On);
    CHECK(s.Result().views == 3);
    CHECK(f.Get(kDesc + CoopLocalLayer::kDescCount, 4) == 3);
    CHECK(f.Get(kDesc + CoopLocalLayer::kDescLayers, 8) == kLayer);   // (the game's own world layer stays first)
    REQUIRE(s.Result().layers.size() == 2);
    CHECK(f.Get(kDesc + CoopLocalLayer::kDescLayers + 8, 8) == s.Result().layers[0]);
    CHECK(f.Get(kDesc + CoopLocalLayer::kDescLayers + 16, 8) == s.Result().layers[1]);
    // malloc once, then per layer the maker (owner, descriptor) and the creator's follow-up (layer, 0)
    REQUIRE(f.calls.size() == 5);
    CHECK(f.calls[0].first == kBase + CoopLocalLayer::kMalloc);
    CHECK(f.calls[1].first == kBase + CoopLocalLayer::kMaker);
    CHECK(f.calls[1].second[0] == 0xC200000);
    CHECK(f.calls[1].second[1] == f.next_alloc);
    CHECK(f.calls[2].first == kBase + CoopLocalLayer::kSetShown);
    CHECK(f.calls[2].second[0] == s.Result().layers[0]);
    // the descriptor the second maker call read: heap, its part, 1, player 3's name ("D_0"), id 2, the scene "Main"
    CHECK(f.Get(f.next_alloc, 8) == 0xD200000);
    CHECK(f.Get(f.next_alloc + 8, 8) == f.next_alloc + 0x28);
    CHECK(f.Get(f.next_alloc + 0x10, 4) == 1);
    CHECK(f.Get(f.next_alloc + 0x18, 8) == kBase + 0x3f085b0 + 6);
    CHECK(f.Get(f.next_alloc + 0x20, 1) == 2);
    CHECK(f.Get(f.next_alloc + 0x28, 8) == kBase + CoopLocalLayer::kSceneMain);
    CHECK(CoopLocalLayer::ResultLine(s.Result()) == "on 3\n");
    // once: later calls are left alone
    s.AtSetUp(kDesc);
    CHECK(f.calls.size() == 5);
}

TEST_CASE("local layers: names are tails of the game's Main_3D_0, one per player, never the world layer's") {
    CHECK(CoopLocalLayer::NameOf(2) == CoopLocalLayer::kName);   // (the 11-14 research's "3D_0")
    CHECK(CoopLocalLayer::NameOf(3) == 0x3f085b0 + 6);
    CHECK(CoopLocalLayer::NameOf(4) == 0x3f085b0 + 7);
}

TEST_CASE("local layers: no split asked (solo, 1 player, 5) touches nothing, not even a read") {
    for (const std::uint32_t players : {0u, 1u, 5u}) {
        SetUpGame f;
        f.World(kDesc);
        const auto before = f.mem;
        CoopLocalLayer::SetUp s(f.Make(), players);
        s.AtSetUp(kDesc);
        CHECK_FALSE(s.Asked());
        CHECK(f.calls.empty());
        CHECK(f.mem == before);
        CHECK(s.Result().state == CoopLocalLayer::SetUpResult::State::Off);
        CHECK(CoopLocalLayer::ResultLine(s.Result()).empty());
    }
}

TEST_CASE("local layers: UI_3D's set-up is not ours, Main after it still gets its views") {
    SetUpGame f;
    f.World(kDesc, 1);
    CoopLocalLayer::SetUp s(f.Make(), 2);
    s.AtSetUp(kDesc);
    CHECK(f.calls.empty());
    CHECK(s.Result().state == CoopLocalLayer::SetUpResult::State::Off);
    f.Put32(kDesc + CoopLocalLayer::kDescScene, 0);
    s.AtSetUp(kDesc);
    CHECK(s.Result().state == CoopLocalLayer::SetUpResult::State::On);
}

TEST_CASE("local layers: every failure leaves the game's one view and says why once") {
    SUBCASE("Main already lists two layers") {
        SetUpGame f;
        f.World(kDesc, 0, 2);
        CoopLocalLayer::SetUp s(f.Make(), 2);
        s.AtSetUp(kDesc);
        CHECK(s.Result().state == CoopLocalLayer::SetUpResult::State::Failed);
        CHECK(f.calls.empty());
        CHECK(f.Get(kDesc + CoopLocalLayer::kDescCount, 4) == 2);
    }
    SUBCASE("layer id 1 is taken") {
        SetUpGame f;
        f.World(kDesc);
        f.Put64(kArray + 8, 0x1234000);
        CoopLocalLayer::SetUp s(f.Make(), 2);
        s.AtSetUp(kDesc);
        CHECK(s.Result().state == CoopLocalLayer::SetUpResult::State::Failed);
        CHECK(f.calls.empty());
        CHECK(f.Get(kDesc + CoopLocalLayer::kDescCount, 4) == 1);
    }
    SUBCASE("the maker makes nothing") {
        SetUpGame f;
        f.World(kDesc);
        f.maker_fails = true;
        CoopLocalLayer::SetUp s(f.Make(), 4);
        s.AtSetUp(kDesc);
        REQUIRE(s.Result().state == CoopLocalLayer::SetUpResult::State::Failed);
        CHECK(f.Get(kDesc + CoopLocalLayer::kDescCount, 4) == 1);
        CHECK(f.Get(kDesc + CoopLocalLayer::kDescLayers + 8, 8) == 0);
        CHECK(CoopLocalLayer::ResultLine(s.Result()).rfind("failed: ", 0) == 0);
        REQUIRE(f.log.size() == 1);
        CHECK(f.log[0].find("own windows") != std::string::npos);
        s.AtSetUp(kDesc);
        CHECK(f.log.size() == 1);
    }
}

TEST_CASE("local views: the game's picture changes size during a split: the new size is split") {
    Game g;
    Views views(g.Memory());
    views.Step(Want{2, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 640, 720});
    g.Set(kLayer + CoopLocalView::kLayerRect, Rect{0, 0, 1920, 1080});   // (the game: a new render size)
    views.Step(Want{2, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 960, 1080});
    REQUIRE(views.Whole().has_value());
    CHECK(*views.Whole() == Rect{0, 0, 1920, 1080});
    REQUIRE(views.ViewRect(1).has_value());
    CHECK(*views.ViewRect(1) == Rect{960, 0, 1920, 1080});
    CHECK_FALSE(views.ViewRect(2).has_value());
    // The split ends: the new whole picture is given back, not the old one.
    views.Step(Want{0, Split::Side});
    CHECK(g.LayerRect() == Rect{0, 0, 1920, 1080});
    CHECK_FALSE(views.ViewRect(0).has_value());
}

namespace {
constexpr std::uint64_t kLayer1 = 0x9500000, kLayer2 = 0x9600000;
constexpr std::uint64_t kCam0 = 0x9700000, kCam1 = 0x9710000, kCam2 = 0x9720000;
constexpr std::uint64_t kProj1 = 0x9800000;
// Player 1's layer and two more in the renderer (ids 1 and 2), each with a camera; layer 1 with a projection.
void ThreeLayers(Game& g) {
    g.Set<std::uint64_t>(kArray + 8, kLayer1);
    g.Set<std::uint64_t>(kArray + 16, kLayer2);
    const std::vector<std::uint8_t> zeros(160, 0);
    for (const auto& [layer, cam] : {std::pair{kLayer, kCam0}, std::pair{kLayer1, kCam1}, std::pair{kLayer2, kCam2}}) {
        if (layer != kLayer) g.Set(layer + CoopLocalView::kLayerRect, Rect{0, 0, 1280, 720});
        g.Set<std::uint64_t>(layer + CoopLocalView::kLayerCamera, cam);
        g.Put(cam, zeros.data(), zeros.size());
    }
    g.Set<std::uint64_t>(kLayer1 + CoopLocalView::kLayerProjection, kProj1);
    g.Set<std::uint8_t>(kProj1 + CoopLocalView::kProjectionDirty, 0);
    g.Set<float>(kProj1 + CoopLocalView::kProjectionRatio, 0.0f);
    g.Set<std::uint64_t>(kLayer2 + CoopLocalView::kLayerProjection, 0);
    // player 1's camera: something to copy
    for (int i = 0; i < 12; i++) g.Set<float>(kCam0 + CoopLocalView::kCameraMatrix + 4 * i, 0.5f + static_cast<float>(i));
    g.Set<double>(kCam0 + CoopLocalView::kCameraEye, 7.0);
    g.Set<double>(kCam0 + CoopLocalView::kCameraTarget + 16, 9.0);
}
constexpr double kPi = 3.14159265358979323846;
}  // namespace

TEST_CASE("local views: three players: the other layers get their quarters, one camera behind its Link, one player 1's") {
    Game g;
    ThreeLayers(g);
    CoopLocalView::Others others(g.Memory());
    others.Use({kLayer1, kLayer2});
    CoopLocalView::Body two;
    two.at = {10.0f, 2.0f, -4.0f};
    two.rotation = {0, 0, 1, 0, 1, 0, -1, 0, 0};   // (facing +x: column 2 is (1, 0, 0))
    others.Step(3, Split::Side, Rect{0, 0, 1280, 720}, {two, std::nullopt});
    CHECK(g.Get<Rect>(kLayer1 + CoopLocalView::kLayerRect) == Rect{640, 0, 1280, 360});
    CHECK(g.Get<Rect>(kLayer2 + CoopLocalView::kLayerRect) == Rect{320, 360, 960, 720});
    CHECK(g.Get<float>(kProj1 + CoopLocalView::kProjectionRatio) == doctest::Approx(640.0 / 360.0));
    CHECK(g.Get<std::uint8_t>(kProj1 + CoopLocalView::kProjectionDirty) == 1);
    // player 2's camera: behind its Link (it faces +x, so the eye is at -x), above it, looking at it
    CHECK(g.Get<double>(kCam1 + CoopLocalView::kCameraEye) == doctest::Approx(10.0 - CoopLocalView::kBehind));
    CHECK(g.Get<double>(kCam1 + CoopLocalView::kCameraEye + 8) == doctest::Approx(2.0 + CoopLocalView::kAbove));
    CHECK(g.Get<double>(kCam1 + CoopLocalView::kCameraEye + 16) == doctest::Approx(-4.0));
    CHECK(g.Get<double>(kCam1 + CoopLocalView::kCameraTarget) == doctest::Approx(10.0));
    CHECK(g.Get<double>(kCam1 + CoopLocalView::kCameraTarget + 8) == doctest::Approx(2.0 + CoopLocalView::kLookAbove));
    // player 3 has no Link yet: its layer shows what player 1's camera shows
    for (int i = 0; i < 12; i++)
        CHECK(g.Get<float>(kCam2 + CoopLocalView::kCameraMatrix + 4 * i) == doctest::Approx(0.5f + static_cast<float>(i)));
    CHECK(g.Get<double>(kCam2 + CoopLocalView::kCameraEye) == doctest::Approx(7.0));
    CHECK(g.Get<double>(kCam2 + CoopLocalView::kCameraTarget + 16) == doctest::Approx(9.0));
    // already right: the rects are not written again
    g.Set<std::uint8_t>(kProj1 + CoopLocalView::kProjectionDirty, 0);
    others.Step(3, Split::Side, Rect{0, 0, 1280, 720}, {two, std::nullopt});
    CHECK(g.Get<Rect>(kLayer1 + CoopLocalView::kLayerRect) == Rect{640, 0, 1280, 360});
    CHECK(g.Get<std::uint8_t>(kProj1 + CoopLocalView::kProjectionDirty) == 0);
}

TEST_CASE("local views: the camera turns after its Link a part each frame, the short way round") {
    CHECK(CoopLocalView::TurnToward(0.0, 1.0, 0.5) == doctest::Approx(0.5));
    // from just under +pi to just over -pi: a small turn, not the long way
    CHECK(CoopLocalView::TurnToward(3.0, -3.0, 1.0) == doctest::Approx(3.0 + (2 * kPi - 6.0)));
    Game g;
    ThreeLayers(g);
    CoopLocalView::Others others(g.Memory());
    others.Use({kLayer1});
    CoopLocalView::Body b;   // (facing +z)
    others.Step(2, Split::Side, Rect{0, 0, 1280, 720}, {b});
    CHECK(g.Get<double>(kCam1 + CoopLocalView::kCameraEye + 16) == doctest::Approx(-CoopLocalView::kBehind));
    b.rotation = {0, 0, 1, 0, 1, 0, -1, 0, 0};   // (it turns to face +x at once: the camera follows a part)
    others.Step(2, Split::Side, Rect{0, 0, 1280, 720}, {b});
    const double yaw = CoopLocalView::kTurn * kPi / 2;
    CHECK(g.Get<double>(kCam1 + CoopLocalView::kCameraEye) == doctest::Approx(-std::sin(yaw) * CoopLocalView::kBehind));
    CHECK(g.Get<Rect>(kLayer1 + CoopLocalView::kLayerRect) == Rect{640, 0, 1280, 720});
}

TEST_CASE("local views: a layer the renderer no longer holds is never written, and said once") {
    Game g;
    ThreeLayers(g);
    CoopLocalView::Others others(g.Memory());
    others.Use({kLayer1, kLayer2});
    g.Set<std::uint64_t>(kArray + 8, 0);   // (layer 1 gone)
    const int writes = g.writes;
    others.Step(2, Split::Side, Rect{0, 0, 1280, 720}, {std::nullopt, std::nullopt});
    CHECK(g.Get<Rect>(kLayer1 + CoopLocalView::kLayerRect) == Rect{0, 0, 1280, 720});
    CHECK(g.writes > writes);   // (layer 2 still gets player 1's camera)
    const std::size_t said = g.log.size();
    others.Step(2, Split::Side, Rect{0, 0, 1280, 720}, {std::nullopt, std::nullopt});
    CHECK(g.log.size() == said);
    // nothing to use: nothing at all
    CoopLocalView::Others none(g.Memory());
    const int now = g.writes;
    none.Step(2, Split::Side, Rect{0, 0, 1280, 720}, {});
    CHECK(g.writes == now);
}

TEST_CASE("local layers: a later Main set-up gets the same layers again, never new ones, gone layers: one view") {
    SetUpGame f;
    f.World(kDesc);
    CoopLocalLayer::SetUp s(f.Make(), 3);
    s.AtSetUp(kDesc);
    REQUIRE(s.Result().state == CoopLocalLayer::SetUpResult::State::On);
    // the renderer holds them under their ids (as the game's maker does)
    f.Put64(kArray + 8, s.Result().layers[0]);
    f.Put64(kArray + 16, s.Result().layers[1]);
    const std::size_t calls = f.calls.size();
    constexpr std::uint64_t kDesc2 = 0xE100000;
    f.Put32(kDesc2 + CoopLocalLayer::kDescCount, 1);
    f.Put32(kDesc2 + CoopLocalLayer::kDescScene, 0);
    for (int i = 0; i < 16; i++) f.Put64(kDesc2 + CoopLocalLayer::kDescLayers + 8 * i, i == 0 ? kLayer : 0);
    s.AtSetUp(kDesc2);
    CHECK(f.calls.size() == calls);
    CHECK(f.Get(kDesc2 + CoopLocalLayer::kDescCount, 4) == 3);
    CHECK(f.Get(kDesc2 + CoopLocalLayer::kDescLayers + 8, 8) == s.Result().layers[0]);
    CHECK(f.Get(kDesc2 + CoopLocalLayer::kDescLayers + 16, 8) == s.Result().layers[1]);
    // gone from the renderer: the new scene keeps its one view
    f.Put64(kArray + 16, 0);
    f.Put32(kDesc2 + CoopLocalLayer::kDescCount, 1);
    s.AtSetUp(kDesc2);
    CHECK(f.Get(kDesc2 + CoopLocalLayer::kDescCount, 4) == 1);
    CHECK(f.calls.size() == calls);
}
