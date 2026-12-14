// SPDX-License-Identifier: GPL-3.0-or-later
// How much text a native row holds (hookshot/src/coop_text_fit.h): by width, never inside a letter.
#include <doctest/doctest.h>

#include "coop_text_fit.h"

using namespace CoopTextFit;

namespace {
bool ValidUtf8(const std::string& s) {
    for (std::size_t at = 0, n = 1; at < s.size(); at += n) {
        const unsigned char c = static_cast<unsigned char>(s[at]);
        n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
        if (n == 0 || at + n > s.size()) return false;
        for (std::size_t i = 1; i < n; ++i) {
            if ((static_cast<unsigned char>(s[at + i]) & 0xC0) != 0x80) return false;
        }
    }
    return true;
}
}  // namespace

TEST_CASE("text fit: a text that fitted before is left as it is") {
    CHECK(Fit("Leave (not in a session)", 24) == "Leave (not in a session)");
    CHECK(Fit("", 24).empty());
}

TEST_CASE("text fit: ASCII is cut as the byte rule cut it, never longer") {
    const std::string t(40, 'a');
    CHECK(Fit(t, 24) == std::string(21, 'a') + "...");
}

TEST_CASE("text fit: wide letters count wider than narrow ones") {
    const std::string w(24, 'W');   // 24 bytes: fitted by the byte rule, 36 letters wide
    const std::string cut = Fit(w, 24);
    CHECK(cut != w);
    CHECK(Halves(cut) <= 48);
    CHECK(cut.size() <= 24);
    CHECK(cut.substr(cut.size() - 3) == "...");
}

TEST_CASE("text fit: a wide script's letters are cut whole") {
    std::string zh;
    for (int i = 0; i < 20; ++i) zh += "\xE4\xB8\xAD";   // 20 x U+4E2D
    for (const std::size_t n : {10u, 24u, 40u, 63u}) {
        const std::string cut = Fit(zh, n);
        CHECK(ValidUtf8(cut));
        CHECK(cut.size() <= n);
        CHECK(Halves(cut) <= 2 * n);
    }
}

TEST_CASE("text fit: a wide script's name is cut by its width, not as one letter each") {
    std::string ko;
    for (int i = 0; i < 28; ++i) ko += "\xED\x95\x9C";   // 28 x U+D55C
    CHECK(Halves(ko) == 28 * 4);
    const std::string cut = ko.substr(0, PrefixEnd(ko, ko.size(), 2 * 28 - 6));
    CHECK(ValidUtf8(cut));
    CHECK(Halves(cut) <= 50);
    CHECK(cut.size() < ko.size());
}

TEST_CASE("text fit: LineEnd breaks at a space, and never inside a letter of a text with none") {
    const std::string en = "Two players on this PC with one game each";
    const std::size_t end = LineEnd(en, 0, 24);
    CHECK(end <= 24);
    CHECK(en[end] == ' ');
    std::string zh;
    for (int i = 0; i < 30; ++i) zh += "\xE4\xB8\xAD";
    std::size_t at = 0;
    int lines = 0;
    while (at < zh.size() && lines < 40) {
        const std::size_t e = LineEnd(zh, at, 24);
        REQUIRE(e > at);
        CHECK(ValidUtf8(zh.substr(at, e - at)));
        CHECK(Halves(zh.substr(at, e - at)) <= 48);
        at = e;
        ++lines;
    }
    CHECK(at == zh.size());
}

TEST_CASE("text fit: a text the game drew wider than its box is cut to the width that fits") {
    // (menu-polish-01113: "Co-op came with the game", 24 letters, ran past its button)
    const std::string row = "Co-op came with the game";
    CHECK(CoopTextFit::LettersForWidth(row, 200.0f, 220.0f) == 0);   // (fits: nothing cut)
    CHECK(CoopTextFit::LettersForWidth(row, 220.0f, 220.0f) == 0);
    const std::size_t n = CoopTextFit::LettersForWidth(row, 264.0f, 220.0f);
    CHECK(n == 20);                                                   // (24 letters at 220/264)
    CHECK(CoopTextFit::Fit(row, n).size() <= 20);
    CHECK(CoopTextFit::Fit(row, n).find("...") != std::string::npos);
    CHECK(CoopTextFit::LettersForWidth(row, 221.0f, 220.0f) == 23);   // (a hair too wide: always a letter shorter)
    CHECK(CoopTextFit::LettersForWidth(row, 2000.0f, 220.0f) == 4);   // (never below one letter and "...")
    CHECK(CoopTextFit::LettersForWidth("Back", 500.0f, 100.0f) == 0); // (nothing to cut)
    CHECK(CoopTextFit::LettersForWidth(row, 300.0f, 0.0f) == 0);      // (no box read: left as it is)
}

TEST_CASE("text fit: a tag at the end is kept whole and the words before it are cut (menu-restart-c41)") {
    const std::string tag = " (restart)";
    CHECK(FitTail("Aspect ratio", tag, 30) == "Aspect ratio (restart)");   // (both fit: as they are)
    const std::string cut = FitTail("A very long setting name that cannot fit", tag, 30);
    CHECK(cut.size() <= 30);
    CHECK(Halves(cut) <= 60);
    CHECK(cut.substr(cut.size() - tag.size()) == tag);
    CHECK(cut.find("...") != std::string::npos);
    CHECK(FitTail("Name", tag, 12).empty());   // (no room for 4 letters of the name: the caller picks)
    const std::string zh = "\xE7\x94\xBB\xE9\x9D\xA2\xE8\xAE\xBE\xE7\xBD\xAE";   // (4 wide letters, 12 bytes)
    const std::string wide = FitTail(zh + zh + zh, tag, 30);
    CHECK(ValidUtf8(wide));
    CHECK(wide.size() <= 30);
    CHECK(wide.substr(wide.size() - tag.size()) == tag);
}

TEST_CASE("text fit: the width fit's words with a tag: whole, the brief tag, then cut before the tag") {
    const std::string tag = " (restart)", brief = " *", name = "Intel shader compiles";
    const std::string words = name + tag;
    CHECK(FitShown(words, tag, brief, false, 0) == words);
    CHECK(FitShown(words, tag, brief, true, 0) == name + brief);   // (0.11.12's text, exactly)
    const std::string cut = FitShown(words, tag, brief, false, 25);
    CHECK(cut.substr(cut.size() - tag.size()) == tag);
    CHECK(cut.size() <= 25);
    const std::string cut_brief = FitShown(words, tag, brief, true, 16);
    CHECK(cut_brief.substr(cut_brief.size() - 2) == brief);
    CHECK(cut_brief.size() <= 16);
    // No tag, or words that do not end in it (a translation changed them): the plain cut, as before.
    CHECK(FitShown(words, "", "", false, 25) == Fit(words, 25));
    CHECK(FitShown("Other words here, longer than ten", tag, brief, true, 10) == Fit("Other words here, longer than ten", 10));
    CHECK(FitShown("Abc", "", "", false, 0) == "Abc");
    // A tag too long for the budget: the plain cut, never "".
    CHECK(FitShown(words, tag, "", false, 8) == Fit(words, 8));
}

TEST_CASE("text fit: row 429: the font's scale is learned on drawn values and measures words the game keeps no width for") {
    FontScale s;
    CHECK_FALSE(s.Known());
    CHECK(s.Of(1000) == 0.0f);   // (nothing learned: nothing measured, the name is not cut)
    CHECK_FALSE(s.Learn(30.0f, 100));   // (a value of a letter or two: too short)
    CHECK_FALSE(s.Learn(0.0f, 500));    // (no width kept)
    CHECK_FALSE(s.Learn(5000.0f, 500)); // (10 a unit: not a width)
    CHECK_FALSE(s.Known());
    CHECK(s.Learn(270.0f, 500));
    CHECK(s.Of(1000) == doctest::Approx(540.0f));
    CHECK(s.Learn(330.0f, 500));        // (sums: the scale over every value read)
    CHECK(s.Of(1000) == doctest::Approx(600.0f));
    // a name measured 2000 units at that scale (1200) in a box of 908 is cut, as a drawn one would be
    CHECK(LettersForWidth(std::string(40, 'a'), s.Of(2000), 908.0f) == 30);
}

TEST_CASE("text fit: rows-0131: the kept box reads as the game keeps it for centred words, else not") {
    CHECK(CentredBoxReads(-147.35f, 294.7f));   // (the strip's Collection: left -width/2)
    CHECK(CentredBoxReads(-147.0f, 294.7f));    // (rounding)
    CHECK_FALSE(CentredBoxReads(0.0f, 294.7f));     // (left-aligned or another field)
    CHECK_FALSE(CentredBoxReads(-147.35f, 0.0f));   // (no width)
    CHECK_FALSE(CentredBoxReads(54.0f, 78.0f));
}
