// SPDX-License-Identifier: GPL-3.0-or-later
// Row 500 Part B: the UI screens' parent heap read (coop_ui_heap.h). Pure: reads through the given ReadFn only.
#include "coop_ui_heap.h"

#include <cstdio>

namespace CoopUiHeap {
namespace {

template <class T>
bool Get(const ReadFn& read, std::uint64_t a, T& out) {
    out = T{};
    return a != 0 && read(a, &out, sizeof out);
}

// The heap's name: printable text up to its NUL (at most 47 bytes), "" when not text.
std::string Name(const ReadFn& read, std::uint64_t at) {
    char b[48] = {};
    if (at == 0 || !(read(at, b, sizeof b) || read(at, b, 16))) {
        return "";
    }
    std::string s;
    for (std::size_t i = 0; i < sizeof b - 1 && b[i] != 0; ++i) {
        if (b[i] < 0x20 || b[i] > 0x7e || b[i] == '"') {
            return "";
        }
        s += b[i];
    }
    return s;
}

std::uint64_t Align8(std::uint64_t v) {
    return (v + 7) & ~std::uint64_t{7};
}

// kVtList: the used blocks' list (see the header). False: a failed read, a node or block outside the heap, blocks out
// of address order (also how a repeat shows) or more than kMaxNodes.
bool WalkList(const ReadFn& read, Reading& r, std::uint64_t start) {
    const std::uint64_t end = start + r.size;
    const std::uint64_t sentinel = r.heap + 0xb0;
    std::uint64_t n = 0;
    if (!Get(read, r.heap + 0xb8, n)) {
        return false;
    }
    std::uint64_t used = 0, cur = start, largest = 0;
    int count = 0;
    while (n != sentinel) {
        if (++count > kMaxNodes || n < start + 0x10 || n >= end) {
            return false;
        }
        std::uint64_t block = 0, size = 0, next = 0;
        if (!Get(read, n - 0x10, block) || !Get(read, n - 8, size) || !Get(read, n + 8, next)) {
            return false;
        }
        if (block < cur || block > end || size > end - block) {
            return false;
        }
        const std::uint64_t from = Align8(cur);
        if (block > from && block - from > largest) {
            largest = block - from;
        }
        used += size;
        cur = block + size;
        n = next;
    }
    const std::uint64_t from = Align8(cur);
    if (end > from && end - from > largest) {
        largest = end - from;
    }
    if (used > r.size) {
        return false;
    }
    r.free = r.size - used;
    r.largest = largest;
    r.nodes = count;
    return true;
}

std::string Kb(std::uint64_t bytes) {
    return std::to_string(bytes / 1024) + " KB";
}

}  // namespace

Reading Read(const ReadFn& read, std::uint64_t main_base) {
    Reading r;
    std::uint64_t global = 0, manager = 0, maker = 0, vt = 0, name = 0;
    if (main_base == 0 || !Get(read, main_base + kUiScreensSlot, global) || !Get(read, global, manager) ||
        !Get(read, manager + kMakerOffset, maker) || !Get(read, maker + kParentOffset, r.heap) || r.heap == 0 ||
        !Get(read, r.heap, vt) || !Get(read, r.heap + 0x20, name) || !Get(read, r.heap + 0x28, r.start) ||
        !Get(read, r.heap + 0x30, r.size)) {
        return r;
    }
    if (r.start == 0 || r.size == 0 || r.start + r.size < r.start) {
        return r;
    }
    r.vtable = vt >= main_base && vt - main_base < 0x10000000 ? vt - main_base : 0;
    r.name = Name(read, name);
    if (r.vtable == kVtFrame) {
        std::uint64_t head = 0, tail = 0;
        if (Get(read, r.heap + 0xb0, head) && Get(read, r.heap + 0xb8, tail) && tail >= head &&
            tail - head <= r.size) {
            r.free = r.largest = tail - head;
            r.has_free = true;
        }
    } else if (r.vtable == kVtTracked) {
        std::uint64_t free = 0, table = 0;
        std::uint32_t largest = 0;
        if (Get(read, r.heap + 0xc0, free) && Get(read, r.heap + 0xc8, table) && Get(read, r.heap + 0xac, largest) &&
            free <= r.size) {
            r.free = free;
            r.largest = table != 0 ? largest : 0;
            r.has_free = true;
        }
    } else if (r.vtable == kVtList) {
        r.has_free = WalkList(read, r, r.start);
    }
    std::uint64_t table = 0, screens = 0;
    std::uint32_t kinds = 0;
    if (Get(read, maker + kTableOffset, table) && Get(read, table + 8, kinds) && Get(read, table + 0x10, screens) &&
        screens != 0) {
        int made = 0;
        bool all = true;
        for (std::uint32_t i = 0; i < kinds && i < kMaxScreens && all; ++i) {
            std::uint64_t screen = 0;
            all = Get(read, screens + 8 * i, screen);
            made += screen != 0 ? 1 : 0;
        }
        if (all) {
            r.screen_kinds = static_cast<int>(kinds);
            r.screens_made = made;
        }
    }
    r.ok = true;
    return r;
}

std::string Line(const Reading& r) {
    if (!r.ok) {
        return "";
    }
    char head[96];
    std::snprintf(head, sizeof head, "ui screens' heap %#llx class main+%#llx", static_cast<unsigned long long>(r.heap),
                  static_cast<unsigned long long>(r.vtable));
    std::string s = head;
    s += " name \"" + r.name + "\" size " + Kb(r.size);
    if (r.has_free) {
        s += ", free " + Kb(r.free) + ", largest block " + Kb(r.largest);
        if (r.nodes >= 0) {
            s += " (" + std::to_string(r.nodes) + " blocks)";
        }
    } else {
        s += ", free not read for this class";
    }
    if (r.screens_made >= 0) {
        s += ", screens " + std::to_string(r.screens_made) + " made of " + std::to_string(r.screen_kinds);
    }
    return s;
}

bool Children(const ReadFn& read, const Reading& parent, std::vector<Child>& out) {
    out.clear();
    if (!parent.ok) {
        return false;
    }
    std::uint32_t count = 0;
    std::int32_t offset = 0;
    std::uint64_t n = 0;
    if (!Get(read, parent.heap + 0x50, count) || !Get(read, parent.heap + 0x54, offset) ||
        !Get(read, parent.heap + 0x40, n) || offset != 0x58 || count > static_cast<std::uint32_t>(kMaxNodes)) {
        return false;
    }
    const std::uint64_t sentinel = parent.heap + 0x40, end = parent.start + parent.size;
    while (n != sentinel) {
        const std::uint64_t child = n - 0x58;
        if (out.size() >= count || n < 0x58 || child < parent.start || child >= end) {
            out.clear();
            return false;
        }
        Child c;
        c.heap = child;
        std::uint64_t name = 0, next = 0;
        if (!Get(read, child + 0x20, name) || !Get(read, child + 0x28, c.start) || !Get(read, child + 0x30, c.size) ||
            !Get(read, n, next)) {
            out.clear();
            return false;
        }
        c.name = Name(read, name);
        out.push_back(std::move(c));
        n = next;
    }
    if (out.size() != count) {
        out.clear();
        return false;
    }
    return true;
}

std::vector<std::string> ChildLines(const std::vector<Child>& before, const std::vector<Child>& now) {
    std::vector<std::string> lines;
    for (const Child& c : now) {
        bool same = false;
        for (const Child& b : before) {
            same = same || b == c;
        }
        if (!same) {
            char at[48];
            std::snprintf(at, sizeof at, " at 0x%llx-0x%llx", static_cast<unsigned long long>(c.start),
                          static_cast<unsigned long long>(c.start + c.size));
            lines.push_back("screen heap \"" + c.name + "\" " + Kb(c.size) + at);
        }
    }
    for (const Child& b : before) {
        bool listed = false;
        for (const Child& c : now) {
            listed = listed || c.heap == b.heap;
        }
        if (!listed) {
            lines.push_back("screen heap \"" + b.name + "\" gone");
        }
    }
    return lines;
}

}  // namespace CoopUiHeap
