// SPDX-License-Identifier: GPL-3.0-or-later
// (Navi) Invasion's game side (coop_invasion.h; Navi's INVASION.md): the chat command, what the session tells us
// (PvP falls), Navi's "invader" value and the invaded world's lines. The trip's steps (title, join, leave) are the
// pause menu's (hookshot/src/coop_pause.cpp), which reads and sets what is here. Any thread.
//
//   /invade          an invasion (the invasion song on the Ocarina does the same: A X R A X R, INVASION.md)
//   /invade stop     call it off, or leave the world invaded
//   /invade song     says your invasion song; /invade song record learns a new one from the Ocarina;
//                    /invade song default the default one again
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace coop::net {
class Client;
struct Event;
}  // namespace coop::net

namespace CoopInvasionGame {

inline constexpr const char* kModId = "navi";      // the value's mod id (mod data, coop_mod_data.h)
inline constexpr const char* kKey = "invader";

// A chat line: true when it was /invade (the answer comes from the trip, as chat notices).
bool OnChat(std::string_view text);
// What the player asked since the last call.
struct Asked {
    bool start = false;
    bool stop = false;
};
Asked TakeAsked();
// Our Ocarina (coop_ocarina_sound.cpp): a note button pressed (the original game's note, NoteOfOcarina), and the
// Ocarina put away. The invasion song played starts one, as /invade.
void OcarinaNote(std::uint8_t note);
void OcarinaAway();
inline constexpr const char* kSongIniKey = "invasion_song";   // the settings' song, letters (SongOf), "" the default
// At the module's start: the settings' song (letters; "" or a bad one: the default).
void UseSong(std::string_view letters);
// The song to write to the settings once after a change: its letters ("" the default). Nothing when none changed.
std::optional<std::string> TakeSongSave();
// The network thread: each event. A PvP fall (PVP_RESULT with life 0): the host's to us, or ours.
void OnEvent(const coop::net::Event& event, coop::net::Client& client);
// Since the last call: the world's host fell to us; we fell.
bool TakeHostDown();
bool TakeWeDown();
// Whether the world's host is in the session now (Navi's mod data session view).
bool HostHere();
// Our "invader" value: invading or not.
void SetInvading(bool invading);
// Each frame: the others' "invader" values, for the invaded world's lines (one invader at a time).
void Frame();
// Lines for the chat, once each (also the trip's own: Say).
void Say(std::string line);
std::vector<std::string> TakeLines();

}  // namespace CoopInvasionGame
