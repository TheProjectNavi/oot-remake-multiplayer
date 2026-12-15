// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Invasion: play a song and go into another player's world as its enemy (Navi's INVASION.md).
//
// This file is the rules without a game or a network (tests in Navi/tests/module/invasion_test.cpp):
// - SongReader: the notes our Link plays, and whether they end in the invasion song. The song is none of the game's
//   own songs and holds none of them, so playing it never sets off one of the game's (CheckSong).
// - InvaderLook: the look an invader wears (near black, red trims and eyes: the possessed enemies' colours,
//   coop_possess.h). It goes out as our own Customize Link look (PLAYER_LOOK), so every game sees it, also a game
//   without Navi.
// - Trip: one invasion from the invader's side: to the title, a world from the relay's list, invading, home again.
// - Victim: what the invaded world's games say and do about an invader.
//
// The game side is coop_invasion_game.* (chat, events, values) and hookshot/src/coop_pause.cpp (the trip's steps).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CoopInvasion {

// The ocarina's five notes.
enum class Note : std::uint8_t { a, down, right, left, up };
using Song = std::vector<Note>;

// The note an Ocarina note sound is (coop_ocarina_sound.h NoteOf: 4 the low D, 7 F, 11 A, 13 B, 16 the high D), as
// the original game's buttons name it: L is A, R C-Down, Y C-Right, X C-Left, A C-Up. Nothing for another sound.
std::optional<Note> NoteOfOcarina(std::uint8_t sound);

// "A D R L U" letters (any case, spaces between optional) to notes; nothing for another letter.
std::optional<Song> SongOf(std::string_view letters);
std::string LettersOf(const Song& song);

// The game's own songs (the twelve and nothing else; the scarecrow's is each player's own).
const std::vector<std::pair<std::string, Song>>& GameSongs();
// Why `song` cannot be the invasion song ("" when it can): shorter than 5 or longer than kMaxSongNotes notes, or it
// holds one of the game's songs (the game would play that one first).
inline constexpr std::size_t kMaxSongNotes = 12;
std::string CheckSong(const Song& song);

// The invasion song: Up, Left, Down, Up, Left, Down ("ULDULD").
const Song& InvasionSong();

// The notes as they are played; true once when the last ones are the song (then it starts again from nothing).
class SongReader {
public:
    explicit SongReader(Song song = InvasionSong()) : song_(std::move(song)) {}
    bool Play(Note note);
    // The ocarina was put away: the notes so far no longer count.
    void Reset() { notes_.clear(); }

private:
    Song song_;
    std::vector<Note> notes_;
};

// A song as this game's Ocarina buttons, "A X R A X R" (NoteOfOcarina the other way: a L, down R, right Y, left X,
// up A).
std::string ButtonsOf(const Song& song);

// The /invade chat commands (INVASION.md): which one a line is, or nothing (chat). `bad`: "/invade <something else>",
// answered with the command's help.
enum class Command : std::uint8_t { start, stop, song, record, default_song, bad };
std::optional<Command> ParseCommand(std::string_view text);

// The player's own invasion song, learnt from the Ocarina (INVASION.md, "Your own song"): /invade song record, then
// the notes played until the Ocarina is put away become the song, if CheckSong takes them. The notes are the buttons
// pressed (a bent note is its button's), so the song is played again the same way it was played. Not thread safe.
class SongBook {
public:
    explicit SongBook(Song song = InvasionSong()) : song_(song), reader_(std::move(song)) {}
    struct Heard {
        bool played = false;             // the invasion song was played: start an invasion
        std::optional<Song> learnt;      // a new song, to save
        std::vector<std::string> lines;  // for the chat
    };
    // The next notes, until the Ocarina is put away, become the song.
    Heard Record();
    // The song given (the settings', at start, or the default).
    void Use(Song song);
    Heard Note(CoopInvasion::Note note);
    // The Ocarina was put away.
    Heard Away();
    const Song& Current() const { return song_; }
    bool Recording() const { return recording_; }

private:
    Song song_;
    SongReader reader_;
    bool recording_ = false;
    Song taken_;
};

// The invader's look: (CoopLook part number, 0xRRGGBB) pairs, every Link part (hookshot/src/coop_look.h).
std::vector<std::pair<std::uint8_t, std::uint32_t>> InvaderLook();

inline constexpr std::uint64_t kInvasionMs = 10 * 60 * 1000;   // an invasion ends after this
inline constexpr std::uint64_t kFindMs = 60 * 1000;             // no world joined by then: home again
inline constexpr std::uint64_t kTitleMs = 30 * 1000;            // the way to (or back to) the title, at most

// A room on the relay's public list, as the game browser heard it (hookshot/src/coop_room_list.h).
struct RoomSeen {
    std::string room;    // its name on the relay: what Join takes
    std::string shown;   // the name shown; a world that allows invaders starts it with "[Invade] "
    int players = 0, max = 0, protocol = 0;
};
inline constexpr std::string_view kInvadePrefix = "[Invade] ";   // coop::protocol::kInvadersListingPrefix
// The rooms that can be invaded from here: listed as allowing invaders, our version, room for one more, not our own
// room and not one already tried this trip.
std::vector<RoomSeen> Invadable(const std::vector<RoomSeen>& rooms, int my_protocol, const std::string& own_room,
                                const std::vector<std::string>& tried = {});

// One invasion from the invader's side, from the song to the way home (INVASION.md, "The trip"). It never joins
// with a save loaded: first back to the title, so the world's progress never reaches our own save (the host's save
// loads from the title as for any join, into co-op's own save folder); and back to the title after, to load ours.
class Trip {
public:
    enum class Step : std::uint8_t { idle, to_title, finding, joining, invading, going_home };
    enum class End : std::uint8_t { none, won, lost, timed_out, host_left, no_world, called_off };

    struct In {
        std::uint64_t now_ms = 0;
        bool start = false;                  // the invasion song, or /invade
        bool stop = false;                   // /invade stop
        bool at_title = false;               // the title's menu is up (no file loaded)
        bool hosting = false;                // we host a world now
        bool in_session = false;             // we are in someone's game (not through this trip)
        std::optional<std::vector<RoomSeen>> rooms;   // the list heard; nothing: not yet
        int my_protocol = 0;
        std::string own_room;
        bool connected = false;              // the join reached the world
        bool failed = false;                 // the join was refused or failed
        bool host_down = false;              // the world's host fell to us (PvP)
        bool we_down = false;                // we fell
        bool host_here = true;               // the world's host is still in it
        std::uint64_t random = 0;            // picks the room
    };
    struct Out {
        bool to_title = false;               // go back to the title now
        bool want_rooms = false;             // ask the relay's list while this is set
        std::optional<std::string> join;     // join this room with its invader password
        bool leave = false;                  // leave the world
        bool look_on = false, look_off = false;    // the invader's look / our own again
        std::optional<bool> share;           // the "invader" value: invading or not
        End end = End::none;
        std::vector<std::string> lines;
    };

    Out Advance(const In& in);
    Step Now() const { return step_; }
    const std::string& Room() const { return room_; }

private:
    void Home(Out& out, End end, std::string line);
    Step step_ = Step::idle;
    std::uint64_t since_ms_ = 0;
    std::string room_;
    std::vector<std::string> tried_;
};

// The invaded world's side: who invades it, and what to say. One invader at a time.
class Victim {
public:
    // A player's invasion value (Navi's mod value "invader": 1 = invading): heard or gone. Lines for the chat.
    std::vector<std::string> Heard(std::uint8_t player, const std::string& name, bool invading);
    // Whether player `number` is the invader now: PvP with them is on whatever /pvp says, and the world takes no
    // progress from them (no flags, items or saves).
    bool IsInvader(std::uint8_t number) const { return number != 0 && number == invader_; }
    // The world takes an invader only while the host allows it and none is here.
    bool Admits(bool host_allows) const { return host_allows && invader_ == 0; }
    std::uint8_t Invader() const { return invader_; }

private:
    std::uint8_t invader_ = 0;
};

// Navi's mod value "invader" (Navi RPG's mod id, mod API 4): version 1, then 1 = invading, 0 = not.
std::vector<std::uint8_t> InvaderValue(bool invading);
std::optional<bool> ReadInvaderValue(const std::vector<std::uint8_t>& value);

}  // namespace CoopInvasion
