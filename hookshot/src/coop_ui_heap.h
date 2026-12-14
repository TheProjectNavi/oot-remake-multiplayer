// SPDX-License-Identifier: GPL-3.0-or-later
// Row 500 Part B (design-fix-500b s5.2): the UI screens' parent heap, read for the once-a-minute memory line, so a
// player's log names the heap that ran out of a 1.5 MB block at a loading zone (patch 0076's `coop: heap: pool kind`).
// Read from main 1.1.1 (build e0f3ccfaf50065ae), 2026-12-05:
// - the manager: main+kUiScreensSlot is a GOT slot holding the address of the global that holds it (main+0x28e8ae8..
//   0x28e8af4: adrp/ldr [x8,#0x968]/ldr x0,[x8]; the GOT slot holds main+0x4e982e0, a .bss global).
// - [manager+0xf0] = the screens' heap maker (main+0x3bc7230: ldr x0,[x0,#0xf0]; b main+0x9c1670).
// - [maker+0x18] = the parent heap every screen heap comes out of (main+0x9c16a0: ldr x21,[x19,#0x18]; its vtable+0x30
//   = tryAlloc is the call at main+0x9c0118 that returned 0 in the row 500 crashes).
// - [maker+8] = the screens' table (a pointer, review-500b N3): u32 [table+8] = the number of screen kinds (0x43 in the
//   crashes), [table+0x10] = the screens' array (main+0x9c0bc8..0x9c0bd8 stores a made screen at [array + 8*index]).
//   Made = non-zero slots, read for at most kMaxScreens kinds; a failed read leaves the count out.
// - the heap object (base constructor main+0x9bfed0, called by the create main+0x9c00b0): +0x00 vtable, +0x20 name
//   (const char*: the create's name argument is a pointer to the string pointer, main+0x9c0b28..0x9c0b30), +0x28 start,
//   +0x30 size (getSize main+0x3472030: ldr x0,[x0,#0x30]), +0x38 parent.
// - free / largest block, by the heap's class (its vtable; getFreeSize = vtable slot 16, getMaxAllocatableSize = 18):
//   kVtFrame main+0x4bf7400: free = [+0xb8] - [+0xb0] (main+0x3472400), largest the same (one block).
//   kVtTracked main+0x4bf7c08: free = [+0xc0] (main+0x34794b0), largest = [+0xc8] ? u32 [+0xac] : 0 (main+0x34794e0).
//   kVtList main+0x4bfacb8: a list of used blocks at +0xb0 (sentinel; first = [+0xb8]); node n: [n-0x10] block address,
//     [n-8] block size, [n+8] next. free = size - sum of sizes (main+0x349e320); largest = the widest gap between
//     8-aligned block ends (main+0x9bf4c0, alignment 8). Walk bounded: kMaxNodes, stops on a failed read, a node outside
//     the heap or a repeat (no line then).
//   Any other class (e.g. main+0x4bf7628, whose free size asks the OS): name, pointer, class and size only.
// - the parent's child heaps (each screen's heap is made as a child, named after the screen: the create's name argument
//   main+0x9c0b30): pushBackChild_ (vtable+0xe8 = main+0x9bfe30, every heap class) links node = child + [parent+0x54]
//   (0x58, set by the constructor main+0x9c0010) at the front of the list whose sentinel is parent+0x40 ([+0x40] first,
//   node [+0] next, [+8] prev), count u32 [parent+0x50]. Walk bounded by kMaxNodes and the count, each child inside the
//   parent's range; any failed read or a node out of range = no child lines.
// Pure: reads through the given ReadFn only (no lock taken, no game call, no write). Build e0f3ccfa only: the caller gates.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace CoopUiHeap {

using ReadFn = std::function<bool(std::uint64_t, void*, std::size_t)>;

inline constexpr std::uint64_t kUiScreensSlot = 0x4c80968;   // main+: GOT slot -> the global -> the manager
inline constexpr std::uint64_t kMakerOffset = 0xf0;          // manager -> the screens' heap maker
inline constexpr std::uint64_t kParentOffset = 0x18;         // maker -> the parent heap
inline constexpr std::uint64_t kVtFrame = 0x4bf7400;         // main+: heap classes whose free size is plain reads
inline constexpr std::uint64_t kVtTracked = 0x4bf7c08;
inline constexpr std::uint64_t kVtList = 0x4bfacb8;
inline constexpr std::uint64_t kTableOffset = 0x8;           // maker -> the screens' table
inline constexpr int kMaxNodes = 4096;
inline constexpr std::uint32_t kMaxScreens = 0x80;

struct Reading {
    bool ok = false;               // false: some read failed or a value was out of range: no line
    std::uint64_t heap = 0;        // the parent heap's guest address
    std::uint64_t vtable = 0;      // main+ offset of its class's vtable (0 when outside main)
    std::string name;              // "" when not readable as text
    std::uint64_t start = 0, size = 0;
    bool has_free = false;         // free/largest known for this class
    std::uint64_t free = 0, largest = 0;
    int nodes = -1;                // used blocks walked (kVtList only)
    int screen_kinds = -1, screens_made = -1;   // -1: not read
};

Reading Read(const ReadFn& read, std::uint64_t main_base);
// `ui screens' heap 0x... class main+0x... name "..." size N KB, free N KB, largest block N KB, screens M made of K`
// ("" when !ok).
std::string Line(const Reading& r);

struct Child {
    std::uint64_t heap = 0;
    std::string name;
    std::uint64_t start = 0;   // its memory: [start, start + size) (crash-0140-13: a crash record's block is matched to it)
    std::uint64_t size = 0;
    bool operator==(const Child& o) const {
        return heap == o.heap && name == o.name && start == o.start && size == o.size;
    }
};
// The parent heap's children, in list order; false (out left empty) on any failed read or bad node.
bool Children(const ReadFn& read, const Reading& parent, std::vector<Child>& out);
// The lines for what changed from `before` to `now` (by child heap address): `screen heap "<name>" <N> KB at
// 0x<start>-0x<end>` for a new, moved or resized child, `screen heap "<name>" gone` for one no longer listed. Empty when nothing changed.
std::vector<std::string> ChildLines(const std::vector<Child>& before, const std::vector<Child>& now);

}  // namespace CoopUiHeap
