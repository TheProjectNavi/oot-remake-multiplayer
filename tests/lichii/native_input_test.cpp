// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real second Player's input on the wire (coop_native_input.h, PLAYER_INPUT; docs/native-player.md step 2).
#include <doctest/doctest.h>

#include <cmath>
#include <optional>

#include "coop/protocol/codec.hpp"
#include "coop_native_input.h"

namespace proto = coop::protocol;
using namespace CoopNativeInput;

namespace {

// Each frame is told apart by its move stick x (Id): the copy gets no button (MovementOnly).
Frame Held(std::uint16_t hold, std::optional<float> x = std::nullopt, float y = 0.0f) {
    Frame f;
    f.held = hold;
    f.sticks = {x ? *x : hold * 0.001f, y, 0.5f, -0.5f};
    return f;
}

int Id(const Frame& f) { return static_cast<int>(std::lround(f.sticks[0] * 1000.0f)); }

Frame Pressed(std::uint16_t edge) {
    Frame f;
    f.pressed = edge;
    f.sticks[0] = edge * 0.001f;
    return f;
}

bool Encodes(const proto::PlayerInput& m) {
    std::vector<std::uint8_t> out;
    return proto::encode(proto::Message{m}, out) == proto::Error::none;
}

// A camera looking along `yaw` (radians) on the ground: forward (sin, cos), right turned a quarter from it.
View Looking(float yaw) {
    return View{std::cos(yaw), -std::sin(yaw), std::sin(yaw), std::cos(yaw)};
}

}  // namespace

TEST_CASE("native input: every frame arrives once, in order, over repeated and lost messages") {
    Sender s;
    Receiver r;
    const View none{};
    CHECK_FALSE(s.Make(none).has_value());  // nothing new: nothing sent

    s.Push({Held(1), Pressed(4)});
    auto m1 = s.Make(none);
    REQUIRE(m1);
    CHECK(m1->sequence == 0);
    auto got = r.Accept(*m1, none);
    REQUIRE(got.size() == 2);
    CHECK(Id(got[0]) == 1);
    CHECK(Id(got[1]) == 4);

    s.Push({Held(2)});
    auto m2 = s.Make(none);
    REQUIRE(m2);
    CHECK(m2->sequence == 0);  // the two frames before again, then the new one
    REQUIRE(Encodes(*m2));
    got = r.Accept(*m2, none);
    REQUIRE(got.size() == 1);  // the press is not given twice
    CHECK(Id(got[0]) == 2);
    CHECK(r.Accept(*m2, none).empty());  // the same message again: nothing

    // m3 is lost; m4 still carries m3's frame.
    s.Push({Pressed(8)});
    auto m3 = s.Make(none);
    s.Push({Held(3)});
    auto m4 = s.Make(none);
    REQUIRE(m3);
    REQUIRE(m4);
    got = r.Accept(*m4, none);
    REQUIRE(got.size() == 2);
    CHECK(Id(got[0]) == 8);
    CHECK(Id(got[1]) == 3);
    CHECK(r.Accept(*m3, none).empty());  // m3 late: already given
    CHECK(r.Next() == 5);

    // Two lost in a row: the frames between are gone, the newest still come.
    s.Push({Held(4)});
    (void)s.Make(none);
    s.Push({Held(5)});
    (void)s.Make(none);
    s.Push({Held(6)});
    got = r.Accept(*s.Make(none), none);
    REQUIRE(got.size() == 2);
    CHECK(Id(got[0]) == 5);
    CHECK(Id(got[1]) == 6);
}

TEST_CASE("native input: a stall gives up the oldest frames, never more than one message holds") {
    Sender s;
    std::vector<Frame> many;
    for (int i = 0; i < 100; ++i) many.push_back(Held(static_cast<std::uint16_t>(i)));
    s.Push(many);
    auto m = s.Make(View{});
    REQUIRE(m);
    CHECK(m->frames[0] == Sender::kMaxFrames);
    CHECK(m->sequence == 100 - Sender::kMaxFrames);
    CHECK(Encodes(*m));
    Receiver r;
    const auto got = r.Accept(*m, View{});
    REQUIRE(got.size() == Sender::kMaxFrames);
    CHECK(Id(got.back()) == 99);
}

TEST_CASE("native input: a sender that starts again is followed, not ignored") {
    Sender a;
    Receiver r;
    for (int i = 0; i < 50; ++i) {
        a.Push(std::vector<Frame>(20, Held(1)));
        (void)r.Accept(*a.Make(View{}), View{});
    }
    CHECK(r.Next() == 1000);
    Sender b;  // a rejoin: its count starts at 0
    b.Push({Held(7)});
    const auto got = r.Accept(*b.Make(View{}), View{});
    REQUIRE(got.size() == 1);
    CHECK(Id(got[0]) == 7);
}

TEST_CASE("native input: the camera stick never reaches the copy, the move stick keeps its world direction") {
    Sender s;
    Receiver r;
    // The sender looks along +z and pushes straight up (forward): the world direction is +z.
    s.Push({Held(0, 0.0f, 1.0f)});
    const auto m = s.Make(Looking(0.0f));
    REQUIRE(m);
    // We look along +x: +z is to our left... or right, whatever the handedness: the stick must give +z back.
    const View ours = Looking(1.5707963f);
    const auto got = r.Accept(*m, ours);
    REQUIRE(got.size() == 1);
    CHECK(got[0].sticks[2] == 0.0f);
    CHECK(got[0].sticks[3] == 0.0f);
    const float wx = got[0].sticks[0] * ours[0] + got[0].sticks[1] * ours[2];
    const float wz = got[0].sticks[0] * ours[1] + got[0].sticks[1] * ours[3];
    CHECK(wx == doctest::Approx(0.0f).epsilon(0.001));
    CHECK(wz == doctest::Approx(1.0f).epsilon(0.001));

    // No camera on either side: the stick as it came.
    Frame f = Held(0, 0.3f, -0.4f);
    Restick(f, View{}, ours);
    CHECK(f.sticks[0] == 0.3f);
    CHECK(f.sticks[1] == -0.4f);
}

TEST_CASE("native input: a camera's ground directions from its matrix") {
    std::array<float, 16> m{};
    m[0] = 2.0f;   // clip x grows with world x
    m[14] = 3.0f;  // clip w grows with world z
    const auto v = ViewOf(m);
    REQUIRE(v);
    CHECK((*v)[0] == 1.0f);
    CHECK((*v)[1] == 0.0f);
    CHECK((*v)[2] == 0.0f);
    CHECK((*v)[3] == 1.0f);
    std::array<float, 16> down{};
    down[0] = 1.0f;
    down[13] = 1.0f;  // looking straight down: no forward on the ground
    CHECK_FALSE(ViewOf(down).has_value());
}

// Row 11 P6: a copy must never open a door, start a talk, play the Ocarina or use an item of this game's save.
TEST_CASE("native input: a copy gets its move stick only, no button and no camera stick, sent or received") {
    Frame all;
    all.pressed = 0xffff;
    all.held = 0xffff;
    all.released = 0xff;
    all.sticks = {0.25f, -0.75f, 1.0f, -1.0f};
    const Frame m = CoopPlayerInput::MovementOnly(all);
    CHECK(m.pressed == 0);
    CHECK(m.held == 0);
    CHECK(m.released == 0);
    CHECK((m.sticks == std::array<float, 4>{0.25f, -0.75f, 0.0f, 0.0f}));
    CHECK(m.Level());

    // Each button bit alone, as pressed, held and released: nothing of it is sent.
    for (int bit = 0; bit < 16; ++bit) {
        Sender s;
        Frame f;
        f.pressed = static_cast<std::uint16_t>(1u << bit);
        f.held = static_cast<std::uint16_t>(1u << bit);
        f.released = bit < 8 ? static_cast<std::uint8_t>(1u << bit) : 0;
        f.sticks = {0.5f, 0.5f, 0.5f, 0.5f};
        s.Push({f});
        const auto msg = s.Make(View{});
        REQUIRE(msg);
        const auto sent = CoopPlayerInput::DecodeBatch(msg->frames.data(), msg->frames.size());
        REQUIRE(sent);
        REQUIRE(sent->size() == 1);
        INFO("bit " << bit);
        CHECK((*sent)[0].pressed == 0);
        CHECK((*sent)[0].held == 0);
        CHECK((*sent)[0].released == 0);
        CHECK((*sent)[0].sticks[2] == 0.0f);
        CHECK((*sent)[0].sticks[0] == 0.5f);
    }

    // A message from a game without the mask (an older or changed build): the receiver drops the buttons too.
    proto::PlayerInput raw;
    raw.player_number = 2;
    raw.sequence = 0;
    raw.frames = CoopPlayerInput::EncodeBatch({all, all});
    Receiver r;
    const auto got = r.Accept(raw, View{});
    REQUIRE(got.size() == 2);
    for (const Frame& f : got) {
        CHECK(f.pressed == 0);
        CHECK(f.held == 0);
        CHECK(f.released == 0);
        CHECK(f.sticks[2] == 0.0f);
        CHECK(f.sticks[3] == 0.0f);
    }
}
