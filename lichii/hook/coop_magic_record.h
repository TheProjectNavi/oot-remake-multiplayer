// SPDX-License-Identifier: GPL-3.0-or-later
//
// owner5c U1 (owner 12-09: "magic bar is still blinking, it looks like it's filling up and is rapidly flashing"; owner 12-04:
// "player 2's magic bar is flashing rapidly after I spent magic"). The game keeps a Player's magic in a record among
// its components, keyed by the flags' hashes (PlayerStatus.MP 0x76b18200, PlayerStatus.MPMax 0x12d63a97, one more
// word, then the value as an i32 at +0xc), and PlayerStatus.MP is that record's mirror: the game sets the flag to the
// record whenever they differ (Longshot v4.1 game/crates/api/src/services/writes.rs:24-28, magic_home_of). A Player's
// setup seeds its record from PlayerStatus.MP / MPMax (main+0x2e6e9a0..0x2e6eafc: the two members read and handed to
// the component's init; dump c_266.cpp f_7102e6e640).
//
// So every real Player of the game writes the one flag: another player's real Player (native copy, its PvP twin, a
// parked PvP Player) keeps the MP our game had when it was made and puts it back every frame against our Link's. The
// owner5c P1 log: MP 300 at the load (74486), P2's PvP twin made at 76232 (MP 300), our spends 300 -> 180 -> 60
// (78041, 78526), then MP bouncing 300 <-> 60 up to 35 times a second (80228-81034), through our Link's re-make at a
// scene change (80117) while the twin stayed. No co-op code writes MP (flag traffic 0 writes, no magic refresh asked).
// Same family as rows 499/504/509/522/527: a second real Player overwrites a game-wide "the player" value.
//
// The fix keeps the records agreeing (Director::KeepCopiesMagic, once per calc frame): another player's real Player
// takes our Link's value (its own spends never reach our game's magic); a local co-op seat's Link plays our save, so a
// change of its record (its spell, its jar) is the shared value and every record takes it. Records are found as the
// game keeps them: each component the actor's components list (+0x270) points to, searched for the key.
// No emulator or Hookshot code here: standard C++ only (tests/lichii/magic_record_test.cpp).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace CoopMagicRecord {

inline constexpr std::uint32_t kMP = 0x76b18200u;     // PlayerStatus.MP
inline constexpr std::uint32_t kMPMax = 0x12d63a97u;  // PlayerStatus.MPMax
inline constexpr std::uint64_t kComponents = 0x270;   // actor + 0x270: its components list (v4 layout/actors.rs:27)
inline constexpr std::size_t kListBytes = 0x400;      // the list's words read (v4 COMPONENTS_LIST)
inline constexpr std::size_t kSearchBytes = 0x2000;   // each component's bytes searched (v4 MAGIC_SEARCH)
inline constexpr std::uint64_t kPage = 0x1000;        // read a page at a time; the search stops at an unreadable one
inline constexpr std::size_t kValueAt = 0xc;          // the value: 0xc past the key's start

// Where in bytes [0, n) the record's value is: 0xc past a 4-aligned key (MP hash, MPMax hash, little-endian).
inline std::optional<std::size_t> ValueAt(const std::uint8_t* bytes, std::size_t n) {
    if (bytes == nullptr || n < 0x10) return std::nullopt;
    for (std::size_t o = 0; o + 0x10 <= n; o += 4) {
        std::uint32_t a = 0, b = 0;
        std::memcpy(&a, bytes + o, 4);
        std::memcpy(&b, bytes + o + 4, 4);
        if (a == kMP && b == kMPMax) return o + kValueAt;
    }
    return std::nullopt;
}

// `read(address, out, size) -> bool`: guest memory, quiet on failure.
// Whether `value_at` (a found record's value) still has its key in front of it (a component made again moves it).
template <class Read>
bool StillThere(Read&& read, std::uint64_t value_at) {
    if (value_at < kValueAt) return false;
    std::uint32_t key[2] = {};
    return read(value_at - kValueAt, key, sizeof key) && key[0] == kMP && key[1] == kMPMax;
}

// The address of `actor`'s magic record value: each component its list points to, searched up to kSearchBytes.
template <class Read>
std::optional<std::uint64_t> Find(Read&& read, std::uint64_t actor) {
    std::uint64_t list_at = 0;
    if (actor == 0 || !read(actor + kComponents, &list_at, sizeof list_at) || list_at == 0) return std::nullopt;
    std::vector<std::uint64_t> list(kListBytes / 8);
    if (!read(list_at, list.data(), kListBytes)) return std::nullopt;
    std::vector<std::uint64_t> seen;
    std::vector<std::uint8_t> buf;
    for (const std::uint64_t at : list) {
        if (at == 0 || at % 8 != 0) continue;
        bool dup = false;
        for (const std::uint64_t s : seen) dup = dup || s == at;
        if (dup) continue;
        seen.push_back(at);
        buf.clear();
        for (std::uint64_t from = at; from < at + kSearchBytes;) {
            const std::uint64_t to = std::min<std::uint64_t>((from / kPage + 1) * kPage, at + kSearchBytes);
            const std::size_t len = static_cast<std::size_t>(to - from);
            const std::size_t old = buf.size();
            buf.resize(old + len);
            if (!read(from, buf.data() + old, len)) {
                buf.resize(old);
                break;
            }
            from = to;
        }
        if (const auto o = ValueAt(buf.data(), buf.size())) return at + *o;
    }
    return std::nullopt;
}

// The value every record is to hold this frame. `ours`: our Link's record; `seats`: local co-op seats' records (they
// play our save); other players' real Players never count (they follow). Each record that moved off the value agreed
// last frame made its own change (a spell, a jar): every change is added to that value, so two changes in one frame
// (ours and a seat's, or two seats') are both kept (review owner5c-u1 nit 2: ours used to win and the seat's spend was
// lost). The sum stays within 0 and the highest value one of them read (a jar each never fills past the top).
class Agreed {
public:
    std::int32_t Step(std::int32_t ours, const std::vector<std::int32_t>& seats) {
        if (!last_) {
            last_ = ours;
            return ours;
        }
        const std::int64_t was = *last_;
        std::int64_t value = ours;
        std::int64_t top = std::max<std::int64_t>(was, ours);
        for (const std::int32_t s : seats) {
            value += static_cast<std::int64_t>(s) - was;
            top = std::max<std::int64_t>(top, s);
        }
        value = std::clamp<std::int64_t>(value, 0, top);
        last_ = static_cast<std::int32_t>(value);
        return *last_;
    }
    void Forget() { last_.reset(); }

private:
    std::optional<std::int32_t> last_;
};

// fix-owner5c-u1-r2 (review open point: P2's bar did not drop at its Nayru casts, P2 log 74416 / 75268, with no other
// player's actor made yet, 75374): our Link's own record, read each frame whatever the other players have, its changes
// said beside the flag's ("magic: MP a of b -> ..." lines, coop_life_gauge.h MagicWatch). One line per guess:
//   - no "our Link's record" line at a cast: the game took no magic from our record (the spend never reached it);
//   - a record line with no flag line: our record moved, the flag stayed (another record, not ours, is mirrored last);
//   - "went back up": something put our record back after the drop (not a jar the player took).
class RecordWatch {
public:
    static constexpr int kChangeLines = 12;
    static constexpr std::uint64_t kBackUpMs = 1500;  // a rise this soon after a drop to the value before it
    static constexpr std::uint64_t kBackLineMs = 1000;  // "went back up" lines: at most one a second ...
    static constexpr int kBackLines = 20;               // ... and this many in all (a bounce was 306 lines in 10 s)
    std::optional<std::string> See(std::int32_t value, std::uint64_t now_ms) {
        if (!seen_) {
            seen_ = true;
            value_ = value;
            return "our Link's magic record " + std::to_string(value) + " (first reading)";
        }
        if (value == value_) return std::nullopt;
        const std::int32_t was = value_;
        value_ = value;
        ++changes_;
        const bool back = value > was && drop_ms_ != 0 && now_ms < drop_ms_ + kBackUpMs && value == before_drop_;
        if (value < was) {
            drop_ms_ = now_ms == 0 ? 1 : now_ms;
            before_drop_ = was;
        }
        if (back) {
            ++backs_;   // counted whether or not a line is said
            if (back_lines_ >= kBackLines || (back_ms_ != 0 && now_ms < back_ms_ + kBackLineMs)) return std::nullopt;
            ++back_lines_;
            back_ms_ = now_ms == 0 ? 1 : now_ms;
        } else {
            if (change_lines_ >= kChangeLines) return std::nullopt;
            ++change_lines_;
        }
        return "our Link's magic record " + std::to_string(was) + " -> " + std::to_string(value) + " (change " +
               std::to_string(changes_) + ")" +
               (back ? ": went back up " + std::to_string(now_ms - drop_ms_) +
                           " ms after the drop to the value before it (something put our record back; " +
                           std::to_string(backs_) + " so far)"
                     : "");
    }
    void Forget() { seen_ = false; drop_ms_ = 0; back_ms_ = 0; }

private:
    bool seen_ = false;
    std::int32_t value_ = 0, before_drop_ = 0;
    std::uint64_t drop_ms_ = 0;
    std::uint64_t back_ms_ = 0;
    int changes_ = 0, change_lines_ = 0, backs_ = 0, back_lines_ = 0;
};

}  // namespace CoopMagicRecord
