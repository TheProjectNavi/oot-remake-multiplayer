// SPDX-License-Identifier: GPL-3.0-or-later
//
// Trial of Courage, the module's glue (coop_rogue_module.h; design-rogue-core P0).
#include "coop_rogue_module.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "common/logging.h"
#include "coop/host/save_transfer.hpp"
#include "coop_hook.h"
#include "coop_objects.h"
#include "coop_pause_tab.h"
#include "coop_rogue_kit.h"
#include "coop_save.h"
#include "coop_teleport_game.h"
#include "coop_testinput.h"
#include "coop_title.h"

namespace CoopRogueModule {
namespace {

namespace fs = std::filesystem;
namespace save = coop::host::save;

constexpr std::uint64_t kSaveWaitMs = 6000;      // our autosave asked: the trip goes on after it, or after this
constexpr std::uint64_t kTitleWaitMs = CoopPauseTab::kToTitleMs + 10000;
constexpr std::uint64_t kPressLineMs = 20000;    // on the title this long with the run file mounted: "Press Continue"
constexpr std::uint64_t kArenaWaitMs = 30000;
constexpr int kHeartsAfterFrames = 60;           // design Not proven 4: the hearts read 60 frames after the load
constexpr const char* kDefaultArena = "BarinadeStage";   // design-rogue-core 2 (fallback order: GanondorfStage)
constexpr const char* kSaveRefusedLine =
    "Your game could not save just now: the story continues from your last save.";

enum class Step { idle, kit_saving, kit_to_title, kit_loading, kit_in, arena, back_to_title };

struct State {
    Step step = Step::idle;
    std::uint64_t t0 = 0;
    std::uint64_t until = 0;
    CoopRogue::Age age = CoopRogue::Age::child;
    std::string own_dir;
    std::string slot_dir;
    std::optional<fs::file_time_type> saved_at;
    int kit_values = 0;
    int frames = 0;
    bool said_press = false;
    std::string scene;
};

std::mutex g_mutex;
State g_state;

std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void Log(const std::string& line) { LOG_INFO(Core, "coop: rogue: {}", line); }
void Say(const std::string& line) {
    Log(line);
    CoopHook::LocalNotice("Trial of Courage: " + line);
}

std::optional<fs::file_time_type> WriteTime(const std::string& slot_dir) {
    std::error_code ec;
    const auto t = fs::last_write_time(fs::path(slot_dir) / std::string(save::kSlotFiles[0]), ec);
    if (ec) return std::nullopt;
    return t;
}

bool InGame(CoopHook::MapView& v) { return !CoopSave::TitleUp() && CoopHook::CurrentMapView(v); }

void Abort(State& s, const std::string& why) {
    Say(why);
    s = State{};
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

// ---- the commands (under g_mutex) ----

void Kit(State& s) {
    if (CoopSave::TrialOn()) return Say("a run file is in already: /trial back first");
    if (CoopSave::SessionLive()) return Say("the kit proof runs solo only (no Host/Join)");
    CoopHook::MapView v;
    if (!InGame(v)) return Say("load your story file first");
    const std::string own = CoopSave::FolderNow();
    if (own.empty()) return Say("this game has no save-folder switch: not on this version");
    if (save::is_trial_dir(own) || save::is_coop_dir(own)) return Say("not from this save folder: " + own);
    const std::string slot = CoopSave::PlayedSlotDir();
    if (slot.empty()) return Say("no saved slot to start from: save your story file once");
    s = State{};
    s.age = v.adult ? CoopRogue::Age::adult : CoopRogue::Age::child;
    s.own_dir = own;
    s.slot_dir = slot;
    s.saved_at = WriteTime(slot);
    const bool asked = CoopSave::AskOwnAutoSave();
    Log(std::string("kit: our autosave ") + (asked ? "asked" : "could not be asked") + "; story slot " + slot);
    s.step = Step::kit_saving;
    s.t0 = NowMs();
    s.until = s.t0 + kSaveWaitMs;
}

void Arena(State& s, std::string scene) {
    if (!CoopSave::TrialOn()) return Say("no run file in: /trial kit first");
    CoopHook::MapView v;
    if (!InGame(v)) return Say("the run file is not loaded yet");
    if (scene.empty()) scene = kDefaultArena;
    if (const std::string why = CoopTestInput::WarpProblem(scene, ""); !why.empty()) return Say(why);
    if (!CoopTeleport::MapChange(scene, "")) return Say("the map change cannot be asked (teleport off?)");
    s = State{};
    s.step = Step::arena;
    s.scene = scene;
    s.t0 = NowMs();
    s.until = s.t0 + kArenaWaitMs;
    Log("arena " + scene + " asked");
}

void Back(State& s) {
    if (!CoopSave::TrialOn()) return Say("no run file in: nothing to go back from");
    s = State{};
    s.step = Step::back_to_title;
    s.t0 = NowMs();
    s.until = s.t0 + kTitleWaitMs;
    if (!CoopSave::TitleUp()) CoopPauseTab::ToTitle();
    Log("back: to the title");
}

// ---- the frame steps (under g_mutex) ----

void KitSaving(State& s, std::uint64_t now) {
    const auto t = WriteTime(s.slot_dir);
    const bool saved = t && (!s.saved_at || *t != *s.saved_at);
    if (!saved && now < s.until) return;
    if (!saved) Say(kSaveRefusedLine);
    const CoopRogue::Marker m{fs::path(s.slot_dir), CoopRogue::FolderHash(s.slot_dir)};
    const fs::path marker = CoopRogue::MarkerPath(s.own_dir);
    const std::string text = CoopRogue::MarkerText(m);
    std::FILE* f = std::fopen(marker.string().c_str(), "wb");
    const bool ok = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f != nullptr) std::fclose(f);
    if (!ok || m.files.empty()) return Abort(s, "could not keep the story slot's marker in " + marker.string());
    Log("kit: story slot hashed (" + std::to_string(m.files.size()) + " files) into " + marker.string());
    CoopPauseTab::ToTitle();
    s.step = Step::kit_to_title;
    s.t0 = now;
    s.until = now + kTitleWaitMs;
}

void KitToTitle(State& s, std::uint64_t now) {
    if (!CoopSave::TitleUp()) {
        if (now > s.until) Abort(s, "the game did not go to its title: no run file made");
        return;
    }
    const auto slot = save::read_slot(s.slot_dir);
    if (!slot) return Abort(s, "the story slot could not be read: no run file made");
    int n = 0;
    const auto run = CoopRogue::KitSlot(*slot, s.age, CoopRogue::DefaultKit(), &n);
    const fs::path trial = save::trial_dir_of(s.own_dir);
    // (design REVIEW FIX: written while the trial folder is NOT mounted; mounted only after, SetTrial(true))
    const auto result = run ? save::write_trial_save(trial, *run, s.own_dir) : save::WriteResult::failed;
    if (result != save::WriteResult::written) return Abort(s, "the run file could not be written into " + trial.string());
    if (!CoopSave::SetTrial(true)) return Abort(s, "the trial folder could not be mounted: the story file stays");
    CoopTitle::LoadHostSaveOnTitle(false, true);
    s.kit_values = n;
    s.step = Step::kit_loading;
    s.t0 = now;
    Log("kit: run file written (" + std::to_string(n) + " kit values, " +
        (s.age == CoopRogue::Age::adult ? "adult" : "child") + ") into " + trial.string() + " and mounted");
}

void KitLoading(State& s, std::uint64_t now) {
    CoopHook::MapView v;
    if (InGame(v)) {
        s.step = Step::kit_in;
        s.frames = 0;
        return;
    }
    if (!s.said_press && now - s.t0 > kPressLineMs && CoopSave::TitleUp()) {
        s.said_press = true;
        Say("Press Continue to load the run file.");
    }
}

void KitIn(State& s) {
    if (++s.frames < kHeartsAfterFrames) return;
    const auto life = CoopObjects::OurLinkLife();   // (quarter hearts; nothing when no object walk saw our Link)
    std::string hearts = "unread";
    if (life) {
        char buf[32] = {};
        std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(*life) / 4.0);
        hearts = buf;
    }
    Log("run file in: " + std::to_string(s.kit_values) + " kit values, hearts " + hearts);
    s = State{};
}

void ArenaStep(State& s, std::uint64_t now) {
    CoopHook::MapView v;
    if (InGame(v) && v.scene == s.scene) {
        Log("arena " + s.scene + " age " + (v.adult ? "adult" : "child") + " in");
        s = State{};
    } else if (now > s.until) {
        Abort(s, "the arena " + s.scene + " was not reached in " + std::to_string(kArenaWaitMs / 1000) + " s");
    }
}

void BackToTitle(State& s, std::uint64_t now) {
    if (!CoopSave::TitleUp()) {
        if (now > s.until) Abort(s, "the game did not go to its title: still on the run file");
        return;
    }
    if (!CoopSave::SetTrial(false)) {
        if (now > s.until) Abort(s, "the story folder could not be mounted again: still on the run file");
        return;
    }
    const fs::path own = save::own_dir_of(fs::path(CoopSave::FolderNow()));
    const fs::path marker = CoopRogue::MarkerPath(own);
    std::string text;
    if (std::FILE* f = std::fopen(marker.string().c_str(), "rb")) {
        char buf[4096];
        std::size_t got = 0;
        while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, got);
        std::fclose(f);
    }
    if (const auto m = CoopRogue::ParseMarker(text)) {
        const auto r = CoopRogue::Compare(m->files, CoopRogue::FolderHash(m->slot_dir));
        Log("kit restored " + std::to_string(r.files) + " files, " + std::to_string(r.differ) + " differ");
        std::error_code ec;
        fs::remove(marker, ec);
    } else {
        Log("back: no marker at " + marker.string() + ": nothing to compare");
    }
    CoopTitle::LoadHostSaveOnTitle(false, true);
    s = State{};
}

}  // namespace

bool DevOn() {
    static const bool on = [] {
        const char* v = std::getenv("LICHII_COOP_TRIAL_DEV");
        const bool yes = v != nullptr && std::string_view(v) == "1";
        if (yes) LOG_INFO(Core, "coop: rogue: LICHII_COOP_TRIAL_DEV=1: /trial kit, /trial arena, /trial back");
        return yes;
    }();
    return on;
}

bool OnChat(const std::string& text) {
    if (!DevOn()) return false;
    std::string_view line = Trim(text);
    if (!line.starts_with("/trial") || (line.size() > 6 && line[6] != ' ' && line[6] != '\t')) return false;
    line = Trim(line.substr(6));
    const auto sp = line.find_first_of(" \t");
    const std::string_view cmd = line.substr(0, sp);
    const std::string arg(sp == std::string_view::npos ? std::string_view{} : Trim(line.substr(sp)));
    std::lock_guard lock(g_mutex);
    // (/trial back also while the run file waits on the title to be loaded: else nothing leaves that wait)
    if (g_state.step != Step::idle && !(cmd == "back" && g_state.step == Step::kit_loading)) {
        Say("busy with the last command");
    } else if (cmd == "kit") {
        Kit(g_state);
    } else if (cmd == "arena") {
        Arena(g_state, arg);
    } else if (cmd == "back") {
        Back(g_state);
    } else {
        Say("/trial kit | /trial arena [scene] | /trial back");
    }
    return true;
}

void Frame() {
    if (!DevOn()) return;
    std::lock_guard lock(g_mutex);
    const std::uint64_t now = NowMs();
    switch (g_state.step) {
    case Step::idle: return;
    case Step::kit_saving: return KitSaving(g_state, now);
    case Step::kit_to_title: return KitToTitle(g_state, now);
    case Step::kit_loading: return KitLoading(g_state, now);
    case Step::kit_in: return KitIn(g_state);
    case Step::arena: return ArenaStep(g_state, now);
    case Step::back_to_title: return BackToTitle(g_state, now);
    }
}

}  // namespace CoopRogueModule
