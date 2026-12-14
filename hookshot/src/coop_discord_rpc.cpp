// SPDX-License-Identifier: GPL-3.0-or-later
// Squadala!'s Discord status: what has no I/O (coop_discord_rpc.h).
#include "coop_discord_rpc.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "coop_title_menu.h"   // (CoopTitleMenu::IniGet: coop.ini's own reading)

namespace CoopDiscordRpc {

bool Settings::operator==(const Settings& o) const {
    return on == o.on && std::strcmp(words.image, o.words.image) == 0 &&
           std::strcmp(words.details, o.words.details) == 0 && std::strcmp(words.state, o.words.state) == 0 &&
           std::strcmp(words.large_text, o.words.large_text) == 0;
}

namespace {

bool Off(std::string v) {
    std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return v == "0" || v == "false" || v == "off" || v == "no";
}

// `value` into `out` when `valid` takes it (it then fits: every check caps it below the field's size).
template <std::size_t N>
void Take(char (&out)[N], const std::optional<std::string>& value, int (*valid)(const char*)) {
    if (!value || value->size() >= N || value->find('\0') != std::string::npos || !valid(value->c_str())) return;
    std::memcpy(out, value->c_str(), value->size() + 1);
}

}  // namespace

Settings ReadSettings(std::string_view coop_ini) {
    Settings s;
    if (const auto v = CoopTitleMenu::IniGet(coop_ini, "discord_status")) s.on = !Off(*v);
    Take(s.words.image, CoopTitleMenu::IniGet(coop_ini, "discord_image"), hos_discord_valid_image);
    Take(s.words.details, CoopTitleMenu::IniGet(coop_ini, "discord_details"), hos_discord_valid_text);
    Take(s.words.state, CoopTitleMenu::IniGet(coop_ini, "discord_state"), hos_discord_valid_text);
    Take(s.words.large_text, CoopTitleMenu::IniGet(coop_ini, "discord_large_text"), hos_discord_valid_text);
    return s;
}

std::string ActivityJson(const Settings& s, std::string_view title, std::string_view module_line, long long started,
                         unsigned nonce, unsigned long pid) {
    HosDiscordWords w = s.words;
    const auto fill = [](char* out, std::size_t cap, std::string_view v) {
        const std::string t(v);
        if (!*out && hos_discord_valid_text(t.c_str()) && t.size() < cap) std::memcpy(out, t.c_str(), t.size() + 1);
    };
    fill(w.details, sizeof w.details, title);
    fill(w.details, sizeof w.details, kName);
    fill(w.state, sizeof w.state, kName);
    fill(w.large_text, sizeof w.large_text, kName);
    if (!*w.image) std::memcpy(w.image, kNoArt, std::strlen(kNoArt) + 1);
    std::string line(module_line);
    if (!hos_discord_valid_text(line.c_str())) line.clear();   // (a line Discord would refuse: the settings' state)
    char activity[1536];
    std::string json(2048, '\0');
    if (!hos_discord_activity(activity, sizeof activity, kName, "", kNoArt, &w, line.c_str(), started) ||
        !hos_discord_set_activity(json.data(), json.size(), nonce, pid, activity)) {
        static const HosDiscordWords plain = {"none", "Squadala!", "Squadala!", "Squadala!"};
        hos_discord_activity(activity, sizeof activity, kName, "", kNoArt, &plain, "", started);
        hos_discord_set_activity(json.data(), json.size(), nonce, pid, activity);
    }
    json.resize(std::strlen(json.c_str()));
    return json;
}

std::string HandshakeJson(std::string_view app_id) {
    return "{\"v\":1,\"client_id\":\"" + std::string(app_id) + "\"}";
}

std::string EncodeFrame(std::uint32_t op, std::string_view json) {
    std::string out(8, '\0');
    const auto n = static_cast<std::uint32_t>(json.size());
    for (int i = 0; i < 4; i++) {
        out[i] = static_cast<char>((op >> (8 * i)) & 0xffu);
        out[4 + i] = static_cast<char>((n >> (8 * i)) & 0xffu);
    }
    out.append(json);
    return out;
}

namespace {
std::uint32_t Le32(const std::string& b, std::size_t at) {
    std::uint32_t v = 0;
    for (int i = 3; i >= 0; i--) v = v << 8 | static_cast<unsigned char>(b[at + static_cast<std::size_t>(i)]);
    return v;
}
}  // namespace

bool FrameReader::Feed(std::string_view bytes) {
    if (broken_) return false;
    buf_.append(bytes);
    // (a frame's head that says it is longer than any answer Discord sends: the stream is not Discord's)
    if (buf_.size() >= 8 && Le32(buf_, 4) > kFrameMax) broken_ = true;
    return !broken_;
}

std::optional<FrameReader::Frame> FrameReader::Next() {
    if (broken_ || buf_.size() < 8) return std::nullopt;
    const std::uint32_t len = Le32(buf_, 4);
    if (len > kFrameMax) {
        broken_ = true;
        return std::nullopt;
    }
    if (buf_.size() < 8u + len) return std::nullopt;
    Frame f;
    f.op = Le32(buf_, 0);
    f.json = buf_.substr(8, std::min<std::size_t>(len, kAnswerCap));
    buf_.erase(0, 8u + len);
    // (the next frame's head, already here, checked as it would have been when fed)
    if (buf_.size() >= 8 && Le32(buf_, 4) > kFrameMax) broken_ = true;
    return f;
}

bool IsLongshot4Game(std::string_view exe_file_name) {
    std::string n(exe_file_name);
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return n == "longshot-game.exe" || n == "longshot-game" || n == "navi-game.exe" || n == "navi-game";   // (Navi: its renamed game)
}

Step Next(const Settings& s, const Clock& c) {
    if (!s.on) return Step::kIdle;
    if (!c.connected) return c.now >= c.retry_at ? Step::kConnect : Step::kIdle;
    return c.changed || c.now >= c.send_at ? Step::kSend : Step::kIdle;
}

}  // namespace CoopDiscordRpc
