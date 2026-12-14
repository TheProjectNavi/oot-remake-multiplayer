// SPDX-License-Identifier: GPL-3.0-or-later
// Row 407 (owner, rc8c: "game hitches every couple seconds"): the puppet pack's manifests read once, not at every ask.
//
// The owner's kit's coop_puppet.json is 16 MB (the Character Select characters, their variants and sound lists).
// CoopPuppetConfig read every mod's coop_puppet.json from disk at EVERY call (PackManifests, a byte-at-a-time
// istreambuf_iterator copy), and the game's present thread asked every 600 frames: PickGuardFrame's
// KnownCharacterFiles (row 519 replaced it with OwnCharacterFiles, which reads no manifest; then HasPack: one whole read, PackCharacterFiles: a second, then a parse of all 16 MB) and, in a
// session, the others' picks' CharacterFiles (a third). owner-rc8 game-out-A.txt: one "coop: frame: ... the slowest
// 235.9-282.0 ms, site 2" line every other 5 s window, the guest's Presentation Thread holding its core ~240 ms
// ("vcores: ... given by Presentation Thread ..., which held it 241.8 ms") and "vk: status: 600 frames, the slowest
// 249.4 ms" in every 10 s window; the runs with the small test pack (2-3k files) had none.
//
// Cache: a manifest is read whole once, and again only when its file's size or write time changes (a pack made
// again while the game runs); asking costs a listing of the title folder and one look at each manifest's file.
// A text is never freed while the process runs, so the views handed out stay valid on every thread (a pack
// remade mid-run keeps its old text too: a few, at most, in a run).
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace CoopManifestCache {

class Cache {
public:
    // Every `<title>/<mod>/<file>`'s text, in the folder listing's order (as before: a mod without the file is left
    // out). Safe from any thread.
    std::vector<std::string_view> Texts(const std::filesystem::path& title, std::string_view file = "coop_puppet.json") {
        std::vector<std::string_view> out;
        std::error_code ec;
        std::lock_guard lock(mutex_);
        for (std::filesystem::directory_iterator it(title, ec), end; !ec && it != end; it.increment(ec)) {
            const std::filesystem::path path = it->path() / std::filesystem::path(std::string(file));
            std::error_code fec;
            const auto size = std::filesystem::file_size(path, fec);
            if (fec) continue;
            const auto time = std::filesystem::last_write_time(path, fec);
            if (fec) continue;
            ManifestFile& e = entries_[path.generic_string()];
            if (e.text == nullptr || e.size != size || e.time != time) {
                auto text = std::make_unique<std::string>();
                if (!ReadWhole(path, size, *text)) continue;   // (gone or denied between the look and the read)
                e.size = size;
                e.time = time;
                e.text = text.get();
                kept_.push_back(std::move(text));
                ++reads_;
            }
            out.emplace_back(*e.text);
        }
        return out;
    }
    // How many whole reads were made (tests; a log line).
    int Reads() const {
        std::lock_guard lock(mutex_);
        return reads_;
    }

private:
    static bool ReadWhole(const std::filesystem::path& path, std::uintmax_t size, std::string& out) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        out.resize(static_cast<std::size_t>(size));
        in.read(out.data(), static_cast<std::streamsize>(out.size()));
        out.resize(static_cast<std::size_t>(in.gcount()));   // (a file cut short since its size was read)
        return true;
    }
    struct ManifestFile {
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time{};
        const std::string* text = nullptr;
    };
    mutable std::mutex mutex_;
    std::map<std::string, ManifestFile> entries_;
    std::vector<std::unique_ptr<std::string>> kept_;   // (never freed: the views stay valid)
    int reads_ = 0;
};

// A memo of a pure function of a manifest text, keyed by the text's address (Cache's texts never move or go).
template <class T>
class PerText {
public:
    template <class Make>
    const T& Get(std::string_view text, Make make) {
        std::lock_guard lock(mutex_);
        const auto key = std::make_pair(static_cast<const void*>(text.data()), text.size());
        auto it = memo_.find(key);
        if (it == memo_.end()) it = memo_.emplace(key, make(text)).first;
        return it->second;
    }

private:
    std::mutex mutex_;
    std::map<std::pair<const void*, std::size_t>, T> memo_;
};

inline std::string Lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// The regular files' names in `folder`, lower case (Windows' names ignore case, as is_regular_file did): one listing
// in place of one look per name asked.
inline std::set<std::string> FileNames(const std::filesystem::path& folder) {
    std::set<std::string> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fec;
        if (it->is_regular_file(fec)) out.insert(Lower(it->path().filename().string()));
    }
    return out;
}

}  // namespace CoopManifestCache
