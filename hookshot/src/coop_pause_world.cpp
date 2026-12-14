// Row 299: the PauseMgr's holds read (coop_pause_world.h). Pure: reads through the given ReadFn only.
#include "coop_pause_world.h"

#include <cstdio>

namespace CoopPauseWorld {
namespace {

template <class T>
bool Get(const ReadFn& read, std::uint64_t a, T& out) {
    out = T{};
    return a != 0 && read(a, &out, sizeof out);
}

std::string Hex(std::uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(v));
    return b;
}

// The manager and its holds' array, or why not.
bool Manager(const ReadFn& read, std::uint64_t main_base, Snapshot& s, std::uint64_t& array) {
    std::uint64_t global = 0;
    if (main_base == 0 || !Get(read, main_base + kPauseMgrSlot, global) || global == 0) {
        s.why = "no GOT slot";
        return false;
    }
    if (!Get(read, global, s.manager) || s.manager == 0) {
        s.why = "no manager yet";
        return false;
    }
    if (!Get(read, s.manager, s.holds) || s.holds > kMostHolds) {
        s.why = "hold count unreadable or above " + std::to_string(kMostHolds);
        return false;
    }
    if (s.holds != 0 && (!Get(read, s.manager + kHolds, array) || array == 0)) {
        s.why = "no holds array";
        return false;
    }
    for (std::size_t i = 0; i < s.words.size(); ++i) {
        Get(read, s.manager + kWords + 4 * i, s.words[i]);
    }
    return true;
}

Hold ReadHold(const ReadFn& read, std::uint64_t array, std::uint32_t i) {
    Hold h;
    h.index = i;
    const std::uint64_t at = array + kHoldSize * i;
    for (std::size_t w = 0; w < h.raw.size(); ++w) Get(read, at + 8 * w, h.raw[w]);
    h.key = static_cast<std::uint32_t>(h.raw[kHoldKey / 8] & 0xffffffffu);
    h.count = static_cast<std::uint32_t>(h.raw[kHoldCount / 8] >> 32);
    return h;
}

}  // namespace

Snapshot Take(const ReadFn& read, std::uint64_t main_base) {
    Snapshot s;
    std::uint64_t array = 0;
    if (!Manager(read, main_base, s, array)) return s;
    s.ok = true;
    for (std::uint32_t i = 0; i < s.holds; ++i) {
        const Hold h = ReadHold(read, array, i);
        if (h.count != 0) s.held.push_back(h);
    }
    return s;
}

const Hold* MenuHeld(const Snapshot& s) {
    for (const Hold& h : s.held) {
        if (IsMenuHold(h.key)) return &h;
    }
    return nullptr;
}

const Hold* Releasable(const Snapshot& s, MenuGate g) {
    for (const Hold& h : s.held) {
        if (MayGo(h.key, g)) return &h;
    }
    return nullptr;
}

std::string Json(const Snapshot& s) {
    if (!s.ok) return "{\"ok\":false,\"why\":\"" + s.why + "\"}";
    std::string out = "{\"ok\":true,\"manager\":\"" + Hex(s.manager) + "\",\"holds\":" + std::to_string(s.holds) +
                      ",\"words\":[";
    for (std::size_t i = 0; i < s.words.size(); ++i) out += (i ? "," : "") + std::to_string(s.words[i]);
    out += "],\"held\":[";
    for (std::size_t i = 0; i < s.held.size(); ++i) {
        const Hold& h = s.held[i];
        out += std::string(i ? "," : "") + "{\"index\":" + std::to_string(h.index) + ",\"key\":\"" + Hex(h.key) +
               "\",\"count\":" + std::to_string(h.count) + "}";
    }
    return out + "]}";
}

const char* MenuName(MenuKind k) {
    switch (k) {
    case MenuKind::kMenu: return "menu";
    case MenuKind::kQuick: return "quick";
    case MenuKind::kForms: return "forms";
    case MenuKind::kOcarina: return "ocarina";
    case MenuKind::kNone: break;
    }
    return "none";
}

std::int32_t LayerIndex(const ReadFn& read, std::uint64_t registry, std::uint32_t tag) {
    std::uint32_t bits = 0;
    if (registry == 0 || !read(registry + kRegistryBits, &bits, sizeof bits)) return -1;
    for (std::uint32_t i = 0; i < 32; ++i) {
        if (((bits >> i) & 1u) == 0) continue;
        std::uint64_t g = 0, tags = 0;
        std::uint32_t cap = 0, n = 0;
        if (!read(registry + kRegistryGroups + 8ull * i, &g, sizeof g) || g == 0) continue;
        if (!read(g + kGroupCount, &n, sizeof n) || !read(g + kGroupCap, &cap, sizeof cap)) return -1;
        if (static_cast<std::int32_t>(n) < 1 || n - 1 >= cap) continue;
        if (!read(g + kGroupTags, &tags, sizeof tags) || tags == 0) return -1;
        // (the run's search: lo 0, hi n-1, mid (lo+hi)/2; equal = found; below = lo mid+1, else hi mid-1; then tags[lo])
        std::int32_t lo = 0, hi = static_cast<std::int32_t>(n) - 1;
        bool found = false;
        while (lo < hi) {
            const std::int32_t mid = (lo + hi) / 2;
            std::uint32_t t = 0;
            if (!read(tags + 4ull * static_cast<std::uint32_t>(mid), &t, sizeof t)) return -1;
            if (t == tag) {
                found = true;
                break;
            }
            if (t < tag) {
                lo = mid + 1;
            } else {
                hi = mid - 1;
            }
        }
        if (!found) {
            std::uint32_t t = 0;
            if (lo < 0 || !read(tags + 4ull * static_cast<std::uint32_t>(lo), &t, sizeof t)) return -1;
            found = t == tag;
        }
        if (!found) continue;
        std::int32_t index = -1;
        return read(g + kGroupIndex, &index, sizeof index) ? index : -1;   // (the first hit wins, as the run's)
    }
    return -1;
}

std::vector<std::string> AllHoldLines(const ReadFn& read, std::uint64_t main_base) {
    std::vector<std::string> lines;
    Snapshot s;
    std::uint64_t array = 0;
    if (!Manager(read, main_base, s, array)) {
        lines.push_back("coop: pause world: probe: " + s.why);
        return lines;
    }
    lines.push_back("coop: pause world: probe: manager " + Hex(s.manager) + ", " + std::to_string(s.holds) +
                    " holds, words " + std::to_string(s.words[0]) + " " + std::to_string(s.words[1]) + " " +
                    std::to_string(s.words[2]) + " " + std::to_string(s.words[3]));
    for (std::uint32_t i = 0; i < s.holds; ++i) {
        const Hold h = ReadHold(read, array, i);
        lines.push_back("coop: pause world: probe: hold " + std::to_string(i) + " key " + Hex(h.key) + " count " +
                        std::to_string(h.count) + " raw " + Hex(h.raw[0]) + " " + Hex(h.raw[1]) + " " +
                        Hex(h.raw[2]) + " " + Hex(h.raw[3]));
    }
    return lines;
}


namespace {
void DropScreen(ScreenCache& c, std::size_t s, std::uint64_t retry_us) {
    const bool said = c.slots[s].said_missing;
    c.slots[s] = ScreenSlot{};
    c.slots[s].said_missing = said;
    c.slots[s].retry_us = retry_us;
    for (std::size_t i = 0; i < kPicturePanes.size(); ++i) {
        if (kPicturePanes[i].screen == s) c.panes[i] = 0, c.pane_layout[i] = 0;
    }
}
}  // namespace

ScreensNow ReadScreens(ScreenCache& c, const ScreenGame& g, std::uint64_t mgr, std::uint64_t now_us,
                       ScreenSet may_resolve) {
    ScreensNow n;
    if (mgr == 0) return n;
    if (c.mgr != mgr) {   // (a new manager: nothing of the old one is trusted; the once-a-session marks stay)
        for (std::size_t s = 0; s < kPictureScreens.size(); ++s) DropScreen(c, s, 0);
        c.mgr = mgr;
    }
    std::uint64_t screens = 0;
    std::uint32_t count = 0;
    if (!Get(g.read, mgr + kUiMgrScreens, screens) || screens == 0 || !Get(g.read, mgr + kUiMgrCount, count)) return n;
    n.ok = true;
    for (std::size_t s = 0; s < kPictureScreens.size(); ++s) {
        ScreenSlot& sl = c.slots[s];
        const auto bit = static_cast<ScreenSet>(1u << s);
        if (sl.at < 0) {
            if ((may_resolve & bit) == 0 || now_us < sl.retry_us) continue;
            const std::int32_t at = g.index_of ? g.index_of(mgr, kPictureScreens[s].hash) : -1;
            if (at < 0 || static_cast<std::uint32_t>(at) >= count) {   // (the game clamps to slot 0; we do not)
                sl.retry_us = now_us + kResolveRetryUs;
                if (!sl.said_missing) sl.said_missing = true, n.missing = static_cast<ScreenSet>(n.missing | bit);
                continue;
            }
            sl.at = at, sl.screen = 0, sl.layout = 0;
        }
        const bool had = sl.screen != 0;
        std::uint64_t screen = 0, layout = 0;
        std::uint8_t state = 0;
        if (static_cast<std::uint32_t>(sl.at) >= count ||
            !Get(g.read, screens + 8ull * static_cast<std::uint32_t>(sl.at), screen) || screen == 0) {
            DropScreen(c, s, now_us + kResolveRetryUs);   // (no screen in its slot now: looked up again later)
            if (had) n.dropped = static_cast<ScreenSet>(n.dropped | bit);
            continue;
        }
        if (had && screen != sl.screen) {   // (review B1: freed and re-made, or another screen: re-resolved by hash)
            DropScreen(c, s, 0);
            n.dropped = static_cast<ScreenSet>(n.dropped | bit);
            continue;
        }
        if (!Get(g.read, screen + kBackdropLayout, layout) || layout == 0 ||
            !Get(g.read, screen + kScreenState, state)) {
            DropScreen(c, s, now_us + kResolveRetryUs);   // (a read failed: the row is skipped, nothing hidden)
            if (had) n.dropped = static_cast<ScreenSet>(n.dropped | bit);
            continue;
        }
        sl.screen = screen;
        if (layout != sl.layout) {   // (a layout made anew: its panes are found again by name)
            for (std::size_t i = 0; i < kPicturePanes.size(); ++i) {
                if (kPicturePanes[i].screen == s) c.panes[i] = 0, c.pane_layout[i] = 0;
            }
            sl.layout = layout;
        }
        n.valid = static_cast<ScreenSet>(n.valid | bit);
        if (state == 1 || state == 2) n.open = static_cast<PaneSet>(n.open | RowsOf(bit));
    }
    return n;
}

std::uint64_t PaneOf(ScreenCache& c, const ScreenGame& g, std::size_t row) {
    if (row >= kPicturePanes.size()) return 0;
    const ScreenSlot& sl = c.slots[kPicturePanes[row].screen];
    if (sl.at < 0 || sl.screen == 0 || sl.layout == 0) return 0;
    if (c.panes[row] != 0 && c.pane_layout[row] == sl.layout) return c.panes[row];
    const std::uint64_t pane = g.find_pane ? g.find_pane(sl.layout, kPicturePanes[row].pane) : 0;
    if (pane != 0) c.panes[row] = pane, c.pane_layout[row] = sl.layout;
    return pane;
}

}  // namespace CoopPauseWorld
