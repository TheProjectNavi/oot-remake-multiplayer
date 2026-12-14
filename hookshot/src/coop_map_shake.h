// SPDX-License-Identifier: GPL-3.0-or-later
// Row 521 phase 1 (design-fix-521 section 4): the HUD minimap "shake" detector. Each frame the HUD screen's four map
// words are sampled (no game call): the map index HUD+0x137c, the variant HUD+0x1384, the map name at [HUD+0x1420]
// (design 1b: the game re-sets the whole minimap when the name or variant changes) and the floor HUD+0x1368 (1d: the
// floor follows the game's one current dungeon room). A shake is a value that comes BACK within kWindow frames
// (A -> B -> A): a steady walk (A -> B -> C) or one change (A -> B) is not. Pure: no game reads, no logging; the caller
// (coop_map_page.cpp) logs `coop: map: shake: ...` at most once per kSayEveryMs.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace CoopMapShake {

inline constexpr std::uint64_t kHudMapIndex = 0x137c;  // s32 (main+0x58553c re-set: HUD+0x137c = map index)
inline constexpr std::uint64_t kHudVariant = 0x1384;   // s32 (main+0x5843d8 test)
inline constexpr std::uint64_t kHudName = 0x1420;      // char* (its length at +0x1428; read 0-ended, <= 63 bytes)
inline constexpr std::uint64_t kHudFloor = 0x1368;     // s32 (main+0x5851ac: floor shown)
inline constexpr std::size_t kNameMax = 63;
inline constexpr std::size_t kWindow = 30;             // frames
inline constexpr std::uint64_t kSayEveryMs = 10000;

struct Sample {
    std::array<char, kNameMax + 1> name{};  // 0-ended
    std::int32_t index = 0, variant = 0, floor = 0;
    bool operator==(const Sample&) const = default;
    std::string_view Name() const { return std::string_view(name.data()); }
};

inline Sample MakeSample(std::string_view name, std::int32_t index, std::int32_t variant, std::int32_t floor) {
    Sample s{};
    const std::size_t n = name.size() < kNameMax ? name.size() : kNameMax;
    for (std::size_t i = 0; i < n && name[i] != '\0'; ++i) s.name[i] = name[i];
    s.index = index, s.variant = variant, s.floor = floor;
    return s;
}

struct Shake {
    Sample a, b;      // a: the value that came back; b: the one it left
    std::size_t flips = 0;  // changes in the last kWindow frames
};

class Detector {
public:
    // One frame's sample. A shake to say: the sample came back to a value it held earlier in the window, and nothing
    // was said in the last kSayEveryMs (now_ms). Otherwise none.
    std::optional<Shake> Push(const Sample& s, std::uint64_t now_ms) {
        std::optional<Shake> out;
        if (count_ > 0) {
            const Sample& prev = At(0);
            if (!(s == prev)) {
                bool back = false;
                for (std::size_t i = 1; i < count_; ++i) {  // older than prev's frame
                    if (At(i) == s) {
                        back = true;
                        break;
                    }
                }
                if (back) {
                    Shake sh{s, prev, 1};
                    for (std::size_t i = 0; i + 1 < count_; ++i) {
                        if (!(At(i) == At(i + 1))) ++sh.flips;
                    }
                    if (!said_ || now_ms - said_at_ >= kSayEveryMs) {
                        said_ = true, said_at_ = now_ms;
                        out = sh;
                    }
                }
            }
        }
        ring_[head_] = s;
        head_ = (head_ + 1) % kWindow;
        if (count_ < kWindow) ++count_;
        return out;
    }
    // A new HUD screen or a load: the window starts empty (the say limit stays).
    void Reset() { count_ = 0, head_ = 0; }

private:
    // i frames back from the newest stored (0 = the last pushed).
    const Sample& At(std::size_t i) const { return ring_[(head_ + kWindow - 1 - i) % kWindow]; }

    std::array<Sample, kWindow> ring_{};
    std::size_t head_ = 0, count_ = 0;
    bool said_ = false;
    std::uint64_t said_at_ = 0;
};

}  // namespace CoopMapShake
