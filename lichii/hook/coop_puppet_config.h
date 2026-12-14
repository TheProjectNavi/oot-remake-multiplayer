// SPDX-License-Identifier: GPL-3.0-or-later
// The puppets' settings from the LICHII_COOP_* variables, one copy for both
// runtimes: the emulator's cave (coop_svc.cpp) and Hookshot's module
// (hookshot/src/coop_hookshot.cpp) call Configure() when the puppets start.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "coop_puppet.h"

namespace CoopPuppetConfig {

// One variable's value, "" when it is not set.
using EnvFn = std::function<std::string(const char*)>;

// Whether the puppet pack has tunic puppets (CoopPuppet::PackHasTunicPuppets);
// std::nullopt when no pack manifest was found (nothing to judge by).
using PackTunicsFn = std::function<std::optional<bool>()>;
// The pack's per-slot item copies (CoopPuppet::PackLookItems of its manifest).
using PackLookFn = std::function<CoopPuppet::LookItems()>;

// The settings the variables ask for. pack_green answers whether the puppet
// pack has both green puppets; asked once, always (then no puppet is the
// plain one, whose model is your own Link's copy). pack_tunics (optional): a pack without tunic puppets
// turns the tunics off, so every puppet is the plain one the pack has.
// pack_look (optional): the pack's item copies for gear colours on the
// puppets (LICHII_COOP_LOOK_ITEMS=0: none). Each line for the log goes into
// *log.
CoopPuppet::PlannerSettings Settings(const EnvFn& env, const std::function<bool()>& pack_green,
                                     std::vector<std::string>* log, const PackTunicsFn& pack_tunics = {},
                                     const PackLookFn& pack_look = {});

#ifdef LICHII_COOP
// Settings() from the process's variables and the puppet pack under
// LoadDir/<title id>, then CoopPuppet::Configure. perceived_safe: false when
// the runtime cannot make a perceived puppet's null reads give 0 (issue 150,
// hookshot/src/coop_null_page.h Armable): a pack with perception then makes
// every puppet its quiet copy.
void Configure(bool perceived_safe = true);
// A coop_puppet.json is under LoadDir/<title id> (the puppet pack is installed).
bool HasPack();
// The installed packs' custom models (coop_puppet.json "skins"), for Customize Link's Characters rows.
std::vector<CoopPuppet::PackSkin> Skins();
// Your own Link's custom model for the next start, however the game is started again (the kit's launcher
// does the same): the pack's coop_skin_self/<id> player packs over the game's, or none for "" (Link).
// Returns the skin's id as the pack spells it, "" when none was put in.
std::string PutSelfSkin(const std::string& id);
// The skin we wear for the other players ("coop" / "skin" over the mod-data channel, coop_mod_data.h), with
// this pack's hash of it; "" or an id the pack lacks: Link. Returns the id as the pack spells it.
std::string ShareOwnSkin(const std::string& id);
std::map<std::uint16_t, std::uint16_t> CharacterFiles();
// Rows 239/240/241: CharacterFiles() with a pack; without one, an empty map when Character Select has no NPC model
// file at all (its UI-only part), nothing when it has some (unknown: picks are kept). coop_puppet_config.cpp.
std::optional<std::map<std::uint16_t, std::uint16_t>> KnownCharacterFiles();
// The Character Select mod's characters.json text, or empty (coop_char_ages.h ParseCharacters reads it).
std::string CharacterListText();
// Every coop_puppet.json's text (HasPack's files; read from disk on each call).
std::vector<std::string> PackManifestTexts();
// Row 316: the pack's item copies as the puppets have them (PlannerSettings::look_items; none with
// LICHII_COOP_LOOK_ITEMS=0 or off), for the fairies' Dm_Npc_Navi copies (coop_fairy.cpp).
CoopPuppet::LookItems LookItems();
// What the mods folders hold of the Character Select characters. Scanned on a worker thread (coop_background_scan.h):
// the game's threads never read these files themselves.
struct CharacterScan {
    // Our own pick's map (rows 239/240/241, row 519 3.2): the Character Select mod's own romfs/Model files by stored
    // number (coop_char_ages.h OwnFiles), whatever the pack has; no such mod: empty (Link); its list unreadable:
    // nothing (unknown: picks are kept).
    std::optional<std::map<std::uint16_t, std::uint16_t>> own;
    std::string list;   // the Character Select mod's characters.json text, or empty (coop_char_ages.h ParseCharacters)
    std::map<std::uint16_t, std::uint16_t> pack;   // the puppet pack's map: only for other players' puppets
    bool has_pack = false;                         // HasPack
};
void RescanCharacters();   // asks for a new scan; returns at once
// Ends the scan's worker and waits for it (CoopHook::Shutdown): Rescan does nothing afterwards, CharactersWait no longer
// waits.
void StopCharacterScans();
std::shared_ptr<const CharacterScan> Characters();   // the last scan, or null before the first; never waits
// As Characters, but waits for the first scan when none has finished (the save fix and the menu, which need an answer);
// null only when it failed.
std::shared_ptr<const CharacterScan> CharactersWait();
// Row 519 (3.5): coop-charsel-values.txt's text (tools/puppet_pack/merge_tables.py write_charsel_values, beside the mods
// where ModRoots look; the first found), or nothing.
std::optional<std::string> CharselValuesText();
// owner5b 1 (fix-owner5b-u3): our own pick reset to Link because its model is not here (Snail's NPC characters not
// downloaded; P2 10076 "pick 2 has no model here ... back to 0"): coop-charsel-wanted.txt beside the Character Select
// mod's folder ("coop-charsel-wanted 1", then "pick <n>"), so the kit's next start downloads them by default
// (kit-paths.ps1 Get-KitCharacterSelectWanted; it removes the note once it has asked). No such mod or pick <= 0: nothing.
void NoteWantedPick(std::int32_t pick);
#endif

}  // namespace CoopPuppetConfig
