// SPDX-License-Identifier: GPL-3.0-or-later
// Squadala!'s Discord status in a Longshot 4 build (hookshot/src/coop_discord_rpc.h, design-longshot4-install I5):
// coop.ini's settings, the frames on the wire both ways, the activity's words, when the thread connects and sends,
// and which game sends it.
#include <doctest/doctest.h>

#include <string>

#include "coop_discord_rpc.h"

namespace R = CoopDiscordRpc;

namespace {
std::string Pid42(const R::Settings& s, const char* line) {
    return R::ActivityJson(s, "Squadala! v0.14.0", line, 1765000000LL, 3, 42);
}
}  // namespace

TEST_CASE("Discord rpc: with no coop.ini lines: on, Squadala! v<release>, the module's line, no art") {
    const R::Settings s = R::ReadSettings("");
    CHECK(s.on);
    CHECK(Pid42(s, "Solo") ==
          "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"3\",\"args\":{\"pid\":42,\"activity\":{\"details\":\"Squadala! "
          "v0.14.0\",\"state\":\"Solo\",\"timestamps\":{\"start\":1765000000}}}}");
    // (no module line: the second line is the name, as 0.13.6's kit default)
    CHECK(Pid42(s, "").find("\"state\":\"Squadala!\"") != std::string::npos);
    // (no art at all: Discord shows the Squadala! application's icon)
    CHECK(Pid42(s, "Solo").find("large_image") == std::string::npos);
}

TEST_CASE("Discord rpc: coop.ini discord_status turns it off, any other value or none keeps it on") {
    CHECK_FALSE(R::ReadSettings("discord_status = 0\n").on);
    CHECK_FALSE(R::ReadSettings("name = A\r\ndiscord_status = off\r\n").on);
    CHECK_FALSE(R::ReadSettings("discord_status = FALSE\n").on);
    CHECK(R::ReadSettings("discord_status = 1\n").on);
    CHECK(R::ReadSettings("# discord_status = 0\n").on);
    CHECK(R::ReadSettings("discord_status = 0\ndiscord_status = 1\n").on);   // (the last line counts)
}

TEST_CASE("Discord rpc: coop.ini's words replace one word each, the module's line still comes first") {
    const R::Settings s = R::ReadSettings(
        "discord_details = My game\ndiscord_state = Chilling\ndiscord_image = my_art\ndiscord_large_text = Hover\n");
    const std::string a = Pid42(s, "Co-op: 3 players");
    CHECK(a.find("\"details\":\"My game\"") != std::string::npos);
    CHECK(a.find("\"state\":\"Co-op: 3 players\"") != std::string::npos);
    CHECK(a.find("\"large_image\":\"my_art\",\"large_text\":\"Hover\"") != std::string::npos);
    CHECK(Pid42(s, "").find("\"state\":\"Chilling\"") != std::string::npos);
}

TEST_CASE("Discord rpc: a word Discord would refuse is not taken, and never breaks the JSON") {
    const R::Settings s = R::ReadSettings("discord_details = x\ndiscord_image = no spaces allowed\n"
                                          "discord_state = " + std::string(200, 'a') + "\n");
    CHECK(s.words.details[0] == '\0');   // (one character: Discord refuses it)
    CHECK(s.words.image[0] == '\0');
    CHECK(s.words.state[0] == '\0');
    const std::string a = Pid42(s, "line with \"quotes\" and \\");
    CHECK(a.find("\"state\":\"line with \\\"quotes\\\" and \\\\\"") != std::string::npos);
    CHECK(Pid42(s, "\x01").find("\"state\":\"Squadala!\"") != std::string::npos);   // (a control character: no line)
}

TEST_CASE("Discord rpc: the handshake names the Squadala! application") {
    CHECK(R::HandshakeJson(R::kAppId) == "{\"v\":1,\"client_id\":\"1571195256312168579\"}");
}

TEST_CASE("Discord rpc: a frame is opcode and length, little-endian, then the JSON") {
    const std::string f = R::EncodeFrame(R::kFrame, "{}");
    CHECK(f == std::string("\x01\x00\x00\x00\x02\x00\x00\x00{}", 10));
    const std::string big = R::EncodeFrame(R::kPong, std::string(0x0102, 'x'));
    CHECK(static_cast<unsigned char>(big[0]) == 4);
    CHECK(static_cast<unsigned char>(big[4]) == 0x02);
    CHECK(static_cast<unsigned char>(big[5]) == 0x01);
}

TEST_CASE("Discord rpc: frames are read whole, from pieces or several at once") {
    R::FrameReader r;
    const std::string two = R::EncodeFrame(R::kFrame, "{\"a\":1}") + R::EncodeFrame(R::kPing, "p");
    CHECK(r.Feed(two.substr(0, 5)));
    CHECK_FALSE(r.Next());
    CHECK(r.Feed(two.substr(5, 9)));
    CHECK_FALSE(r.Next());
    CHECK(r.Feed(two.substr(14)));
    auto a = r.Next();
    REQUIRE(a);
    CHECK(a->op == R::kFrame);
    CHECK(a->json == "{\"a\":1}");
    auto b = r.Next();
    REQUIRE(b);
    CHECK(b->op == R::kPing);
    CHECK(b->json == "p");
    CHECK_FALSE(r.Next());
}

TEST_CASE("Discord rpc: a long answer is kept to its cap, a frame past the limit breaks the stream") {
    R::FrameReader r;
    CHECK(r.Feed(R::EncodeFrame(R::kFrame, std::string(R::kAnswerCap + 100, 'z'))));
    auto a = r.Next();
    REQUIRE(a);
    CHECK(a->json.size() == R::kAnswerCap);
    std::string head = R::EncodeFrame(R::kFrame, "");
    head[7] = '\x7f';   // (a length of ~2 GB)
    CHECK_FALSE(r.Feed(head));
    CHECK_FALSE(r.Next());
    CHECK_FALSE(r.Feed("more"));
}

TEST_CASE("Discord rpc: connect when due, send at once after a change or each 60 s, nothing while off") {
    R::Settings on;
    R::Settings off;
    off.on = false;
    R::Clock c;
    c.now = 1000;
    CHECK(R::Next(on, c) == R::Step::kConnect);
    CHECK(R::Next(off, c) == R::Step::kIdle);
    c.retry_at = 16000;
    CHECK(R::Next(on, c) == R::Step::kIdle);   // (a failed try: again 15 s later)
    c.now = 16000;
    CHECK(R::Next(on, c) == R::Step::kConnect);
    c.connected = true, c.send_at = 76000;
    CHECK(R::Next(on, c) == R::Step::kIdle);
    c.changed = true;   // (the module's line or coop.ini changed)
    CHECK(R::Next(on, c) == R::Step::kSend);
    c.changed = false, c.now = 76000;
    CHECK(R::Next(on, c) == R::Step::kSend);   // (the keep-alive)
    CHECK(R::Next(off, c) == R::Step::kIdle);
}

TEST_CASE("Discord rpc: only a Longshot 4 game sends it (v3's host sends its own)") {
    CHECK(R::IsLongshot4Game("longshot-game.exe"));
    CHECK(R::IsLongshot4Game("Longshot-Game.EXE"));
    CHECK(R::IsLongshot4Game("longshot-game"));
    CHECK(R::IsLongshot4Game("navi-game.exe"));   // (Navi)
    CHECK(R::IsLongshot4Game("Navi-Game"));
    CHECK_FALSE(R::IsLongshot4Game("longshot.exe"));
    CHECK_FALSE(R::IsLongshot4Game("Longshot.exe"));   // (v4's builder program: no module in it)
    CHECK_FALSE(R::IsLongshot4Game(""));
}

TEST_CASE("Discord rpc: settings compare by every word") {
    CHECK(R::ReadSettings("discord_state = Aa\n") == R::ReadSettings("discord_state = Aa\n"));
    CHECK_FALSE(R::ReadSettings("discord_state = Aa\n") == R::ReadSettings("discord_state = Bb\n"));
    CHECK_FALSE(R::ReadSettings("") == R::ReadSettings("discord_status = 0\n"));
}
