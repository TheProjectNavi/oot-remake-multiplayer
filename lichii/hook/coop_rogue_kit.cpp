// SPDX-License-Identifier: GPL-3.0-or-later
//
// Trial of Courage, the run kit (coop_rogue_kit.h).
#include "coop_rogue_kit.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <set>

#include "coop/host/flags.hpp"

namespace CoopRogue {
namespace {

namespace save = coop::host::save;
using coop::host::ItemFlag;
using coop::host::ItemRule;
using coop::host::flag_hash;
using coop::protocol::FlagKind;

// The item's name without "IsGet." / "PouchData." and ".StockNum": the IsGet flag and the pouch count of one item
// have the same base.
std::string_view Base(std::string_view name) {
    for (const std::string_view head : {"IsGet.", "PouchData."}) {
        if (name.starts_with(head)) name.remove_prefix(head.size());
    }
    if (name.ends_with(".StockNum")) name.remove_suffix(std::string_view(".StockNum").size());
    return name;
}

// Bases whose pouch count is a mirror item (the trade sequences: handing one over takes it, game_items.cpp R::mirror).
const std::set<std::string_view>& MirrorBases() {
    static const std::set<std::string_view> bases = [] {
        std::set<std::string_view> out;
        for (const ItemFlag& f : coop::host::item_flags()) {
            if (f.rule == ItemRule::mirror) out.insert(Base(f.name));
        }
        return out;
    }();
    return bases;
}

bool Has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

KitRow Row(const char* name, std::uint32_t value) { return {flag_hash(name), value}; }

// The rows both ages share: hearts, magic, clothes.
void Common(std::vector<KitRow>& rows) {
    rows.push_back(Row("PlayerStatus.MaxLife", 12));
    rows.push_back(Row("PlayerStatus.Life", 12));
    rows.push_back(Row("PlayerStatus.MPMax", 0));
    rows.push_back(Row("PlayerStatus.MP", 0));
    for (const char* item : {"Obj_Armor_Child_Normal", "Armor_Adult_Normal", "Item_NormalBoot"}) {
        rows.push_back(Row((std::string("IsGet.") + item).c_str(), 1));
        rows.push_back(Row((std::string("PouchData.") + item + ".StockNum").c_str(), 1));
    }
}

void Owned(std::vector<KitRow>& rows, const char* item) {
    rows.push_back(Row((std::string("IsGet.") + item).c_str(), 1));
    rows.push_back(Row((std::string("PouchData.") + item + ".StockNum").c_str(), 1));
}

}  // namespace

KitTable DefaultKit() {
    KitTable t;
    Owned(t.child, "Weapon_Sword_Kokiri");
    Owned(t.child, "Weapon_Shield_Deku");
    Common(t.child);
    Owned(t.adult, "Weapon_Sword_Master");
    Owned(t.adult, "Weapon_Shield_Hylian");
    Common(t.adult);
    return t;
}

bool KitScope(const ItemFlag& f) {
    const std::string_view n = f.name;
    if (n.starts_with("DungeonInfo.") || n.starts_with("MiniGame_")) return false;   // maps, keys, floors; prizes
    if (f.rule == ItemRule::bits || f.rule == ItemRule::count) return false;         // floors, keys, tokens, pieces
    for (const std::string_view story : {"Melody_", "Medal_", "Item_Stone_", "Token_", "Heart_Piece", "ZeldaLetter",
                                         "Bottle_Letter"}) {
        if (Has(n, story)) return false;
    }
    return MirrorBases().count(Base(n)) == 0;   // the trade and quest items
}

std::uint32_t NotOwned(const ItemFlag& f) {
    static const std::uint32_t empty = flag_hash("Empty");   // a bottle with nothing in it (save_transfer row328_start)
    if (f.kind == FlagKind::uint32 && f.name.ends_with(".BottleItem")) return empty;
    return 0;
}

std::vector<save::OwnValue> KitValues(Age age, const KitTable& table) {
    const auto& rows = table.of(age);
    std::vector<save::OwnValue> out;
    for (const ItemFlag& f : coop::host::item_flags()) {
        if (!KitScope(f)) continue;
        const auto row = std::find_if(rows.begin(), rows.end(), [&](const KitRow& r) { return r.hash == f.hash; });
        out.push_back({f.hash, row != rows.end() ? row->value : NotOwned(f)});
    }
    return out;
}

std::vector<std::uint8_t> kit(std::span<const std::uint8_t> progress, Age age, const KitTable& table, int* written) {
    std::vector<std::uint8_t> out(progress.begin(), progress.end());
    const auto values = KitValues(age, table);
    const int n = save::put_values(out, values);
    if (written != nullptr) *written = n;
    return out;
}

std::optional<save::SaveSlot> KitSlot(const save::SaveSlot& slot, Age age, const KitTable& table, int* written) {
    save::SaveSlot out = slot;
    for (auto& f : out.files) {
        if (f.name != save::kSlotFiles[0]) continue;
        f.bytes = kit(f.bytes, age, table, written);
        return out;
    }
    return std::nullopt;
}

std::uint64_t Fnv1a64(std::string_view name, std::span<const std::uint8_t> bytes) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto step = [&h](std::uint8_t b) {
        h ^= b;
        h *= 0x100000001b3ull;
    };
    for (const char c : name) step(static_cast<std::uint8_t>(c));
    step(0);   // (the name and the bytes apart: "ab"+"c" is not "a"+"bc")
    for (const std::uint8_t b : bytes) step(b);
    return h;
}

std::vector<FileHash> FolderHash(const std::filesystem::path& slot_dir) {
    std::vector<FileHash> out;
    for (const std::string_view name : save::kSlotFiles) {
        const auto path = slot_dir / std::string(name);
        std::FILE* f = std::fopen(path.string().c_str(), "rb");
        if (f == nullptr) continue;
        std::vector<std::uint8_t> bytes;
        std::uint8_t buf[65536];
        std::size_t got = 0;
        while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) bytes.insert(bytes.end(), buf, buf + got);
        std::fclose(f);
        out.push_back({std::string(name), Fnv1a64(name, bytes)});
    }
    return out;
}

std::string MarkerText(const Marker& m) {
    std::string out = "trial-run 1\nslot " + m.slot_dir.string() + "\n";
    for (const auto& f : m.files) {
        char hex[17] = {};
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(f.hash));
        out += "file " + f.name + " " + hex + "\n";
    }
    return out;
}

std::optional<Marker> ParseMarker(std::string_view text) {
    Marker m;
    bool head = false, slot = false;
    while (!text.empty()) {
        const auto nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (!head) {
            if (line != "trial-run 1") return std::nullopt;
            head = true;
        } else if (line.starts_with("slot ")) {
            if (slot) return std::nullopt;
            m.slot_dir = std::filesystem::path(std::string(line.substr(5)));
            slot = !m.slot_dir.empty();
        } else if (line.starts_with("file ")) {
            line.remove_prefix(5);
            const auto sp = line.find(' ');
            if (sp == std::string_view::npos) return std::nullopt;
            const std::string_view name = line.substr(0, sp), hex = line.substr(sp + 1);
            if (!save::slot_file(name) || hex.size() != 16) return std::nullopt;
            std::uint64_t h = 0;
            const auto r = std::from_chars(hex.data(), hex.data() + hex.size(), h, 16);
            if (r.ec != std::errc() || r.ptr != hex.data() + hex.size()) return std::nullopt;
            m.files.push_back({std::string(name), h});
        } else {
            return std::nullopt;
        }
    }
    if (!head || !slot) return std::nullopt;
    return m;
}

std::filesystem::path MarkerPath(const std::filesystem::path& own_dir) {
    std::filesystem::path p = save::own_dir_of(own_dir);
    const std::string name = p.filename().string();
    return p.parent_path() / (name + "-trial-run.txt");
}

Restored Compare(const std::vector<FileHash>& before, const std::vector<FileHash>& now) {
    Restored r;
    r.files = static_cast<int>(before.size());
    for (const auto& b : before) {
        const auto it = std::find_if(now.begin(), now.end(), [&](const FileHash& n) { return n.name == b.name; });
        if (it == now.end() || it->hash != b.hash) ++r.differ;
    }
    for (const auto& n : now) {
        const auto it = std::find_if(before.begin(), before.end(), [&](const FileHash& b) { return b.name == n.name; });
        if (it == before.end()) ++r.differ;
    }
    return r;
}

}  // namespace CoopRogue
