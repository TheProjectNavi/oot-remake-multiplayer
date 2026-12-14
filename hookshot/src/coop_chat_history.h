// SPDX-License-Identifier: GPL-3.0-or-later
// The session's chat to look back at (player report 282: "Is it no longer possible to view the in-game chat
// history?"). The banner shows each line once, for a few seconds (coop_native_ui.h, ChatFeed); the log keeps the
// session's last CoopChat::kHistory lines (1000: chat and notices, as the banner shows both; lichii/hook/coop_chat.h),
// and a new session starts with none (the log is the session's: CoopHook::ChatHistory).
// Its home: the - menu's Players view and Chat view, whose list on the right of the page (the game's own Options rows,
// Pa_List_01..07, on the list's own card) shows it bottom-anchored, the newest at the foot, the game's own ZL / ZR
// icons while there is more that way (design-menu-ux 3.3, below).
// Logic only: tests/hookshot/chat_history_test.cpp.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include "coop_menu_tint.h"
#include "coop_text_fit.h"

namespace CoopChatHistory {

// chat-box-340: each line says when it came, on the player's own clock: "12:03 Saria: hi" (24-hour, as the game's
// own clock texts; the time zone is the PC's). Clock: the hour and minute as that text; Stamp: a line `age_ms` old.
inline std::string Clock(int hour, int minute) {
    hour = std::clamp(hour, 0, 23);
    minute = std::clamp(minute, 0, 59);
    std::string s;
    s.push_back(static_cast<char>('0' + hour / 10));
    s.push_back(static_cast<char>('0' + hour % 10));
    s.push_back(':');
    s.push_back(static_cast<char>('0' + minute / 10));
    s.push_back(static_cast<char>('0' + minute % 10));
    return s;
}
inline std::string Stamp(std::uint64_t age_ms) {
    const auto at = std::chrono::system_clock::now() - std::chrono::milliseconds(age_ms);
    const std::time_t t = std::chrono::system_clock::to_time_t(at);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &t) != 0) return "--:--";
#else
    if (localtime_r(&t, &local) == nullptr) return "--:--";
#endif
    return Clock(local.tm_hour, local.tm_min);
}
inline std::string Stamped(std::uint64_t age_ms, const std::string& line) { return Stamp(age_ms) + " " + line; }

// design-menu-ux 3.3 (G1, owner 2026-12-06: "the chat history page looks like doodoo"): the history reads like a chat.
// A message is a NAME row (the speaker in their colour, the time alone at the right, dim) then its text rows, full
// width, wrapped at whole words, no indent marks; one speaker's messages inside kGroupMs share one name row. A notice
// (joined, left, an item) is its own dim rows, no name row. A gold "New" row stands before the first message from
// another player that came since the player last had the chat on screen (SeenMs). The list is bottom-anchored: the
// newest row on the list's last row, and it scrolls by a row or by a view, stopping at both ends (no wrap-around).
inline constexpr std::uint64_t kGroupMs = 2 * 60 * 1000;
// Two looks at one line can differ by a frame in age (CoopNativeUi::ChatFeed::kSameMs): a line is new only when it
// came more than this after the seen mark.
inline constexpr std::uint64_t kSameMs = 500;

struct Msg {
    std::string speaker;        // "" for a notice; our own: the caller's word for us ("You")
    std::string text;           // what was said (a notice: its words, in the player's language)
    std::string time;           // "12:03" (Stamp), shown beside the name
    bool notice = false;
    bool self = false;          // ours: never "new"
    std::uint8_t tint = 0;      // the speaker's colour (CoopMenuTint::Player), 0 the game's
    std::uint64_t came_ms = 0;  // when it came, on the steady ms clock (now - age)
};

enum class RowKind : std::uint8_t { kName, kText, kNotice, kNew };
struct Row {
    RowKind kind = RowKind::kText;
    std::string text, value;    // value: the name row's time
    std::uint8_t tint = 0;      // CoopMenuTint
    bool operator==(const Row&) const = default;
};

// `text` as rows of at most `n` letters (CoopTextFit's widths and bytes), at whole words; "" one empty row.
inline std::vector<std::string> Wrap(const std::string& text, std::size_t n) {
    n = std::max<std::size_t>(n, 8);
    std::vector<std::string> rows;
    if (text.empty()) return {std::string()};
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t end = CoopTextFit::LineEnd(text, at, n);
        std::string row = text.substr(at, end - at);
        while (!row.empty() && row.back() == ' ') row.pop_back();
        rows.push_back(std::move(row));
        at = end;
        while (at < text.size() && text[at] == ' ') ++at;   // (the space it broke at: not at a row's start)
    }
    return rows;
}

// The first message that is new for the seen mark `seen_ms` (another player's chat, not a notice, not ours), or
// msgs.size() when none is.
inline std::size_t FirstNew(const std::vector<Msg>& msgs, std::uint64_t seen_ms) {
    for (std::size_t i = 0; i < msgs.size(); ++i) {
        const Msg& m = msgs[i];
        if (!m.notice && !m.self && m.came_ms > seen_ms && m.came_ms - seen_ms > kSameMs) return i;
    }
    return msgs.size();
}

// The rows of `msgs` (oldest first), `width` letters a row, the "New" row (`new_word`, the caller's language) before
// msgs[first_new] (msgs.size(): none).
inline std::vector<Row> Build(const std::vector<Msg>& msgs, std::size_t width, std::size_t first_new,
                              const std::string& new_word = "New") {
    std::vector<Row> rows;
    const Msg* last = nullptr;   // the message the open name row belongs to (nullptr: none open)
    for (std::size_t i = 0; i < msgs.size(); ++i) {
        const Msg& m = msgs[i];
        if (i == first_new) {
            rows.push_back(Row{RowKind::kNew, new_word, "", CoopMenuTint::kGold});
            last = nullptr;
        }
        if (m.notice) {
            for (std::string& r : Wrap(m.text, width)) rows.push_back(Row{RowKind::kNotice, std::move(r), "", CoopMenuTint::kDim});
            last = nullptr;
            continue;
        }
        const bool same = last != nullptr && last->speaker == m.speaker && last->self == m.self &&
                          m.came_ms >= last->came_ms && m.came_ms - last->came_ms <= kGroupMs;
        if (!same) rows.push_back(Row{RowKind::kName, m.speaker, m.time, m.tint});
        for (std::string& r : Wrap(m.text, width)) rows.push_back(Row{RowKind::kText, std::move(r), "", CoopMenuTint::kNone});
        last = &m;
    }
    return rows;
}

// The place read: how many rows back from the newest the list's last row is (0: it follows the newest), and how
// many rows there were when it was kept. While scrolled back, rows that came since move the place back as far, so
// the rows being read stay where they are; it never goes past the oldest.
struct Place {
    int back = 0;
    int total = 0;
    bool operator==(const Place&) const = default;
};
inline int MostBack(int total, int view) { return std::max(0, total - std::max(1, view)); }
inline int Back(Place p, int total, int view) {
    int back = p.back;
    if (back > 0 && total > p.total) back += total - p.total;   // (new rows below: the rows read stay put)
    return std::clamp(back, 0, MostBack(total, view));
}
// `by` rows older (> 0) or newer (< 0) from `p`, kept at `total` rows: stops at both ends.
inline Place Scroll(Place p, int total, int view, int by) {
    return Place{std::clamp(Back(p, total, view) + by, 0, MostBack(total, view)), total};
}
// A whole view older (dir < 0, ZL) or newer (dir > 0, ZR).
inline Place Page(Place p, int total, int view, int dir) { return Scroll(p, total, view, dir < 0 ? view : -view); }
inline bool MoreOlder(Place p, int total, int view) { return Back(p, total, view) < MostBack(total, view); }
inline bool MoreNewer(Place p, int total, int view) { return Back(p, total, view) > 0; }

// The `view` rows shown, top to bottom, bottom-anchored: the newest (or the row `back` rows up) on the last; fewer
// rows than the view: empty rows above them.
inline std::vector<Row> Window(const std::vector<Row>& rows, Place p, int view) {
    view = std::max(1, view);
    const int total = static_cast<int>(rows.size());
    const int end = total - Back(p, total, view);
    const int start = std::max(0, end - view);
    std::vector<Row> out(static_cast<std::size_t>(view - (end - start)));
    out.insert(out.end(), rows.begin() + start, rows.begin() + end);
    return out;
}

// The seen mark: when the newest chat line the player has had on screen came (steady ms). The chat window (CoopTalk,
// coop_hookshot.cpp) moves it on as it shows a line; the chat page as it is left. From any thread.
inline std::atomic<std::uint64_t> g_seen_ms{0};
inline void Saw(std::uint64_t came_ms) {
    std::uint64_t was = g_seen_ms.load();
    while (came_ms > was && !g_seen_ms.compare_exchange_weak(was, came_ms)) {
    }
}
inline std::uint64_t SeenMs() { return g_seen_ms.load(); }

// The chat page's "New" row while it is shown: the seen mark as it was when the page came on screen (the row stays
// while the page is up), and the newest line it showed (seen once the page goes). The page counts as gone when it
// was not drawn for kGoneMs.
class NewMark {
public:
    static constexpr std::uint64_t kGoneMs = 1000;
    // The page drawn at `now_ms` with `newest_ms` its newest line's arrival: the mark the "New" row follows.
    std::uint64_t Drawn(std::uint64_t now_ms, std::uint64_t newest_ms) {
        if (drawn_ms_ == 0 || now_ms > drawn_ms_ + kGoneMs) {   // (shown again: what it showed last time is seen)
            if (drawn_ms_ != 0) Saw(newest_ms_);
            from_ms_ = SeenMs();
        }
        drawn_ms_ = now_ms;
        newest_ms_ = std::max(newest_ms_, newest_ms);
        return from_ms_;
    }

private:
    std::uint64_t drawn_ms_ = 0, newest_ms_ = 0, from_ms_ = 0;
};

}  // namespace CoopChatHistory
