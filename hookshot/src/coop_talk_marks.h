// SPDX-License-Identifier: GPL-3.0-or-later
// Row 341 (owner, rc2): who is typing in the chat and who is talking in voice chat, as marks after a player's name on
// their name tag over the head, their party HUD line and their row on co-op's Players page. Each mark is a letter of
// the game's own font, in the text pane that already shows the name (nothing drawn, no new pane):
//   typing  U+2026  the game's texts use it (LayoutMsg/ActionGuide_00, ActorMsg/Npc, EventFlowMsg/SignboardWood)
//   talking U+266A  Font2/Scalable Symbol, the first font of Normal.buif / NormalBgWhite.buif
//   muted   U+00D7  the game's texts use it (StaticMsg/Reference, EventFlowMsg/NaviHint_Enemy)
// The name tag (Common PaBalloonMessage_00), the HUD line (PaEnemyLocation_00) and the - menu's rows use the fonts
// Normal / NormalBgWhite. The puppet pack checks the player's own fonts (tools/puppet_pack/talk_marks.py) and lists
// the marks they have in coop_puppet.json "talk_marks"; a mark not listed (an older pack, no pack, a font without the
// letter) is not shown as a letter: the words of before (" (talking)", " (muted)") or nothing.
//
// Steady: talking is the voice engine's Speaking (a frame heard within 300 ms; the sender's gate already keeps open
// 300 ms after the last word) held on kTalkHoldUs more, so it never goes out between words; typing is the player's
// PLAYER_STATUS typing bit (sent on change only) held kTypingHoldUs against a send and a new line at once. Muted
// (their voice muted by us or the host; ours: our microphone muted) shows only the muted mark. A player whose chat is
// muted shows no typing.
//
// Split for tests (tests/hookshot/talk_marks_test.cpp): no game, no clock of its own.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace CoopTalkMarks {

inline constexpr std::uint8_t kTyping = 1u << 0;
inline constexpr std::uint8_t kTalking = 1u << 1;
inline constexpr std::uint8_t kMuted = 1u << 2;
inline constexpr std::uint8_t kAll = kTyping | kTalking | kMuted;

inline constexpr std::string_view kTypingText = "\xE2\x80\xA6";   // U+2026
inline constexpr std::string_view kTalkingText = "\xE2\x99\xAA";  // U+266A
inline constexpr std::string_view kMutedText = "\xC3\x97";        // U+00D7

inline constexpr std::uint64_t kTalkHoldUs = 700'000;
inline constexpr std::uint64_t kTypingHoldUs = 300'000;
inline constexpr std::size_t kPlayers = 16;  // player numbers 1..16

// The marks a coop_puppet.json lists in "talk_marks" (talk_marks.py writes ["typing", "talking", "muted"], those the
// font has); 0 without the key.
inline std::uint8_t PackMarks(std::string_view manifest) {
    constexpr std::string_view key = "\"talk_marks\"";
    const auto at = manifest.find(key);
    if (at == std::string_view::npos) return 0;
    const auto open = manifest.find_first_not_of(" \t\r\n:", at + key.size());
    if (open == std::string_view::npos || manifest[open] != '[') return 0;
    const auto close = manifest.find(']', open);
    if (close == std::string_view::npos) return 0;
    const auto list = manifest.substr(open, close - open);
    std::uint8_t out = 0;
    if (list.find("\"typing\"") != std::string_view::npos) out |= kTyping;
    if (list.find("\"talking\"") != std::string_view::npos) out |= kTalking;
    if (list.find("\"muted\"") != std::string_view::npos) out |= kMuted;
    return out;
}

// On at once, off only after `hold` with nothing.
class Hold {
public:
    bool Step(bool on, std::uint64_t now_us, std::uint64_t hold_us) {
        if (on) {
            on_ = true;
            last_us_ = now_us;
        } else if (on_ && now_us - last_us_ >= hold_us) {
            on_ = false;
        }
        return on_;
    }
    bool on() const { return on_; }

private:
    bool on_ = false;
    std::uint64_t last_us_ = 0;
};

// What one player shows now (kTyping | kTalking, or kMuted alone).
struct In {
    bool speaking = false;     // CoopVoice::Speaking(n) (ours: CoopVoice::Talking())
    bool typing = false;       // their PLAYER_STATUS typing bit (ours: never shown)
    bool voice_on = false;     // voice chat is on here (off: no talking or muted mark)
    bool voice_muted = false;  // their voice muted by us or the host (ours: our microphone muted)
    bool chat_muted = false;   // their chat muted by us or the host: no typing
};

// Every player's holds; one per surface would let the tag and the HUD disagree, so the module keeps one (Shared()).
class Players {
public:
    std::uint8_t Step(std::uint8_t player, const In& in, std::uint64_t now_us) {
        if (player == 0 || player > kPlayers) return 0;
        Slot& s = slots_[player - 1];
        const bool talking = s.talk.Step(in.voice_on && !in.voice_muted && in.speaking, now_us, kTalkHoldUs);
        const bool typing = s.type.Step(in.typing && !in.chat_muted, now_us, kTypingHoldUs);
        if (in.voice_on && in.voice_muted) return kMuted;
        return static_cast<std::uint8_t>((typing ? kTyping : 0) | (talking ? kTalking : 0));
    }
    void Forget(std::uint8_t player) {
        if (player != 0 && player <= kPlayers) slots_[player - 1] = {};
    }

private:
    struct Slot {
        Hold talk, type;
    };
    std::array<Slot, kPlayers> slots_{};
};

// The text after a name: " …", " ♪", " … ♪", " ×" for the marks the font has (`font`, PackMarks); a mark it lacks
// falls back to `words` (" (talking)" / " (muted)", the HUD's look before row 341) or nothing.
struct Words {
    std::string talking;  // e.g. " (talking)"; "" none
    std::string muted;
    std::string typing;
};
inline std::string Suffix(std::uint8_t marks, std::uint8_t font, const Words& words = {}) {
    std::string out;
    const auto put = [&](std::uint8_t mark, std::string_view letter, const std::string& word) {
        if ((marks & mark) == 0) return;
        if ((font & mark) != 0) {
            out += ' ';
            out += letter;
        } else {
            out += word;
        }
    };
    put(kTyping, kTypingText, words.typing);
    put(kTalking, kTalkingText, words.talking);
    put(kMuted, kMutedText, words.muted);
    return out;
}

}  // namespace CoopTalkMarks
