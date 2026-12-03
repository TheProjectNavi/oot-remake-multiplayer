// Row 341: the typing / talking / muted marks after a name (hookshot/src/coop_talk_marks.h).
#include <doctest/doctest.h>

#include <cstdint>
#include <string>

#include "coop_talk_marks.h"

using namespace CoopTalkMarks;

TEST_CASE("talk marks: the letters are the game font's code points, as UTF-8") {
    CHECK(kTypingText == "…");
    CHECK(kTalkingText == "♪");
    CHECK(kMutedText == "×");
}

TEST_CASE("talk marks: the pack's list (coop_puppet.json talk_marks)") {
    CHECK(PackMarks(R"({"maps": 3, "talk_marks": ["typing", "talking", "muted"], "x": 1})") == kAll);
    CHECK(PackMarks(R"({"talk_marks": ["typing", "muted"]})") == (kTyping | kMuted));
    CHECK(PackMarks(R"({"talk_marks": []})") == 0);
    CHECK(PackMarks(R"({"maps": 3})") == 0);                        // an older pack: no letters
    CHECK(PackMarks(R"({"talk_marks": ["typing"], "other": ["talking"]})") == kTyping);  // only its own list
}

TEST_CASE("talk marks: talking holds between words, never blinks") {
    Players p;
    const In talk{.speaking = true, .voice_on = true};
    const In quiet{.voice_on = true};
    std::uint64_t t = 1'000'000;
    CHECK(p.Step(2, quiet, t) == 0);
    CHECK(p.Step(2, talk, t += 16'667) == kTalking);  // at once
    int changes = 0;
    std::uint8_t last = kTalking;
    for (int frame = 0; frame < 600; ++frame) {   // 10 s of words with gaps under the hold
        const bool word = (frame % 40) < 25;   // 0.42 s talking, 0.25 s pause
        const std::uint8_t now = p.Step(2, word ? talk : quiet, t += 16'667);
        if (now != last) ++changes;
        last = now;
    }
    CHECK(changes == 0);
    CHECK(p.Step(2, talk, t += 16'667) == kTalking);   // the last word
    CHECK(p.Step(2, quiet, t += kTalkHoldUs - 20'000) == kTalking);
    CHECK(p.Step(2, quiet, t += 40'000) == 0);   // gone after the hold
}

TEST_CASE("talk marks: typing from the status bit, with its hold, chat muted shows none") {
    Players p;
    std::uint64_t t = 5'000'000;
    CHECK(p.Step(3, In{.typing = true}, t) == kTyping);
    CHECK(p.Step(3, In{}, t += 100'000) == kTyping);        // sent and a new line at once: no blink
    CHECK(p.Step(3, In{}, t += kTypingHoldUs) == 0);
    CHECK(p.Step(4, In{.typing = true, .chat_muted = true}, t) == 0);
    CHECK(p.Step(3, In{.speaking = true, .typing = true, .voice_on = true}, t) == (kTyping | kTalking));
}

TEST_CASE("talk marks: muted shows only the muted mark, voice off shows no voice mark") {
    Players p;
    CHECK(p.Step(1, In{.speaking = true, .typing = true, .voice_on = true, .voice_muted = true}, 1) == kMuted);
    CHECK(p.Step(5, In{.speaking = true, .voice_on = false}, 1) == 0);
    CHECK(p.Step(5, In{.voice_on = false, .voice_muted = true}, 2) == 0);
    CHECK(p.Step(0, In{.typing = true}, 1) == 0);   // no such player
    CHECK(p.Step(17, In{.typing = true}, 1) == 0);
}

TEST_CASE("talk marks: an old peer (no typing bit) shows no typing, forget clears the holds") {
    Players p;
    CHECK(p.Step(6, In{.voice_on = true}, 1) == 0);   // a 0.12.0 game never sets the bit: nothing shows
    p.Step(6, In{.speaking = true, .voice_on = true}, 2);
    p.Forget(6);
    CHECK(p.Step(6, In{.voice_on = true}, 3) == 0);
}

TEST_CASE("talk marks: the suffix uses a letter only where the font has it, else the words") {
    const Words words{" (talking)", " (muted)", ""};
    CHECK(Suffix(kTalking, kAll, words) == " ♪");
    CHECK(Suffix(kTyping | kTalking, kAll, words) == " … ♪");
    CHECK(Suffix(kMuted, kAll, words) == " ×");
    CHECK(Suffix(kTalking, 0, words) == " (talking)");   // no pack list: the HUD's words of before
    CHECK(Suffix(kMuted, kTyping, words) == " (muted)");
    CHECK(Suffix(kTyping, 0, words).empty());           // no letter, no word: nothing (no box, no '?')
    CHECK(Suffix(0, kAll, words).empty());
    CHECK(Suffix(kTyping, kAll).size() == 4);           // " " + 3 bytes
}
