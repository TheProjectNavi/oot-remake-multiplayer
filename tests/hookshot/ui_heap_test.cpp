// SPDX-License-Identifier: GPL-3.0-or-later
// Row 500 Part B's UI screens' heap reader (hookshot/src/coop_ui_heap.h) against a made-up game memory: the GOT slot,
// the global, the manager, the maker, the parent heap of each class it reads.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "coop_ui_heap.h"

namespace {

namespace U = CoopUiHeap;
constexpr std::uint64_t kBase = 0x80020000;
constexpr std::uint64_t kGlobal = 0x85000000, kManager = 0x86000000, kMaker = 0x86100000, kHeap = 0x87000000;
constexpr std::uint64_t kName = 0x86200000, kStart = 0x90000000, kSize = 0x3000000;   // 48 MB

struct Memory {
    std::map<std::uint64_t, std::uint8_t> bytes;
    void Put(std::uint64_t a, const void* v, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) bytes[a + i] = static_cast<const std::uint8_t*>(v)[i];
    }
    void Put32(std::uint64_t a, std::uint32_t v) { Put(a, &v, 4); }
    void Put64(std::uint64_t a, std::uint64_t v) { Put(a, &v, 8); }
    U::ReadFn Reader() {
        return [this](std::uint64_t a, void* out, std::size_t n) {
            for (std::size_t i = 0; i < n; ++i) {
                const auto it = bytes.find(a + i);
                if (it == bytes.end()) return false;
                static_cast<std::uint8_t*>(out)[i] = it->second;
            }
            return true;
        };
    }
    // The chain up to a heap of class `vt` (a main+ offset).
    void Heap(std::uint64_t vt, const char* name = "UI") {
        Put64(kBase + U::kUiScreensSlot, kGlobal);
        Put64(kGlobal, kManager);
        Put64(kManager + U::kMakerOffset, kMaker);
        Put64(kMaker + U::kParentOffset, kHeap);
        Put64(kHeap, kBase + vt);
        Put64(kHeap + 0x20, kName);
        Put64(kHeap + 0x28, kStart);
        Put64(kHeap + 0x30, kSize);
        char text[48] = {};
        std::memcpy(text, name, std::min(std::strlen(name), sizeof text - 1));
        Put(kName, text, sizeof text);
    }
    // kVtList: used blocks (address, size) in order; node n = block address + 0x10 (inside the heap).
    void Blocks(std::initializer_list<std::pair<std::uint64_t, std::uint64_t>> blocks) {
        const std::uint64_t sentinel = kHeap + 0xb0;
        std::uint64_t prev = sentinel;
        for (const auto& [at, size] : blocks) {
            const std::uint64_t n = at + 0x10;
            Put64(n - 0x10, at);
            Put64(n - 8, size);
            Put64(prev == sentinel ? kHeap + 0xb8 : prev + 8, n);
            prev = n;
        }
        Put64(prev == sentinel ? kHeap + 0xb8 : prev + 8, sentinel);
    }
};

}  // namespace

TEST_CASE("ui heap: a frame heap's free and largest are tail - head") {
    Memory m;
    m.Heap(U::kVtFrame);
    m.Put64(kHeap + 0xb0, kStart + 0x100000);
    m.Put64(kHeap + 0xb8, kStart + 0x100000 + 0x140000);   // 1.25 MB left
    const U::Reading r = U::Read(m.Reader(), kBase);
    REQUIRE(r.ok);
    CHECK(r.has_free);
    CHECK(r.free == 0x140000);
    CHECK(r.largest == 0x140000);
    CHECK(U::Line(r) == "ui screens' heap 0x87000000 class main+0x4bf7400 name \"UI\" size 49152 KB, free 1280 KB, "
                        "largest block 1280 KB");
}

TEST_CASE("ui heap: the tracked class keeps free and largest in fields") {
    Memory m;
    m.Heap(U::kVtTracked, "GameUI");
    m.Put64(kHeap + 0xc0, 0x800000);
    m.Put64(kHeap + 0xc8, 0x1234);
    m.Put32(kHeap + 0xac, 0x100000);
    U::Reading r = U::Read(m.Reader(), kBase);
    REQUIRE(r.ok);
    CHECK(r.free == 0x800000);
    CHECK(r.largest == 0x100000);
    CHECK(r.name == "GameUI");
    m.Put64(kHeap + 0xc8, 0);   // no free table: the game says 0
    r = U::Read(m.Reader(), kBase);
    CHECK(r.largest == 0);
}

TEST_CASE("ui heap: the list class walks its used blocks for free and the widest gap") {
    Memory m;
    m.Heap(U::kVtList);
    // used: [0, 1 MB) [1.5 MB, 2 MB) [4 MB, 4 MB + 0x1001): gaps 0.5 MB, 2 MB, end - align8(4 MB + 0x1001)
    m.Blocks({{kStart, 0x100000}, {kStart + 0x180000, 0x80000}, {kStart + 0x400000, 0x1001}});
    const U::Reading r = U::Read(m.Reader(), kBase);
    REQUIRE(r.ok);
    REQUIRE(r.has_free);
    CHECK(r.nodes == 3);
    CHECK(r.free == kSize - 0x100000 - 0x80000 - 0x1001);
    CHECK(r.largest == kSize - 0x401008);
    CHECK(U::Line(r).find("(3 blocks)") != std::string::npos);
}

TEST_CASE("ui heap: an empty list is all free") {
    Memory m;
    m.Heap(U::kVtList);
    m.Blocks({});
    const U::Reading r = U::Read(m.Reader(), kBase);
    REQUIRE(r.has_free);
    CHECK(r.free == kSize);
    CHECK(r.largest == kSize);
    CHECK(r.nodes == 0);
}

TEST_CASE("ui heap: a bad list (loop, node outside the heap, failed read) gives no free, the rest still logged") {
    Memory m;
    m.Heap(U::kVtList);
    m.Blocks({{kStart, 0x1000}, {kStart + 0x2000, 0x1000}});
    m.Put64(kStart + 0x2010 + 8, kStart + 0x10);   // the second node points back at the first: out of order
    U::Reading r = U::Read(m.Reader(), kBase);
    REQUIRE(r.ok);
    CHECK_FALSE(r.has_free);
    CHECK(U::Line(r).find("free not read") != std::string::npos);

    m.Put64(kStart + 0x10 + 8, kStart + 0x10);   // a node pointing at itself: the walk stops at kMaxNodes or order
    CHECK_FALSE(U::Read(m.Reader(), kBase).has_free);

    m.Put64(kHeap + 0xb8, 0x12345678);   // a node outside the heap
    CHECK_FALSE(U::Read(m.Reader(), kBase).has_free);

    m.Put64(kHeap + 0xb8, kStart + 0x5010);   // inside, but unmapped
    CHECK_FALSE(U::Read(m.Reader(), kBase).has_free);
}

TEST_CASE("ui heap: another class logs name, pointer, class and size only") {
    Memory m;
    m.Heap(0x4bf7628);
    const U::Reading r = U::Read(m.Reader(), kBase);
    REQUIRE(r.ok);
    CHECK_FALSE(r.has_free);
    CHECK(U::Line(r) == "ui screens' heap 0x87000000 class main+0x4bf7628 name \"UI\" size 49152 KB, free not read "
                        "for this class");
}

TEST_CASE("ui heap: any failed read in the chain = no line") {
    Memory m;
    CHECK(U::Line(U::Read(m.Reader(), kBase)).empty());   // nothing mapped
    m.Heap(U::kVtFrame);
    CHECK(U::Line(U::Read(m.Reader(), 0)).empty());       // no main
    m.Put64(kMaker + U::kParentOffset, 0);                // no parent heap yet
    CHECK(U::Line(U::Read(m.Reader(), kBase)).empty());
    m.Put64(kMaker + U::kParentOffset, kHeap);
    m.Put64(kHeap + 0x30, 0);                             // a heap of size 0
    CHECK(U::Line(U::Read(m.Reader(), kBase)).empty());
}

TEST_CASE("ui heap: a name that is not text is left out") {
    Memory m;
    m.Heap(U::kVtFrame, "\x01\x02");
    m.Put64(kHeap + 0xb0, kStart);
    m.Put64(kHeap + 0xb8, kStart + 0x1000);
    const U::Reading r = U::Read(m.Reader(), kBase);
    REQUIRE(r.ok);
    CHECK(r.name.empty());
    m.Put64(kHeap + 0x20, 0x1);   // unmapped
    CHECK(U::Read(m.Reader(), kBase).name.empty());
}

namespace {
// Child heaps of the parent: each at `at` (inside the parent), its node at at + 0x58, linked as pushBackChild_ does
// (the last pushed first).
void Kids(Memory& m, std::initializer_list<std::tuple<std::uint64_t, const char*, std::uint64_t>> kids) {
    const std::uint64_t sentinel = kHeap + 0x40;
    m.Put32(kHeap + 0x50, static_cast<std::uint32_t>(kids.size()));
    m.Put32(kHeap + 0x54, 0x58);
    std::uint64_t first = sentinel;
    std::uint64_t name_at = 0x86300000;
    for (const auto& [at, name, size] : kids) {
        const std::uint64_t n = at + 0x58;
        m.Put64(n, first);
        m.Put64(n + 8, sentinel);
        m.Put64(at + 0x20, name_at);
        m.Put64(at + 0x28, at + 0x100);   // its memory, after the heap object
        m.Put64(at + 0x30, size);
        char text[48] = {};
        std::memcpy(text, name, std::min(std::strlen(name), sizeof text - 1));
        m.Put(name_at, text, sizeof text);
        name_at += 0x100;
        first = n;
    }
    m.Put64(kHeap + 0x40, first);
}
}  // namespace

TEST_CASE("ui heap: the child heaps are listed by name and size, and only changes are said") {
    Memory m;
    m.Heap(U::kVtFrame);
    m.Put64(kHeap + 0xb0, kStart);
    m.Put64(kHeap + 0xb8, kStart + 0x1000);
    Kids(m, {{kStart + 0x1000, "LoadingFade_00", 0x180000}, {kStart + 0x200000, "CoopFormSwap_00", 0x90000}});
    const U::Reading r = U::Read(m.Reader(), kBase);
    std::vector<U::Child> first;
    REQUIRE(U::Children(m.Reader(), r, first));
    REQUIRE(first.size() == 2);
    CHECK(first[0].name == "CoopFormSwap_00");   // pushed last = listed first
    CHECK(first[1].size == 0x180000);
    auto lines = U::ChildLines({}, first);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] == "screen heap \"CoopFormSwap_00\" 576 KB at 0x90200100-0x90290100");
    CHECK(lines[1] == "screen heap \"LoadingFade_00\" 1536 KB at 0x90001100-0x90181100");
    CHECK(first[1].start == kStart + 0x1100);
    CHECK(U::ChildLines(first, first).empty());

    // LoadingFade_00 freed, a new screen made and CoopFormSwap_00 shrunk
    Kids(m, {{kStart + 0x200000, "CoopFormSwap_00", 0x40000}, {kStart + 0x300000, "PauseMenu_00", 0x20000}});
    std::vector<U::Child> second;
    REQUIRE(U::Children(m.Reader(), r, second));
    lines = U::ChildLines(first, second);
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "screen heap \"PauseMenu_00\" 128 KB at 0x90300100-0x90320100");
    CHECK(lines[1] == "screen heap \"CoopFormSwap_00\" 256 KB at 0x90200100-0x90240100");
    CHECK(lines[2] == "screen heap \"LoadingFade_00\" gone");
}

TEST_CASE("ui heap: a bad child list gives no child lines") {
    Memory m;
    m.Heap(U::kVtFrame);
    Kids(m, {{kStart + 0x1000, "A", 0x1000}, {kStart + 0x2000, "B", 0x1000}});
    const U::Reading r = U::Read(m.Reader(), kBase);
    std::vector<U::Child> kids;
    REQUIRE(U::Children(m.Reader(), r, kids));

    m.Put32(kHeap + 0x50, 1);   // the count says fewer than listed
    CHECK_FALSE(U::Children(m.Reader(), r, kids));
    CHECK(kids.empty());
    m.Put32(kHeap + 0x50, 3);   // more than listed
    CHECK_FALSE(U::Children(m.Reader(), r, kids));
    m.Put32(kHeap + 0x50, 2);
    m.Put32(kHeap + 0x54, 0x10);   // another node offset than the constructor's
    CHECK_FALSE(U::Children(m.Reader(), r, kids));
    m.Put32(kHeap + 0x54, 0x58);
    m.Put64(kStart + 0x2000 + 0x58, kStart + 0x2000 + 0x58);   // a loop: stops at the count
    CHECK_FALSE(U::Children(m.Reader(), r, kids));
    m.Put64(kHeap + 0x40, 0x12345678);   // a child outside the parent
    CHECK_FALSE(U::Children(m.Reader(), r, kids));
    CHECK_FALSE(U::Children(m.Reader(), U::Reading{}, kids));   // no parent read
}

TEST_CASE("ui heap: the screens made are counted from the table's array, not from the table pointer") {
    Memory m;
    m.Heap(U::kVtFrame);
    m.Put64(kHeap + 0xb0, kStart);
    m.Put64(kHeap + 0xb8, kStart + 0x400);
    constexpr std::uint64_t kTable = 0x86400000, kScreens = 0x86500000;
    m.Put64(kMaker + U::kTableOffset, kTable);
    m.Put32(kTable + 8, 0x43);
    m.Put64(kTable + 0x10, kScreens);
    for (std::uint64_t i = 0; i < 0x43; ++i) m.Put64(kScreens + 8 * i, i % 3 == 0 ? 0x88000000 + i : 0);
    U::Reading r = U::Read(m.Reader(), kBase);
    CHECK(r.screen_kinds == 0x43);
    CHECK(r.screens_made == 23);
    CHECK(U::Line(r).find(", screens 23 made of 67") != std::string::npos);
    m.bytes.erase(kScreens + 8 * 0x42);   // a failed read: the count left out, the rest still said
    r = U::Read(m.Reader(), kBase);
    REQUIRE(r.ok);
    CHECK(r.screens_made == -1);
    CHECK(U::Line(r).find(", screens ") == std::string::npos);
}
