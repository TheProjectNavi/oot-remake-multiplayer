// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <utility>
#include <string>
#include <vector>

#include "coop_as_vars.h"

namespace {

// A fake guest memory of 4 KiB pages: a read is false outside a page that was written.
struct Memory {
    std::map<std::uint64_t, std::array<std::uint8_t, 0x1000>> pages;

    void Write(std::uint64_t at, const void* in, std::size_t size) {
        const auto* b = static_cast<const std::uint8_t*>(in);
        for (std::size_t i = 0; i < size; ++i) {
            auto& page = pages[(at + i) & ~0xfffull];
            page[(at + i) & 0xfff] = b[i];
        }
    }
    void Word(std::uint64_t at, std::uint64_t v) { Write(at, &v, sizeof(v)); }
    void Float(std::uint64_t at, float v) { Write(at, &v, sizeof(v)); }
    CoopAsVars::Probe::Read Reader() const {
        return [this](std::uint64_t at, void* out, std::size_t size) {
            auto* b = static_cast<std::uint8_t*>(out);
            for (std::size_t i = 0; i < size; ++i) {
                const auto it = pages.find((at + i) & ~0xfffull);
                if (it == pages.end()) return false;
                b[i] = it->second[(at + i) & 0xfff];
            }
            return true;
        };
    }
};

constexpr std::uint64_t kOurs = 0x100000000ull;      // our Link's AS controller
constexpr std::uint64_t kOurVars = 0x100010000ull;   // a block it points to (+0x58), the variables at +0x20
constexpr std::uint64_t kPuppet = 0x200000000ull;    // a puppet's controller, the same shape
constexpr std::uint64_t kPuppetVars = 0x200010000ull;

}  // namespace

TEST_CASE("as-vars probe: the word that follows our speed is named by its path, and read on a puppet") {
    Memory m;
    m.Word(kOurs + 0x58, kOurVars);
    m.Float(kOurVars + 0x0, 0.0f);
    m.Word(kPuppet + 0x58, kPuppetVars);
    m.Float(kPuppetVars + 0x0, 0.0f);
    m.Float(kPuppetVars + 0x24, 0.0f);  // nothing writes it on the puppet
    CoopAsVars::Probe probe;
    std::vector<std::string> lines;
    float x = 0.0f;
    std::uint64_t now = 1000;
    for (int i = 0; i < 120; ++i) {
        // stand, walk, run, in turn: 0, 1.5, 5 m/s
        const float speed = (i / 10) % 3 == 0 ? 0.0f : (i / 10) % 3 == 1 ? 1.5f : 5.0f;
        x += speed * 0.1f;
        m.Float(kOurVars + 0x24, speed / 5.0f);    // a stick length 0 to 1
        m.Float(kOurVars + 0x28, (i % 7) * 1.0f);  // noise
        const auto got = probe.Look(m.Reader(), kOurs, {x, 0.0f, 0.0f}, now, {{"P2 CoopPuppet_Child_C003", kPuppet}});
        lines.insert(lines.end(), got.begin(), got.end());
        now += 100;
    }
    REQUIRE(!probe.Best().empty());
    const CoopAsVars::Spot best = probe.Best().front();
    CHECK(CoopAsVars::SpotText(best) == "ctl+0x58>:+0x24");
    bool puppet_line = false;
    for (const auto& line : lines) {
        if (line.rfind("P2 CoopPuppet_Child_C003:", 0) == 0) {
            puppet_line = true;
            CHECK(line.find("ctl+0x58>:+0x24 0.000") != std::string::npos);
        }
    }
    CHECK(puppet_line);
}

TEST_CASE("as-vars probe: no controller, no lines, standing still, no report") {
    Memory m;
    m.Word(kOurs + 0x58, kOurVars);
    CoopAsVars::Probe probe;
    CHECK(probe.Look(m.Reader(), 0, {0, 0, 0}, 1000, {}).empty());
    std::uint64_t now = 1000;
    std::size_t reports = 0;
    for (int i = 0; i < 100; ++i) {
        for (const auto& line : probe.Look(m.Reader(), kOurs, {0, 0, 0}, now, {})) {
            reports += line.find("reads, our speed") != std::string::npos;
        }
        now += 100;
    }
    CHECK(reports == 0);
}

TEST_CASE("as-vars writer: a character's AS gets each name's handle once, then the changed values (row 307)") {
    Memory m;
    constexpr std::uint64_t actor = 0x10000, comps = 0x11000, comp = 0x12000, inner = 0x13000, ctl = 0x14000;
    constexpr std::uint64_t as = 0x15000, vt = 0x16000, block = 0x17000;
    m.Word(actor + 0x270, comps);
    m.Word(comps + 0x40, comp);
    m.Word(comp + 0x18, inner);
    m.Word(inner + 0x18, ctl);
    m.Word(ctl + 0x40, as);
    m.Word(as, vt);
    m.Word(vt + 0x80, 0xf32500);
    m.Word(vt + 0x88, 0xb00500);
    m.Word(vt + 0x2f8, 0xf32400);
    m.Word(vt + 0x300, 0xb00400);
    m.Word(vt + 0x70, 0x532500);   // row 324: s32 set (hold-c: the s32 group's slots, not vt+0x78 / vt+0x2f0)
    m.Word(vt + 0x2e8, 0x532400);  // row 324: s32 name lookup
    static_assert(CoopAsVars::kVtS32Set == 0x70 && CoopAsVars::kVtS32Handle == 0x2e8);
    m.Word(block, 0);
    const auto read = m.Reader();
    const CoopAsVars::Writer::Write write = [&m](std::uint64_t at, const void* in, std::size_t size) {
        m.Write(at, in, size);
        return true;
    };
    CoopAsVars::Writer w;
    CHECK(CoopAsVars::Writer::AsOf(read, actor) == as);
    CHECK_FALSE(w.Next(read, write, actor, block, std::nullopt, 1));  // an older sender: nothing
    // Row 324: ServiceWait (the idle fidget) rides in the same bits.
    const coop::protocol::AsVars v{1.0f, 6.25f, 6.5f,
                                   static_cast<std::uint8_t>(coop::protocol::kAsVarDash | coop::protocol::kAsVarServiceWait),
                                   std::nullopt, std::nullopt};
    // Lookups: f32 names through vt+0x2f8, bools through vt+0x300, x1 = the cell holding the name's address.
    // XZSpeed and the bools after ServiceWait are not in this AS.
    std::array<std::uint32_t, CoopAsVars::kVars> handles{};
    handles.fill(0xffffffffu);
    handles[0] = 7;
    handles[1] = 9;
    handles[3] = 3;  // IsLeftStickInput
    handles[4] = 4;  // IsDash
    handles[5] = 5;  // ServiceWait
    std::uint64_t frame = 10;
    // (row 501: EquipShield, the last, is a carry-only variable: a character's puppet never looks it up)
    static_assert(CoopAsVars::IsCarryOnlyVar(CoopAsVars::kVars - 1));
    for (std::size_t i = 0; i + 1 < CoopAsVars::kVars; ++i) {
        if (i % 2 == 0) ++frame;  // two calls a frame
        const auto a = w.Next(read, write, actor, block, v, frame);
        REQUIRE(a);
        CHECK(a->function == (CoopAsVars::IsInt(i) ? 0x532400u : CoopAsVars::IsBool(i) ? 0xb00400u : 0xf32400u));
        CHECK(a->x0 == as);
        CHECK(a->x1 == block + CoopAsVars::block::kNamePtr);
        std::uint64_t text_at = 0;
        REQUIRE(read(a->x1, &text_at, 8));
        char name[0x20] = {};
        REQUIRE(read(text_at, name, sizeof name));
        CHECK(std::string(name) == std::string(CoopAsVars::NameOf(i)));
        CHECK_FALSE(w.Finish(handles[i]).empty());
        if (i % 2 == 1) CHECK_FALSE(w.Next(read, write, actor, block, v, frame));  // the frame's 2 are used
    }
    CHECK(w.Handle(2) == -1);
    CHECK(w.Handle(6) == -1);
    // Values: five (XZSpeed and the missing bools skipped), f32 by vt+0x80 with s0, bools by vt+0x88 with x2.
    std::vector<CoopAsVars::Ask> asks;
    for (int k = 0; k < 5; ++k) {
        const auto a = w.Next(read, write, actor, block, v, ++frame);
        REQUIRE(a);
        asks.push_back(*a);
        w.Finish(0);
    }
    CHECK_FALSE(w.Next(read, write, actor, block, v, ++frame));  // all written, none changed
    CHECK(asks[0].function == 0xf32500u);
    CHECK(asks[0].x1 == 7);
    CHECK(asks[0].s0 == 1.0f);
    CHECK(asks[1].x1 == 9);
    CHECK(asks[1].s0 == 6.25f);
    CHECK(asks[2].function == 0xb00500u);
    CHECK(asks[2].x1 == 3);
    CHECK(asks[2].x2 == 0);  // not IsLeftStickInput
    CHECK(asks[3].x1 == 4);
    CHECK(asks[3].x2 == 1);  // IsDash
    CHECK(asks[4].x1 == 5);
    CHECK(asks[4].x2 == 1);  // ServiceWait (row 324)
    // A changed value is written again, alone.
    auto v2 = v;
    v2.linear_vel_xz = 2.0f;
    const auto again = w.Next(read, write, actor, block, v2, ++frame);
    REQUIRE(again);
    CHECK(again->x1 == 9);
    CHECK(again->s0 == 2.0f);
    w.Finish(0);
    // The idle fidget ends: ServiceWait written 0, alone.
    v2.bits = coop::protocol::kAsVarDash;
    const auto idle = w.Next(read, write, actor, block, v2, ++frame);
    REQUIRE(idle);
    CHECK(idle->x1 == 5);
    CHECK(idle->x2 == 0);
    w.Finish(0);
    CHECK_FALSE(w.Next(read, write, actor, block, v2, ++frame));
    // A new AS (the actor swapped): every name is looked up again.
    m.Word(ctl + 0x40, as + 0x800);
    m.Word(as + 0x800, vt);
    const auto look = w.Next(read, write, actor, block, v2, ++frame);
    REQUIRE(look);
    CHECK(look->function == 0xf32400u);
    CHECK(look->x0 == as + 0x800);
}

TEST_CASE("as-vars writer: WaitServiceType (the idle fidget's pick) is written by the s32 setter when sent (row 324)") {
    Memory m;
    constexpr std::uint64_t actor = 0x10000, comps = 0x11000, comp = 0x12000, inner = 0x13000, ctl = 0x14000;
    constexpr std::uint64_t as = 0x15000, vt = 0x16000, block = 0x17000;
    m.Word(actor + 0x270, comps);
    m.Word(comps + 0x40, comp);
    m.Word(comp + 0x18, inner);
    m.Word(inner + 0x18, ctl);
    m.Word(ctl + 0x40, as);
    m.Word(as, vt);
    m.Word(vt + 0x80, 0xf32500);
    m.Word(vt + 0x88, 0xb00500);
    m.Word(vt + 0x70, 0x532500);
    m.Word(vt + 0x2f8, 0xf32400);
    m.Word(vt + 0x300, 0xb00400);
    m.Word(vt + 0x2e8, 0x532400);
    m.Word(block, 0);
    const auto read = m.Reader();
    const CoopAsVars::Writer::Write write = [&m](std::uint64_t at, const void* in, std::size_t size) {
        m.Write(at, in, size);
        return true;
    };
    static_assert(CoopAsVars::kIntVars == 4);
    static_assert(CoopAsVars::NameOf(CoopAsVars::kIntsAt) == "WaitServiceType");
    static_assert(CoopAsVars::IsInt(CoopAsVars::kIntsAt));
    static_assert(!CoopAsVars::IsBool(CoopAsVars::kIntsAt));
    CoopAsVars::Writer w;
    coop::protocol::AsVars v{};
    v.ints = std::array<std::int32_t, CoopAsVars::kIntVars>{3};
    std::uint64_t frame = 10;
    // Every name looked up (but EquipShield, row 501); only WaitServiceType is in this AS (handle 16).
    for (std::size_t i = 0; i + 1 < CoopAsVars::kVars; ++i) {
        const auto a = w.Next(read, write, actor, block, v, ++frame);
        REQUIRE(a);
        w.Finish(i == CoopAsVars::kIntsAt ? 16u : 0xffffffffu);
    }
    const auto set = w.Next(read, write, actor, block, v, ++frame);
    REQUIRE(set);
    CHECK(set->function == 0x532500u);
    CHECK(set->x0 == as);
    CHECK(set->x1 == 16);
    CHECK(set->x2 == 3);
    w.Finish(0);
    CHECK_FALSE(w.Next(read, write, actor, block, v, ++frame));  // unchanged
    // An older sender (no ints): the puppet's value is left alone.
    coop::protocol::AsVars old_sender{};
    CHECK_FALSE(w.Next(read, write, actor, block, old_sender, ++frame));
    // Another fidget, then none (-1 is a valid s32).
    v.ints = std::array<std::int32_t, CoopAsVars::kIntVars>{-1};
    const auto again = w.Next(read, write, actor, block, v, ++frame);
    REQUIRE(again);
    CHECK(again->x2 == 0xffffffffu);
    // carry-walk-fable-4: a real Player that holds gets the carry variables only (carry_only), as sampled;
    // a value an older sender did not send (kAsVarIntUnsent) is never written. Row 501 (design-fix-501 F4): WeaponType
    // and EquipShield are carry variables too (EquipShield needs as_move: none sent here).
    {
        CoopAsVars::Writer c;
        coop::protocol::AsVars s{};
        s.ints = std::array<std::int32_t, CoopAsVars::kIntVars>{2, 5, 3, 1};
        std::uint64_t f = 100;
        CHECK_FALSE(c.CarryWritten(s));  // carry-leftovers-0131: names not looked up yet
        constexpr std::array<std::uint32_t, 4> kCarryHandles{22, 30, 31, 41};
        for (int k = 0; k < 4; ++k) {  // four lookups only: LiftableType, UsingItem, WeaponType, EquipShield
            const auto a = c.Next(read, write, actor, block, s, ++f, true);
            REQUIRE(a);
            CHECK(a->function == (k == 3 ? 0xb00400u : 0x532400u));
            c.Finish(kCarryHandles[static_cast<std::size_t>(k)]);
        }
        CHECK(c.Handle(CoopAsVars::kLiftableTypeVar) == 22);
        CHECK(c.Handle(CoopAsVars::kUsingItemVar) == 30);
        CHECK(c.Handle(CoopAsVars::kWeaponTypeVar) == 31);
        CHECK(c.Handle(CoopAsVars::kEquipShieldVar) == 41);
        CHECK(c.Handle(CoopAsVars::kIntsAt) == CoopAsVars::Writer::kUnknown);  // WaitServiceType: not asked
        const auto l = c.Next(read, write, actor, block, s, ++f, true);
        REQUIRE(l);
        CHECK(l->x1 == 22);
        CHECK(l->x2 == 5);
        c.Finish(0);
        const auto u = c.Next(read, write, actor, block, s, ++f, true);
        REQUIRE(u);
        CHECK(u->x1 == 30);
        CHECK(u->x2 == 3);
        c.Finish(0);
        const auto wt = c.Next(read, write, actor, block, s, ++f, true);  // row 501 F4a: WeaponType as sampled
        REQUIRE(wt);
        CHECK(wt->x1 == 31);
        CHECK(wt->x2 == 1);
        CHECK_FALSE(c.CarryWritten(s));  // WeaponType's set asked, not finished
        c.Finish(0);
        CHECK(c.CarryWritten(s));
        CHECK_FALSE(c.Next(read, write, actor, block, s, ++f, true));  // all written: nothing more
        s.ints = std::array<std::int32_t, CoopAsVars::kIntVars>{2, 8, coop::protocol::kAsVarIntUnsent, 1};
        CHECK_FALSE(c.CarryWritten(s));  // the sampled 8 is not on it yet: the mirror stays on
        const auto back = c.Next(read, write, actor, block, s, ++f, true);  // the carry over: 8 = nothing held
        REQUIRE(back);
        CHECK(back->x1 == 22);
        CHECK(back->x2 == CoopAsVars::kLiftableNothing);
        c.Finish(0);
        CHECK(c.CarryWritten(s));  // UsingItem unsent counts as nothing to write: the mirror may end
        CHECK_FALSE(c.Next(read, write, actor, block, s, ++f, true));  // UsingItem unsent: left alone
        c.ReassertCarry();  // review carry-design-a: written again though the value did not change
        // (both sent carry variables again, LiftableType 8 and WeaponType 1, in the writer's round order)
        std::set<std::pair<std::uint64_t, std::uint64_t>> again_written;
        for (int k = 0; k < 2; ++k) {
            const auto re = c.Next(read, write, actor, block, s, ++f, true);
            REQUIRE(re);
            again_written.insert({re->x1, re->x2});
            c.Finish(0);
        }
        CHECK(again_written == std::set<std::pair<std::uint64_t, std::uint64_t>>{{22, 8}, {31, 1}});
        CHECK_FALSE(c.Next(read, write, actor, block, s, ++f, true));
        // Row 501 R1: EquipShield (as_move bit 7) is written in a carry only (in_carry), never after it, and the
        // after-the-carry end (CarryWritten) does not wait for it.
        coop::protocol::AsMove mv;
        mv.bits = 0;  // EquipShield false (also what an older sender's missing bit reads as)
        s.move = mv;
        CHECK_FALSE(c.Next(read, write, actor, block, s, ++f, true));  // after the carry: nothing for it
        CHECK(c.CarryWritten(s));
        const auto sh = c.Next(read, write, actor, block, s, ++f, true, true);  // in the carry
        REQUIRE(sh);
        CHECK(sh->function == 0xb00500u);
        CHECK(sh->x1 == 41);
        CHECK(sh->x2 == 0);
        c.Finish(0);
        CHECK_FALSE(c.Next(read, write, actor, block, s, ++f, true, true));
        s.move->bits = 1u << 7;  // its player's EquipShield true: written again in the carry only
        CHECK_FALSE(c.Next(read, write, actor, block, s, ++f, true));
        const auto sh2 = c.Next(read, write, actor, block, s, ++f, true, true);
        REQUIRE(sh2);
        CHECK(sh2->x2 == 1);
        c.Finish(0);
    }
}

TEST_CASE("as-vars writer: Move's other variables (the full-stick run's rate, row 380) are written when sent") {
    Memory m;
    constexpr std::uint64_t actor = 0x10000, comps = 0x11000, comp = 0x12000, inner = 0x13000, ctl = 0x14000;
    constexpr std::uint64_t as = 0x15000, vt = 0x16000, block = 0x17000;
    m.Word(actor + 0x270, comps);
    m.Word(comps + 0x40, comp);
    m.Word(comp + 0x18, inner);
    m.Word(inner + 0x18, ctl);
    m.Word(ctl + 0x40, as);
    m.Word(as, vt);
    m.Word(vt + 0x80, 0xf32500);
    m.Word(vt + 0x88, 0xb00500);
    m.Word(vt + 0x70, 0x532500);
    m.Word(vt + 0x2f8, 0xf32400);
    m.Word(vt + 0x300, 0xb00400);
    m.Word(vt + 0x2e8, 0x532400);
    m.Word(block, 0);
    const auto read = m.Reader();
    const CoopAsVars::Writer::Write write = [&m](std::uint64_t at, const void* in, std::size_t size) {
        m.Write(at, in, size);
        return true;
    };
    // The table: the run's rate source first, the bools after the floats, every index named once.
    constexpr std::size_t clamp_min = CoopAsVars::kMoveFloatsAt;
    constexpr std::size_t ice = CoopAsVars::kMoveBoolsAt + 6;
    static_assert(CoopAsVars::NameOf(clamp_min) == "LeftStickLengthClampMin");
    static_assert(CoopAsVars::IsMove(clamp_min) && !CoopAsVars::IsBool(clamp_min) && !CoopAsVars::IsInt(clamp_min));
    static_assert(CoopAsVars::HandleSlot(clamp_min) == CoopAsVars::kVtF32Handle);
    static_assert(CoopAsVars::NameOf(ice) == "IsIce");
    static_assert(CoopAsVars::IsMove(ice) && CoopAsVars::IsBool(ice));
    static_assert(CoopAsVars::SetSlot(ice) == CoopAsVars::kVtBoolSet);
    static_assert(ice == CoopAsVars::kVars - 2);
    // Row 501 (design-fix-501 F4b): EquipShield the last, a carry-only carry variable.
    static_assert(CoopAsVars::NameOf(CoopAsVars::kVars - 1) == "EquipShield");
    static_assert(CoopAsVars::kEquipShieldVar == CoopAsVars::kVars - 1 && CoopAsVars::IsBool(CoopAsVars::kEquipShieldVar));
    static_assert(CoopAsVars::IsCarryVar(CoopAsVars::kEquipShieldVar) && CoopAsVars::IsCarryOnlyVar(CoopAsVars::kEquipShieldVar));
    static_assert(CoopAsVars::IsCarryVar(CoopAsVars::kWeaponTypeVar) && !CoopAsVars::IsCarryOnlyVar(CoopAsVars::kWeaponTypeVar));
    static_assert(!CoopAsVars::IsCarryVar(CoopAsVars::kIntsAt) && !CoopAsVars::IsCarryVar(ice));
    static_assert(!CoopAsVars::IsMove(CoopAsVars::kIntsAt));
    CoopAsVars::Writer w;
    coop::protocol::AsVars v{};
    coop::protocol::AsMove move;
    move.f[0] = 1.0f;   // LeftStickLengthClampMin at full stick
    move.f[1] = 35.0f;  // RadDiffDirAndLeftStick: a turn
    move.bits = 1u << 6;  // IsIce
    v.move = move;
    std::uint64_t frame = 10;
    // Every name looked up (but EquipShield, row 501); this AS has only the two (handles 21 and 40).
    for (std::size_t i = 0; i + 1 < CoopAsVars::kVars; ++i) {
        const auto a = w.Next(read, write, actor, block, v, ++frame);
        REQUIRE(a);
        CHECK(a->function == (CoopAsVars::IsInt(i) ? 0x532400u : CoopAsVars::IsBool(i) ? 0xb00400u : 0xf32400u));
        w.Finish(i == clamp_min ? 21u : i == ice ? 40u : 0xffffffffu);
    }
    std::vector<CoopAsVars::Ask> asks;
    for (int k = 0; k < 2; ++k) {
        const auto a = w.Next(read, write, actor, block, v, ++frame);
        REQUIRE(a);
        asks.push_back(*a);
        w.Finish(0);
    }
    CHECK_FALSE(w.Next(read, write, actor, block, v, ++frame));  // all written
    CHECK(asks[0].function == 0xf32500u);
    CHECK(asks[0].x0 == as);
    CHECK(asks[0].x1 == 21);
    CHECK(asks[0].s0 == 1.0f);
    CHECK(asks[1].function == 0xb00500u);
    CHECK(asks[1].x1 == 40);
    CHECK(asks[1].x2 == 1);
    // A sample from an older sender (no as_move) leaves the puppet's values alone.
    coop::protocol::AsVars old_sender{};
    CHECK_FALSE(w.Next(read, write, actor, block, old_sender, ++frame));
    // The stick eased off: the rate source written again, alone.
    v.move->f[0] = 0.55f;
    const auto again = w.Next(read, write, actor, block, v, ++frame);
    REQUIRE(again);
    CHECK(again->x1 == 21);
    CHECK(again->s0 == 0.55f);
}
