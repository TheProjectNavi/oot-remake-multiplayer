// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Invasion: play a song and go into another player's world as its enemy (Navi's INVASION.md).
//
// This file is the rules without a game or a network (tests in Navi/tests/module/invasion_test.cpp):
// - SongReader: the notes our Link plays, and whether they end in the invasion song. The song is none of the game's
//   own songs and holds none of them, so playing it never sets off one of the game's (CheckSong).
// - InvaderLook: the look an invader wears (near black, red trims and eyes: the possessed enemies' colours,
//   coop_possess.h). It goes out as our own Customize Link look (PLAYER_LOOK), so every game sees it, also a game
//   without Navi.
// - Invasion: one invasion from the invader's side, from the song to the way home, and what it ends with.
// - Victim: what the invaded world's games say and do about an invader.
//
// Not here yet (INVASION.md, "Not built"): which world the song takes you to, and leaving your session for it.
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

// "A D R L U" letters (any case, spaces between optional) to notes; nothing for another letter.
std::optional<Song> SongOf(std::string_view letters);
std::string LettersOf(const Song& song);

// The game's own songs (the twelve and nothing else; the scarecrow's is each player's own).
const std::vector<std::pair<std::string, Song>>& GameSongs();
// Why `song` cannot be the invasion song ("" when it can): shorter than 5 or longer than 8 notes, or it holds one of
// the game's songs (the game would play that one first).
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

// The invader's look: (CoopLook part number, 0xRRGGBB) pairs, every Link part (hookshot/src/coop_look.h).
std::vector<std::pair<std::uint8_t, std::uint32_t>> InvaderLook();

inline constexpr std::uint64_t kInvasionMs = 10 * 60 * 1000;   // an invasion ends after this
inline constexpr std::uint64_t kJoinWaitMs = 60 * 1000;         // no world reached by then: home again

// One invasion, from the invader's side.
class Invasion {
public:
    enum class Phase : std::uint8_t { home, seeking, invading };
    enum class End : std::uint8_t { none, won, lost, timed_out, host_left, no_world, called_off };

    struct In {
        std::uint64_t now_ms = 0;
        bool song_played = false;            // the invasion song this frame
        bool call_off = false;               // the player asked to go home (/invade stop)
        bool in_world = false;               // we are in the invaded world's session now
        std::optional<bool> host_down;       // the world's host Link at 0 hearts (by PvP)
        bool we_down = false;                // our own Link at 0 hearts
        bool host_here = true;               // the world's host is still in its session
    };
    struct Out {
        bool seek = false;                   // find a world and join it now
        bool go_home = false;                // leave the world, back to our own
        bool look_on = false, look_off = false;   // wear the invader look / our own again
        End end = End::none;
        std::vector<std::string> lines;
    };

    Out Step(const In& in);
    Phase Now() const { return phase_; }

private:
    void Finish(Out& out, End end, std::string line);
    Phase phase_ = Phase::home;
    std::uint64_t since_ms_ = 0;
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
