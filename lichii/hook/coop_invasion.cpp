// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Invasion (coop_invasion.h).
#include "coop_invasion.h"

#include <algorithm>
#include <array>
#include <string>
#include <cctype>

#include "coop_possess.h"  // the shared colours

namespace CoopInvasion {
namespace {

constexpr std::string_view kLetters = "ADRLU";   // Note's order

Song Must(std::string_view letters) { return *SongOf(letters); }

}  // namespace

std::optional<Note> NoteOfOcarina(std::uint8_t sound) {
    switch (sound) {
    case 4: return Note::a;
    case 7: return Note::down;
    case 11: return Note::right;
    case 13: return Note::left;
    case 16: return Note::up;
    default: return std::nullopt;
    }
}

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
    if (song.size() > kMaxSongNotes) return "longer than " + std::to_string(kMaxSongNotes) + " notes";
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

std::string ButtonsOf(const Song& song) {
    static constexpr std::array<char, 5> kButtons = {'L', 'R', 'Y', 'X', 'A'};   // Note's order
    std::string out;
    for (Note n : song) {
        if (!out.empty()) out.push_back(' ');
        out.push_back(kButtons[static_cast<std::size_t>(n)]);
    }
    return out;
}

SongBook::Heard SongBook::Record() {
    Heard h;
    recording_ = true;
    taken_.clear();
    h.lines.push_back("invasion: take out the Ocarina and play your song (5 to " + std::to_string(kMaxSongNotes) +
                      " notes), then put it away");
    return h;
}

void SongBook::Use(Song song) {
    song_ = song;
    reader_ = SongReader(std::move(song));
    recording_ = false;
    taken_.clear();
}

SongBook::Heard SongBook::Note(CoopInvasion::Note note) {
    Heard h;
    if (recording_) {
        if (taken_.size() < kMaxSongNotes + 1) taken_.push_back(note);   // (one over: said too long at the end)
        return h;
    }
    h.played = reader_.Play(note);
    return h;
}

SongBook::Heard SongBook::Away() {
    Heard h;
    reader_.Reset();
    if (!recording_) return h;
    if (taken_.empty()) return h;   // (taken out and put away without a note: still waiting)
    recording_ = false;
    const Song song = std::exchange(taken_, {});
    if (const std::string why = CheckSong(song); !why.empty()) {
        h.lines.push_back("invasion: that song cannot be used (" + why + "); your song stays " + ButtonsOf(song_) +
                          ". /invade song record tries again");
        return h;
    }
    Use(song);
    h.learnt = song;
    h.lines.push_back("invasion: your invasion song is " + ButtonsOf(song) + " now");
    return h;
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
    // blades and hilts 9 to 14, boots 15, gauntlets 16, cap trim 17, eyes 18, hair 19; and (co-op 0.13.0) the Navi's
    // body 30, glow 31 and wings 32: a dark fairy with a red light.
    return {{0, dark},  {1, dark},   {2, dark},  {3, dark},  {4, dark},  {5, glow},  {6, glow},
            {7, dark},  {8, dark},   {9, blade}, {10, dark}, {11, blade}, {12, dark}, {13, blade},
            {14, dark}, {15, dark},  {16, dark}, {17, glow}, {18, glow}, {19, hair}, {30, dark},
            {31, glow}, {32, dark}};
}

std::vector<RoomSeen> Invadable(const std::vector<RoomSeen>& rooms, int my_protocol, const std::string& own_room,
                                const std::vector<std::string>& tried) {
    const auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::vector<RoomSeen> out;
    for (const RoomSeen& r : rooms) {
        if (r.shown.substr(0, kInvadePrefix.size()) != kInvadePrefix) continue;
        if (r.protocol != my_protocol || r.room.empty() || (r.max > 0 && r.players >= r.max)) continue;
        if (!own_room.empty() && lower(r.room) == lower(own_room)) continue;
        if (std::any_of(tried.begin(), tried.end(), [&](const std::string& t) { return lower(t) == lower(r.room); }))
            continue;
        out.push_back(r);
    }
    return out;
}

void Trip::Home(Out& out, End end, std::string line) {
    out.end = end;
    if (step_ == Step::joining || step_ == Step::invading) out.leave = true;
    if (step_ == Step::invading) {
        out.look_off = true;
        out.share = false;
    }
    out.lines.push_back(std::move(line));
    if (step_ == Step::joining || step_ == Step::invading) {
        // (in the world's save now: back to the title, where our own save is loaded again)
        step_ = Step::going_home;
        out.to_title = true;
        out.lines.push_back("invasion: back to the title; load your own save there");
    } else {
        step_ = Step::idle;
    }
    room_.clear();
}

Trip::Out Trip::Advance(const In& in) {
    Out out;
    const std::uint64_t waited = in.now_ms - since_ms_;
    if (in.start && step_ != Step::idle) {
        out.lines.push_back("invasion: one is under way already (/invade stop ends it)");
    }
    switch (step_) {
    case Step::idle:
        if (in.stop) {
            out.lines.push_back("invasion: none is under way");
        } else if (in.start) {
            if (in.hosting) {
                out.lines.push_back("invasion: you host a world; stop hosting first");
            } else if (in.in_session) {
                out.lines.push_back("invasion: you are in a friend's game; leave it first");
            } else {
                step_ = Step::to_title;
                since_ms_ = in.now_ms;
                tried_.clear();
                out.to_title = !in.at_title;
                out.lines.push_back("invasion: to the title first, so your own save is never touched; then to a "
                                    "world to invade");
            }
        }
        break;
    case Step::to_title:
        if (in.stop) {
            Home(out, End::called_off, "invasion: called off");
        } else if (in.at_title) {
            step_ = Step::finding;
            since_ms_ = in.now_ms;
            out.want_rooms = true;
            out.lines.push_back("invasion: looking for a world that allows invaders");
        } else if (waited >= kTitleMs) {
            Home(out, End::called_off, "invasion: the game did not reach the title; called off");
        }
        break;
    case Step::finding: {
        out.want_rooms = true;
        if (in.stop) {
            Home(out, End::called_off, "invasion: called off");
            break;
        }
        const auto rooms = in.rooms ? Invadable(*in.rooms, in.my_protocol, in.own_room, tried_) : std::vector<RoomSeen>{};
        if (!rooms.empty()) {
            const RoomSeen& pick = rooms[in.random % rooms.size()];
            room_ = pick.room;
            tried_.push_back(pick.room);
            step_ = Step::joining;
            out.join = room_;
            out.want_rooms = false;
            out.lines.push_back("invasion: invading " + pick.shown.substr(kInvadePrefix.size()) + "...");
        } else if (waited >= kFindMs) {
            Home(out, End::no_world, "invasion: no world that allows invaders was found");
        }
        break;
    }
    case Step::joining:
        if (in.stop) {
            Home(out, End::called_off, "invasion: called off");
        } else if (in.connected) {
            step_ = Step::invading;
            since_ms_ = in.now_ms;
            out.look_on = true;
            out.share = true;
            out.lines.push_back("invasion: you are invading " + room_ + "; defeat its host");
        } else if (in.failed) {
            // (full, an invader there already, gone): another world, while the time lasts
            out.leave = true;
            step_ = Step::finding;
            room_.clear();
            out.want_rooms = true;
            out.lines.push_back("invasion: that world did not take you; trying another");
        } else if (waited >= kFindMs) {
            Home(out, End::no_world, "invasion: no world took you in time");
        }
        break;
    case Step::invading:
        if (in.we_down) {
            Home(out, End::lost, "invasion: you were defeated");
        } else if (in.host_down) {
            Home(out, End::won, "invasion: you defeated the world's host!");
        } else if (!in.connected || !in.host_here) {
            Home(out, End::host_left, "invasion: the world closed");
        } else if (in.stop) {
            Home(out, End::called_off, "invasion: you left the world");
        } else if (waited >= kInvasionMs) {
            Home(out, End::timed_out, "invasion: time is up");
        }
        break;
    case Step::going_home:
        if (in.at_title || in.now_ms - since_ms_ >= kTitleMs) {
            step_ = Step::idle;
        }
        break;
    }
    if (out.to_title && step_ == Step::going_home) since_ms_ = in.now_ms;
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

std::optional<Command> ParseCommand(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    std::string low(text);
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (low == "/invade") return Command::start;
    if (low == "/invade stop") return Command::stop;
    if (low == "/invade song") return Command::song;
    if (low == "/invade song record") return Command::record;
    if (low == "/invade song default") return Command::default_song;
    if (low.rfind("/invade ", 0) == 0) return Command::bad;
    return std::nullopt;
}

}  // namespace CoopInvasion
