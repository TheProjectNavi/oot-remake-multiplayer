// SPDX-License-Identifier: GPL-3.0-or-later
// Squadala!'s Discord status in a Longshot 4 build (design-longshot4-install I5): "Playing Squadala!" with the module's
// line ("Solo", "Co-op: 3 players"), sent by the module itself through the local IPC of a Discord client on this PC.
// Longshot 4's own status (its system mod system/discord, Longshot's application) is never looked at in our build
// (patches-v4 0021, api/src/system.rs switched_off): one game, one status, always ours.
//
// The transport is Longshot v3.2.0's host/discord_rpc.c as our patch 0026 left it, moved into the module (v4 has no
// host/discord_rpc.c): one thread of ours owns the connection; it connects to the first discord-ipc-0..9 that answers
// a handshake, writes the activity again every 60 s (the keep-alive) and at once when the line or the settings change,
// reads and drops every answer (a Ping is echoed as a Pong), and on a broken connection tries again 15 s later.
// Discord clears the status itself when the pipe closes (the game ends, or Stop). The protocol is Discord's documented
// IPC (discord-rpc's rpc_connection.h): a frame is <opcode u32 LE><length u32 LE><JSON>; Handshake 0, Frame 1, Close 2,
// Ping 3, Pong 4. The activity's JSON is hos_discord_activity.h's, the same words as 0.13.6.
//
// Its settings are coop.ini's (CoopFiles::CoopIni, read again every 15 s; the design's answer to 0.13.6's
// longshot_options.ini lines, which v4 has no more): discord_status = 0 turns it off (default on); discord_details=,
// discord_state=, discord_image=, discord_large_text= each replace one word as in 0.13.6. With none set: the first
// line "Squadala! v<release>", the second the module's line, no art (Discord then shows the application's icon, the
// Squadala logo), the hover text "Squadala!".
//
// This file and coop_discord_rpc.cpp: what has no I/O (settings, frames, the activity), driven by the tests.
// coop_discord_rpc_os.cpp: the pipe / socket and the thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "hos_discord_activity.h"

namespace CoopDiscordRpc {

// The Squadala! application on Discord (its name above the status and its icon). The kit's discord_status.py APP_ID.
inline constexpr const char* kAppId = "1571195256312168579";   // (Navi: Navi's own application, "Playing Navi"; Squadala!'s was 1571917068994089063)
// The words where none are set.
inline constexpr const char* kName = "Squadala!";
// No art: Discord shows the application's icon (the app has no Rich Presence art; 0.13.6's discord_image=none).
inline constexpr const char* kNoArt = "none";

enum Op : std::uint32_t { kHandshake = 0, kFrame = 1, kClose = 2, kPing = 3, kPong = 4 };

// How often: the activity again (the keep-alive), a connection tried again, coop.ini read again, the module's line looked at.
inline constexpr std::uint64_t kSendEveryMs = 60000;
inline constexpr std::uint64_t kRetryEveryMs = 15000;
inline constexpr std::uint64_t kReadSettingsEveryMs = 15000;
inline constexpr std::uint64_t kLookEveryMs = 5000;
// The most of one answer kept (the rest is read and dropped), and the longest frame taken at all (more: broken).
inline constexpr std::size_t kAnswerCap = 8192;
inline constexpr std::uint32_t kFrameMax = 1u << 20;

// coop.ini's Discord lines.
struct Settings {
    bool on = true;              // discord_status (0 / false / off / no: off)
    HosDiscordWords words{};     // each "" when coop.ini has no usable line for it
    bool operator==(const Settings& o) const;
};
// From coop.ini's text: the last usable line of each key; a line Discord would refuse (hos_discord_valid_text /
// hos_discord_valid_image) is not taken.
Settings ReadSettings(std::string_view coop_ini);

// The SET_ACTIVITY frame's JSON: `title` the first line where discord_details= is not set ("Squadala! v0.14.0"),
// `module_line` the second ("" none: discord_state=, else "Squadala!"), `started` the start of play (Unix seconds).
// Always whole JSON (a fall back to the plain words when a word could not fit, which the checks above rule out).
std::string ActivityJson(const Settings& s, std::string_view title, std::string_view module_line, long long started,
                         unsigned nonce, unsigned long pid);
// The handshake's JSON for an application id.
std::string HandshakeJson(std::string_view app_id);

// One frame's bytes.
std::string EncodeFrame(std::uint32_t op, std::string_view json);

// Frames out of the bytes as they come (a frame may come in pieces, or several in one read).
class FrameReader {
public:
    struct Frame {
        std::uint32_t op = 0;
        std::string json;   // at most kAnswerCap bytes of it
    };
    // The bytes read; false when the stream is broken (a frame longer than kFrameMax).
    bool Feed(std::string_view bytes);
    // The next whole frame, oldest first.
    std::optional<Frame> Next();

private:
    std::string buf_;   // (bytes not yet taken as a whole frame)
    bool broken_ = false;
};

// What the thread does next, from what it knows (pure: the tests drive it).
struct Clock {
    std::uint64_t now = 0;
    bool connected = false;
    std::uint64_t retry_at = 0;   // the next connection try
    std::uint64_t send_at = 0;    // the next keep-alive
    bool changed = false;         // the line or the settings changed since the last send
};
enum class Step { kIdle, kConnect, kSend };
Step Next(const Settings& s, const Clock& c);

// Whether this process is a Longshot 4 game: its program's file name is longshot-game.exe / longshot-game (v4
// builder/crates/build-compile game_exe_name, exe_resources_tests.rs:81-82; case ignored). Only there the module sends
// the status: a v3 game (longshot.exe) sends Squadala!'s own through patch 0026's host/discord_rpc.c, and two senders
// in one game would fight over it.
bool IsLongshot4Game(std::string_view exe_file_name);

// The module's side (coop_discord_rpc_os.cpp): the thread, started once the module is on (hos_coop_start) and
// stopped and joined before the module is unloaded (hos_coop_stop); nothing in a game that is not Longshot 4's
// (IsLongshot4Game of this process's program). `line` gives the module's second line ("" none).
using LineFn = std::string (*)();
void Start(LineFn line);
void Stop();

}  // namespace CoopDiscordRpc
