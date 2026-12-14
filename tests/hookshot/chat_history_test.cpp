// SPDX-License-Identifier: GPL-3.0-or-later
// The session's chat to look back at (hookshot/src/coop_chat_history.h, player report 282).
#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "coop_chat_history.h"
#include "coop_text_fit.h"

using namespace CoopChatHistory;

namespace {
Msg Said(const std::string& who, const std::string& text, std::uint64_t came_ms, std::uint8_t tint = 2, bool self = false) {
    Msg m;
    m.speaker = who, m.text = text, m.came_ms = came_ms, m.tint = tint, m.self = self, m.time = "12:03";
    return m;
}
Msg Notice(const std::string& text, std::uint64_t came_ms) {
    Msg m;
    m.notice = true, m.text = text, m.came_ms = came_ms;
    return m;
}
std::vector<Row> Numbered(int n) {
    std::vector<Row> rows;
    for (int i = 0; i < n; ++i) rows.push_back(Row{RowKind::kText, "r" + std::to_string(i), "", 0});
    return rows;
}
}  // namespace

TEST_CASE("chat history: design-menu-ux G1: a wrapped text is whole words, full width, no indent marks") {
    const std::vector<std::string> rows = Wrap("one two three four five six seven", 16);
    REQUIRE(rows.size() >= 3);
    std::string joined;
    for (const std::string& r : rows) {
        CHECK(r.size() <= 16);
        CHECK(CoopTextFit::Halves(r) <= 32);
        CHECK(r.rfind("  ", 0) != 0);   // (no two-space marks any more)
        joined += (joined.empty() ? "" : " ") + r;
    }
    CHECK(joined == "one two three four five six seven");   // (nothing lost, nothing doubled)
    for (const std::string& r : Wrap(std::string(40, 'W'), 16)) CHECK(CoopTextFit::Halves(r) <= 32);
    const std::string zh = "\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xBD\xA0\xE5\xA5\xBD"
                           "\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xBD\xA0\xE5\xA5\xBD";   // (12 CJK letters)
    for (const std::string& r : Wrap(zh, 10)) {
        CHECK(CoopTextFit::Halves(r) <= 20);
        CHECK(r.size() % 3 == 0);   // (whole letters)
    }
    CHECK(Wrap("", 46) == std::vector<std::string>{""});
}

TEST_CASE("chat history: design-menu-ux G1: a name row, then text rows, one speaker inside 2 minutes shares it") {
    const std::uint64_t t = 1000000;
    const std::vector<Msg> msgs = {Said("Saria", "hi", t), Said("Saria", "where are you", t + 60000),
                                   Said("Saria", "hello?", t + 60000 + kGroupMs + 1), Said("Malon", "here", t + 300000, 3),
                                   Said("You", "coming", t + 301000, 1, true)};
    const std::vector<Row> rows = Build(msgs, 46, msgs.size());
    REQUIRE(rows.size() == 9);
    CHECK(rows[0] == Row{RowKind::kName, "Saria", "12:03", 2});   // (the speaker in their colour, the time at the right)
    CHECK(rows[1] == Row{RowKind::kText, "hi", "", CoopMenuTint::kNone});
    CHECK(rows[2] == Row{RowKind::kText, "where are you", "", CoopMenuTint::kNone});   // (inside 2 minutes: no name again)
    CHECK(rows[3].kind == RowKind::kName);   // (past 2 minutes: the name again)
    CHECK(rows[4].text == "hello?");
    CHECK(rows[5] == Row{RowKind::kName, "Malon", "12:03", 3});
    CHECK(rows[6].text == "here");
    CHECK(rows[7] == Row{RowKind::kName, "You", "12:03", 1});
    CHECK(rows[8].text == "coming");
    // (a long text: on over the next rows, each within the width)
    const std::vector<Row> lng = Build({Said("Saria", std::string(30, 'a') + " " + std::string(30, 'b'), t)}, 46, 1);
    REQUIRE(lng.size() == 3);
    CHECK(lng[1].text == std::string(30, 'a'));
    CHECK(lng[2].text == std::string(30, 'b'));
}

TEST_CASE("chat history: design-menu-ux G1: a notice is dim rows of its own, no name row, and splits a speaker's run") {
    const std::uint64_t t = 1000000;
    const std::vector<Row> rows = Build({Said("Saria", "hi", t), Notice("Mido joined the game", t + 1000),
                                         Said("Saria", "hi Mido", t + 2000)}, 46, 3);
    REQUIRE(rows.size() == 5);
    CHECK(rows[2] == Row{RowKind::kNotice, "Mido joined the game", "", CoopMenuTint::kDim});
    CHECK(rows[3].kind == RowKind::kName);   // (after a notice the speaker is named again)
    CHECK(Build({}, 46, 0).empty());
}

TEST_CASE("chat history: design-menu-ux G1: the gold New row before the first other player's line since the seen mark") {
    const std::uint64_t t = 1000000;
    std::vector<Msg> msgs = {Said("Saria", "old", t), Said("You", "mine", t + 5000, 1, true),
                             Notice("Mido joined the game", t + 6000), Said("Saria", "new one", t + 7000),
                             Said("Saria", "new two", t + 8000)};
    // Seen up to "old": ours and the notice are never new; the first new is Saria's "new one".
    CHECK(FirstNew(msgs, t) == 3);
    CHECK(FirstNew(msgs, t + 8000) == msgs.size());       // (all seen: no New row)
    CHECK(FirstNew(msgs, t + 7000 - kSameMs) == 4);         // (a line within a frame's jitter of the mark: seen)
    const std::vector<Row> rows = Build(msgs, 46, FirstNew(msgs, t), "New");
    std::size_t at = 0;
    while (at < rows.size() && rows[at].kind != RowKind::kNew) ++at;
    REQUIRE(at < rows.size());
    CHECK(rows[at] == Row{RowKind::kNew, "New", "", CoopMenuTint::kGold});
    CHECK(rows[at + 1] == Row{RowKind::kName, "Saria", "12:03", 2});   // (the speaker named again under it)
    CHECK(rows[at + 2].text == "new one");
    CHECK(rows[at + 3].text == "new two");   // (grouped under that name)
    CHECK(rows.size() == at + 4);
    CHECK(Build(msgs, 46, msgs.size()).size() == rows.size() - 1);   // (no New: just that row less)
}

TEST_CASE("chat history: design-menu-ux G1: the seen mark, and the New row kept while the page is up, cleared after") {
    g_seen_ms = 0;
    Saw(5000);
    Saw(3000);   // (never back)
    CHECK(SeenMs() == 5000);
    NewMark mark;
    CHECK(mark.Drawn(100000, 9000) == 5000);    // (opened: the mark as it was)
    Saw(9500);                                   // (meanwhile: the chat window showed a line)
    CHECK(mark.Drawn(100500, 12000) == 5000);   // (still up: the New row stays where it was)
    // Gone for a while (another view, the menu closed), then up again: what it showed is seen; the New row is gone.
    CHECK(mark.Drawn(100500 + NewMark::kGoneMs + 1, 12000) == 12000);
    CHECK(SeenMs() == 12000);
    g_seen_ms = 0;
}

TEST_CASE("chat history: design-menu-ux G1: bottom-anchored, the newest view full, by row and by view, stops at both ends") {
    const std::vector<Row> rows = Numbered(20);
    const int total = 20;
    for (const int view : {7, 6}) {   // (8 list panes: 7 rows under the foot; a pack with 7: 6)
        CAPTURE(view);
        Place p;
        std::vector<Row> w = Window(rows, p, view);
        REQUIRE(static_cast<int>(w.size()) == view);
        CHECK(w.back().text == "r19");                                   // (the newest on the last row)
        CHECK(w.front().text == "r" + std::to_string(20 - view));        // (the newest view full)
        CHECK(MoreOlder(p, total, view));
        CHECK_FALSE(MoreNewer(p, total, view));
        p = Scroll(p, total, view, 1);   // (a row older)
        CHECK(Window(rows, p, view).back().text == "r18");
        CHECK(MoreNewer(p, total, view));
        p = Page(p, total, view, -1);    // (ZL: a view older)
        CHECK(Window(rows, p, view).back().text == "r" + std::to_string(18 - view));
        for (int i = 0; i < 10; ++i) p = Page(p, total, view, -1);   // (stops at the oldest: no wrap-around)
        CHECK(Window(rows, p, view).front().text == "r0");
        CHECK(Window(rows, p, view).back().text == "r" + std::to_string(view - 1));
        CHECK_FALSE(MoreOlder(p, total, view));
        CHECK(Scroll(p, total, view, 1) == Place{MostBack(total, view), total});
        for (int i = 0; i < 10; ++i) p = Page(p, total, view, 1);    // (stops at the newest)
        CHECK(p.back == 0);
        CHECK(Window(rows, p, view).back().text == "r19");
        CHECK(Scroll(p, total, view, -1).back == 0);
    }
    // Fewer rows than the view: they sit at the foot, empty rows above, nothing to page.
    const std::vector<Row> few = Window(Numbered(3), Place{}, 7);
    REQUIRE(few.size() == 7);
    CHECK(few[3].text.empty());
    CHECK(few[4].text == "r0");
    CHECK(few[6].text == "r2");
    CHECK_FALSE(MoreOlder(Place{}, 3, 7));
    CHECK_FALSE(MoreNewer(Place{}, 3, 7));
    CHECK(Window({}, Place{}, 7).size() == 7);
}

TEST_CASE("chat history: design-menu-ux G1: while scrolled back new lines do not move the rows read, at the newest it follows") {
    const int view = 7;
    Place p = Scroll(Place{}, 20, view, 5);   // (5 rows back, kept at 20 rows)
    CHECK(Window(Numbered(20), p, view).back().text == "r14");
    CHECK(Window(Numbered(24), p, view).back().text == "r14");   // (4 rows came: the same rows still read)
    CHECK(MoreNewer(p, 24, view));
    CHECK(Window(Numbered(24), Place{}, view).back().text == "r23");   // (at the newest: it follows)
    // ZR from there goes on from the place read, not from the place kept.
    const Place on = Page(p, 24, view, 1);
    CHECK(on.back == 2);
    CHECK(on.total == 24);
    CHECK(Window(Numbered(24), on, view).back().text == "r21");
    // The oldest lines dropped meanwhile (fewer rows): never past the oldest.
    CHECK(Window(Numbered(5), Place{30, 40}, view).front().text.empty());
    CHECK(Window(Numbered(5), Place{30, 40}, view).back().text == "r4");
}

TEST_CASE("chat history: chat-box-340: each line with the time it came, 24-hour, on the PC's clock") {
    CHECK(CoopChatHistory::Clock(0, 0) == "00:00");
    CHECK(CoopChatHistory::Clock(9, 5) == "09:05");
    CHECK(CoopChatHistory::Clock(23, 59) == "23:59");
    CHECK(CoopChatHistory::Clock(24, 60) == "23:59");   // (never more than the clock has)
    const std::string row = CoopChatHistory::Stamped(0, "Saria: hi");
    REQUIRE(row.size() == 5 + 1 + 9);
    CHECK(row[2] == ':');
    CHECK(row.substr(5) == " Saria: hi");
    // A line an hour old says an hour earlier (mod 24 h).
    // (read again while the clock turned an hour between the two reads; review-c123-25 nit 5. A DST change in that
    // hour may still show 0 or 2: CI runs on UTC)
    std::string now, before;
    for (int tries = 0; tries < 3; ++tries) {
        now = CoopChatHistory::Stamp(0), before = CoopChatHistory::Stamp(3600000);
        if (CoopChatHistory::Stamp(0).substr(0, 2) == now.substr(0, 2)) break;
    }
    const int h_now = std::stoi(now.substr(0, 2)), h_before = std::stoi(before.substr(0, 2));
    CHECK((h_now - h_before + 24) % 24 == 1);
}
