// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Invasion's game side (coop_invasion_game.h).
#include "coop_invasion_game.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <set>
#include <utility>
#include <variant>

#include "coop/net/client.hpp"
#include "coop_invasion.h"
#include "coop_mod_data.h"

namespace CoopInvasionGame {
namespace {

struct Glue {
    std::mutex mutex;
    Asked asked;
    bool host_down = false;
    bool we_down = false;
    CoopInvasion::Victim victim;
    CoopInvasion::SongBook songs;
    std::optional<std::string> song_save;
    std::set<std::uint8_t> invading;   // the players whose value says so now
    std::vector<std::string> lines;
};
Glue& TheGlue() {
    static Glue glue;
    return glue;
}

}  // namespace

bool OnChat(std::string_view text) {
    const auto command = CoopInvasion::ParseCommand(text);
    if (!command) return false;
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    switch (*command) {
    case CoopInvasion::Command::start: g.asked.start = true; break;
    case CoopInvasion::Command::stop: g.asked.stop = true; break;
    case CoopInvasion::Command::song:
        g.lines.push_back("invasion: your invasion song is " + CoopInvasion::ButtonsOf(g.songs.Current()) +
                          " on the Ocarina. /invade song record learns another, /invade song default");
        break;
    case CoopInvasion::Command::record:
        for (auto& line : g.songs.Record().lines) g.lines.push_back(std::move(line));
        break;
    case CoopInvasion::Command::default_song:
        g.songs.Use(CoopInvasion::InvasionSong());
        g.song_save = std::string();
        g.lines.push_back("invasion: your invasion song is " + CoopInvasion::ButtonsOf(g.songs.Current()) + " again");
        break;
    case CoopInvasion::Command::bad:
        g.lines.push_back("invasion: /invade starts one, /invade stop ends it, /invade song shows your song");
        break;
    }
    return true;
}

namespace {
void Take(Glue& g, CoopInvasion::SongBook::Heard heard) {
    for (auto& line : heard.lines) g.lines.push_back(std::move(line));
    if (heard.learnt) g.song_save = CoopInvasion::LettersOf(*heard.learnt);
    if (heard.played) {
        g.asked.start = true;
        g.lines.push_back("invasion: you played the invasion song");
    }
}
}  // namespace

void OcarinaNote(std::uint8_t note) {
    const auto n = CoopInvasion::NoteOfOcarina(note);
    if (!n) return;
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    Take(g, g.songs.Note(*n));
}

void OcarinaAway() {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    Take(g, g.songs.Away());
}

void UseSong(std::string_view letters) {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    const auto song = CoopInvasion::SongOf(letters);
    g.songs.Use(song && !song->empty() && CoopInvasion::CheckSong(*song).empty() ? *song : CoopInvasion::InvasionSong());
}

std::optional<std::string> TakeSongSave() {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    return std::exchange(g.song_save, std::nullopt);
}

Asked TakeAsked() {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    return std::exchange(g.asked, {});
}

void OnEvent(const coop::net::Event& event, coop::net::Client& client) {
    using coop::net::EventKind;
    Glue& g = TheGlue();
    if (event.kind == EventKind::welcomed || event.kind == EventKind::reconnected ||
        event.kind == EventKind::disconnected) {
        std::lock_guard lock(g.mutex);
        g.host_down = g.we_down = false;
        return;
    }
    if (event.kind != EventKind::message) return;
    if (const auto* r = std::get_if<coop::protocol::PvpResult>(&event.message); r && r->life <= 0) {
        std::lock_guard lock(g.mutex);
        const std::uint8_t me = client.player_number();
        if (r->player_number == me) g.we_down = true;
        if (r->player_number == client.host_number() && r->attacker == me && me != 0) g.host_down = true;
    }
}

bool TakeHostDown() {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    return std::exchange(g.host_down, false);
}

bool TakeWeDown() {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    return std::exchange(g.we_down, false);
}

bool HostHere() {
    const std::uint8_t host = CoopModData::HostNumber();
    const auto players = CoopModData::Players();
    return host != 0 &&
           std::any_of(players.begin(), players.end(), [&](const auto& p) { return p.first == host; });
}

void SetInvading(bool invading) {
    const auto value = CoopInvasion::InvaderValue(invading);
    CoopModData::Set(kModId, kKey, value);
}

void Frame() {
    const auto players = CoopModData::Players();
    const std::uint8_t me = CoopModData::MyNumber();
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    std::set<std::uint8_t> now;
    for (const auto& [number, name] : players) {
        if (number == me) continue;
        const auto value = CoopModData::Get(number, kModId, kKey);
        const auto invading = value ? CoopInvasion::ReadInvaderValue(*value) : std::nullopt;
        if (invading.value_or(false)) now.insert(number);
        for (auto& line : g.victim.Heard(number, name, invading.value_or(false))) g.lines.push_back(std::move(line));
    }
    // A player who left with the value on: gone from the world.
    if (const std::uint8_t was = g.victim.Invader(); was != 0 && !now.contains(was)) {
        for (auto& line : g.victim.Heard(was, "The invader", false)) g.lines.push_back(std::move(line));
    }
    g.invading = std::move(now);
}

void Say(std::string line) {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    g.lines.push_back(std::move(line));
}

std::vector<std::string> TakeLines() {
    Glue& g = TheGlue();
    std::lock_guard lock(g.mutex);
    return std::exchange(g.lines, {});
}

}  // namespace CoopInvasionGame
