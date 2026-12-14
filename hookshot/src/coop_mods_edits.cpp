// SPDX-License-Identifier: GPL-3.0-or-later
// The Mods page's edits through the Squadala window (coop_mods_edits.h).
#include "coop_mods_edits.h"

#include "coop_ui_ipc_codec.h"

namespace CoopModsEdits {

namespace {

std::string IdArray(const std::vector<std::string>& ids) {
    std::string s = "[";
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i) s += ",";
        s += CoopUiIpc::JsonString(ids[i]);
    }
    return s + "]";
}

}  // namespace

std::uint64_t Edits::Add(std::string json_tail, std::vector<std::string> ids, bool watch) {
    std::lock_guard<std::mutex> lock(mutex_);
    Request r;
    r.seq = next_++;
    if (watch) watched_.emplace(r.seq, std::nullopt);   // (before any answer can come)
    r.json = std::move(json_tail);
    r.ids = std::move(ids);
    requests_.push_back(std::move(r));
    return requests_.back().seq;
}

std::uint64_t Edits::SetMods(const std::vector<std::pair<std::string, bool>>& mods, bool watch) {
    std::string s = ",\"mods\":[";
    std::vector<std::string> ids;
    for (std::size_t i = 0; i < mods.size(); ++i) {
        if (i) s += ",";
        s += "{\"id\":" + CoopUiIpc::JsonString(mods[i].first) + ",\"on\":" + (mods[i].second ? "true" : "false") + "}";
        ids.push_back(mods[i].first);
    }
    return Add("{\"t\":\"mods_set\"" + std::string("\x01") + s + "]}", std::move(ids), watch);
}

std::uint64_t Edits::Move(const std::string& id, const std::string& to) {
    return Add("{\"t\":\"mods_move\"\x01,\"id\":" + CoopUiIpc::JsonString(id) + ",\"to\":" + CoopUiIpc::JsonString(to) +
                   "}",
               {id, to});
}

std::uint64_t Edits::OriginalOn(const std::vector<std::string>& own) {
    return Add("{\"t\":\"mods_set\"\x01,\"original\":\"on\",\"own\":" + IdArray(own) + "}", {});
}

void Edits::Done(std::vector<Request>::iterator it, bool ok, std::string why, std::vector<std::string> skipped) {
    Result r;
    r.seq = it->seq;
    r.ok = ok;
    r.why = std::move(why);
    r.skipped = std::move(skipped);
    r.ids = std::move(it->ids);
    if (ok) changed_ = true;
    if (const auto w = watched_.find(r.seq); w != watched_.end()) w->second = r;   // (Watch: kept for TakeWatched)
    results_.push_back(std::move(r));
    requests_.erase(it);
}

std::vector<std::string> Edits::TakeJson(bool caps_mods, std::uint64_t now_ms) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    for (auto it = requests_.begin(); it != requests_.end();) {
        if (it->sent) {
            ++it;
            continue;
        }
        if (!caps_mods) {
            Done(it, false, kOldWindow, {});   // (erases it: the next one is at the same place)
            continue;
        }
        // (the seq goes in where the mark is: after "t", as every message of the pipe starts)
        std::string json = it->json;
        const auto mark = json.find('\x01');
        if (mark != std::string::npos) json.replace(mark, 1, ",\"seq\":" + std::to_string(it->seq));
        out.push_back(std::move(json));
        it->sent = true;
        it->sent_ms = now_ms;
        ++it;
    }
    return out;
}

void Edits::Expire(std::uint64_t now_ms) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = requests_.begin(); it != requests_.end();) {
        if (!it->sent && it->seen_ms == 0) it->seen_ms = now_ms == 0 ? 1 : now_ms;   // (waits for a window: counted too)
        const std::uint64_t from = it->sent ? it->sent_ms : it->seen_ms;
        if (now_ms > from && now_ms - from >= kAnswerMs) {
            Done(it, false, kNoAnswer, {});
        } else {
            ++it;
        }
    }
}

void Edits::Answer(std::uint64_t seq, bool ok, std::string why, std::vector<std::string> skipped) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = requests_.begin(); it != requests_.end(); ++it) {
        if (it->seq == seq && it->sent) {
            Done(it, ok, std::move(why), std::move(skipped));
            return;
        }
    }
    // (an answer to nothing we wait for: a late one after "no answer"; the page re-reads the file anyway)
    if (ok) changed_ = true;
}

void Edits::Changed() {
    std::lock_guard<std::mutex> lock(mutex_);
    changed_ = true;
}

void Edits::SetCaps(bool caps_mods) {
    std::lock_guard<std::mutex> lock(mutex_);
    caps_ = caps_mods;
}

std::vector<Result> Edits::TakeResults() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Result> out;
    out.swap(results_);
    return out;
}

std::optional<Result> Edits::TakeWatched(std::uint64_t seq) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto w = watched_.find(seq);
    if (w == watched_.end() || !w->second) return std::nullopt;
    std::optional<Result> r = std::move(w->second);
    watched_.erase(w);
    return r;
}

bool Edits::TakeChanged() {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool c = changed_;
    changed_ = false;
    return c;
}

bool Edits::Pending(std::string_view id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& r : requests_)
        for (const auto& i : r.ids)
            if (i == id) return true;
    return false;
}

bool Edits::CapsMods() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return caps_;
}

Edits& Global() {
    static Edits edits;
    return edits;
}

}  // namespace CoopModsEdits
