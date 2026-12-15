// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Invasion (coop_invasion.h).
#include "coop_invasion.h"

#include <algorithm>
#include <cctype>

#include "coop_possess.h"  // the shared colours

namespace CoopInvasion {
namespace {

constexpr std::string_view kLetters = "ADRLU";   // Note's order

Song Must(std::string_view letters) { return *SongOf(letters); }

}  // namespace

std::optional<Song> SongOf(std::string_view letters) {
    Song song;
    for (char c : letters) {
        if (std::isspace(static_cast<unsigned char>(c))) continue;
        const auto at = kLetters.find(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        if (at == std::string_view::npos) return std::nullopt;
        song.push_back(static_cast<Note>(at));
    }
    return song;
}

std::string LettersOf(const Song& song) {
    std::string out;
    for (Note n : song) out.push_back(kLetters[static_cast<std::size_t>(n)]);
    return out;
}

const std::vector<std::pair<std::string, Song>>& GameSongs() {
    // A is A, the C buttons are their directions (the game's own notation).
    static const std::vector<std::pair<std::string, Song>> songs = {
        {"Zelda's Lullaby", Must("LURLUR")},  {"Epona's Song", Must("ULRULR")},
        {"Saria's Song", Must("DRLDRL")},     {"Sun's Song", Must("RDURDU")},
        {"Song of Time", Must("RADRAD")},     {"Song of Storms", Must("ADUADU")},
        {"Minuet of Forest", Must("AULRLR")}, {"Bolero of Fire", Must("DADARDRD")},
        {"Serenade of Water", Must("ADRRL")}, {"Requiem of Spirit", Must("ADARDA")},
        {"Nocturne of Shadow", Must("LRRALRD")}, {"Prelude of Light", Must("URURLU")},
    };
    return songs;
}

std::string CheckSong(const Song& song) {
    if (song.size() < 5) return "shorter than 5 notes";
    if (song.size() > 8) return "longer than 8 notes";
    for (const auto& [name, game] : GameSongs()) {
        if (std::search(song.begin(), song.end(), game.begin(), game.end()) != song.end()) {
            return "it holds " + name;
        }
    }
    return {};
}

const Song& InvasionSong() {
    static const Song song = Must("ULDULD");
    return song;
}

bool SongReader::Play(Note note) {
    notes_.push_back(note);
    if (notes_.size() > song_.size()) notes_.erase(notes_.begin());
    if (!song_.empty() && notes_ == song_) {
        notes_.clear();
        return true;
    }
    return false;
}

std::vector<std::pair<std::uint8_t, std::uint32_t>> InvaderLook() {
    constexpr std::uint32_t dark = CoopPossess::kShadowColour;
    constexpr std::uint32_t glow = CoopPossess::kGlowColour;
    constexpr std::uint32_t blade = 0x3A0E12;   // a dark red blade
    constexpr std::uint32_t hair = 0x0C0A0C;
    // CoopLook::Part numbers: tunic 0, Goron 1, Zora 2, Hylian frame 3 face 4 emblem 5, Mirror rim 6 face 7, Deku 8,
    // blades and hilts 9 to 14, boots 15, gauntlets 16, cap trim 17, eyes 18, hair 19.
    return {{0, dark},  {1, dark},   {2, dark},  {3, dark},  {4, dark},  {5, glow},  {6, glow},
            {7, dark},  {8, dark},   {9, blade}, {10, dark}, {11, blade}, {12, dark}, {13, blade},
            {14, dark}, {15, dark},  {16, dark}, {17, glow}, {18, glow}, {19, hair}};
}

void Invasion::Finish(Out& out, End end, std::string line) {
    out.end = end;
    out.go_home = phase_ == Phase::invading || phase_ == Phase::seeking;
    out.look_off = phase_ == Phase::invading;
    out.lines.push_back(std::move(line));
    phase_ = Phase::home;
}

Invasion::Out Invasion::Step(const In& in) {
    Out out;
    switch (phase_) {
    case Phase::home:
        if (in.song_played) {
            phase_ = Phase::seeking;
            since_ms_ = in.now_ms;
            out.seek = true;
            out.lines.push_back("invasion: the song is played; looking for a world to invade");
        }
        break;
    case Phase::seeking:
        if (in.call_off) {
            Finish(out, End::called_off, "invasion: called off");
        } else if (in.in_world) {
            phase_ = Phase::invading;
            since_ms_ = in.now_ms;
            out.look_on = true;
            out.lines.push_back("invasion: you are invading; defeat the world's host");
        } else if (in.now_ms - since_ms_ >= kJoinWaitMs) {
            Finish(out, End::no_world, "invasion: no world to invade was found");
        }
        break;
    case Phase::invading:
        if (in.we_down) {
            Finish(out, End::lost, "invasion: you were defeated; back to your world");
        } else if (in.host_down.value_or(false)) {
            Finish(out, End::won, "invasion: you defeated the world's host; back to your world");
        } else if (!in.host_here) {
            Finish(out, End::host_left, "invasion: the host left; back to your world");
        } else if (in.call_off) {
            Finish(out, End::called_off, "invasion: you left the world");
        } else if (in.now_ms - since_ms_ >= kInvasionMs) {
            Finish(out, End::timed_out, "invasion: time is up; back to your world");
        }
        break;
    }
    return out;
}

std::vector<std::string> Victim::Heard(std::uint8_t player, const std::string& name, bool invading) {
    std::vector<std::string> lines;
    if (invading && invader_ == 0) {
        invader_ = player;
        lines.push_back(name + " is invading your world!");
    } else if (!invading && invader_ == player && player != 0) {
        invader_ = 0;
        lines.push_back(name + " has left your world");
    }
    return lines;
}

std::vector<std::uint8_t> InvaderValue(bool invading) { return {1, static_cast<std::uint8_t>(invading ? 1 : 0)}; }

std::optional<bool> ReadInvaderValue(const std::vector<std::uint8_t>& value) {
    if (value.size() < 2 || value[0] != 1 || value[1] > 1) return std::nullopt;
    return value[1] == 1;
}

}  // namespace CoopInvasion
