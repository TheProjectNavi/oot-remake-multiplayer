// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_look_share.h"

#include <algorithm>
#include <utility>

#include "coop/host/session.hpp"
#include "coop/net/client.hpp"

#ifdef LICHII_COOP
#include "common/logging.h"
#endif

namespace CoopLookShare {

using coop::net::EventKind;

bool HasGear(const Parts& parts) {
    return std::any_of(parts.begin(), parts.end(), [](const coop::protocol::LookPart& p) { return p.part != 0; });
}

void Share::Set(Parts parts) {
    ours_ = std::move(parts);
    due_ = true;
}

void Share::SetCharacter(std::uint16_t number) {
    if (number > kCharacterMax) {
        number = 0;
    }
    if (character_ == number) {
        return;
    }
    character_ = number;
    character_said_ = character_said_ || number != 0;
    due_ = true;
}

void Share::SetCustom(std::uint32_t options) {
    options &= 0xFFFFFFu;
    if (custom_ == options) {
        return;
    }
    custom_ = options;
    due_ = due_ || character_ != 0;   // (with Link nothing of it is sent)
}

std::vector<std::size_t> OptionsToHold(const std::array<std::optional<std::int32_t>, 6>& values) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (values[i] && *values[i] != 0) out.push_back(i);
    }
    return out;
}

std::uint32_t Share::CustomOf(std::uint8_t number) const {
    const auto it = their_custom_.find(number);
    return it == their_custom_.end() ? std::uint32_t{0} : it->second;
}

std::uint16_t Share::CharacterOf(std::uint8_t number) const {
    const auto it = their_character_.find(number);
    return it == their_character_.end() ? std::uint16_t{0} : it->second;
}

bool Share::OnEvent(const coop::net::Event& event) {
    switch (event.kind) {
    case EventKind::welcomed: {
        // A new session (or a server that lost us): the others' looks of the
        // last one are not theirs any more; they send them again.
        const bool had = !theirs_.empty();
        theirs_.clear();
        their_character_.clear();
        their_custom_.clear();
        for (std::uint8_t n = 1; n <= coop::protocol::kMaxPlayers; ++n) {
            Free(n);   // (the copies are kept as painted: a puppet may still wear one, it waits its dwell)
        }
        due_ = ours_.has_value() || character_said_;
        return had;
    }
    case EventKind::reconnected:
    case EventKind::player_joined:
        due_ = ours_.has_value() || character_said_;   // the newcomer (or a server that lost us) has not got it
        return false;
    case EventKind::player_left: {
        Free(event.player);
        their_character_.erase(event.player);
        their_custom_.erase(event.player);
        const bool had = theirs_.erase(event.player) != 0;
        Fill();   // a player waiting on the neutral copy gets the freed one
        return had;
    }
    case EventKind::message:
        if (const auto* look = std::get_if<coop::protocol::PlayerLook>(&event.message);
            look != nullptr && look->player_number != coop::protocol::kPlayerSelf) {
            // The picked character rides along as a part of its own (kCharacterPart): out of the parts.
            Parts parts = look->parts;
            std::uint16_t character = 0;
            std::uint32_t custom = 0;
            for (auto it = parts.begin(); it != parts.end();) {
                if (it->part != kCharacterPart && it->part != kCustomPart) {
                    ++it;
                    continue;
                }
                if (it->part == kCustomPart) {
                    // (0.11.9, one customizer: a 0.11.8 game still sends its Character Select options; they are taken
                    // out of the parts and not kept, so no puppet is dressed by the mod's routine with them)
                    custom = 0;
                } else if ((it->colour & 0xFF0000u) == kCharacterMark && (it->colour & 0xFFFFu) <= kCharacterMax) {
                    character = static_cast<std::uint16_t>(it->colour & 0xFFFFu);
                }
                it = parts.erase(it);
            }
            if (character == 0) {
                custom = 0;   // (the options are a character's)
            }
            auto& theirs = their_character_[look->player_number];
            auto& their_custom = their_custom_[look->player_number];
            auto& worn = theirs_[look->player_number];
            const bool changed = worn != parts || theirs != character || their_custom != custom;
            worn = std::move(parts);
            theirs = character;
            their_custom = custom;
            // Every player gets a copy, gear colours or not (held-sword): a puppet
            // that wears the game's own item shares its model's blade switch with
            // our own Link's, so its sword hid whenever ours was put away. Their
            // own copy, painted in no colours, is the game's item with its own.
            Assign(look->player_number);
            return changed;
        }
        return false;
    default:
        return false;
    }
}

std::optional<coop::protocol::PlayerLook> Share::TakeSend() {
    if (!due_ || (!ours_ && !character_said_)) {
        return std::nullopt;
    }
    due_ = false;
    Parts parts = ours_ ? *ours_ : Parts{};
    if (character_ != 0) {
        parts.push_back({kCharacterPart, kCharacterMark | character_});
        if (custom_ != 0) {
            parts.push_back({kCustomPart, custom_});
        }
    }
    return coop::protocol::PlayerLook{coop::protocol::kPlayerSelf, std::move(parts)};
}

std::optional<Parts> Share::Of(std::uint8_t number) const {
    const auto it = theirs_.find(number);
    if (it == theirs_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::size_t Share::FreeCopy(std::uint64_t now_ms) const {
    for (std::size_t c = 1; c <= pool_; ++c) {
        const Copy& k = copies_[c - 1];
        if (k.owner == 0 && k.paint_ms != kUnknown && k.paint_ms <= now_ms) {
            return c;
        }
    }
    return 0;
}

std::size_t Share::AnyFree() const {
    for (std::size_t c = 1; c <= pool_; ++c) {
        if (copies_[c - 1].owner == 0) {
            return c;
        }
    }
    return 0;
}

void Share::Release(std::size_t copy) {
    if (copy < 1 || copy > pool_) {
        return;
    }
    Copy& k = copies_[copy - 1];
    k.owner = 0;
    if (k.worn) {
        k.paint_ms = kUnknown;   // a puppet may still wear it: no paint (and no new wearer) before its dwell
        k.worn = false;
    }
}

void Share::Wear(std::uint8_t number, std::size_t copy) {
    Copy& k = copies_[copy - 1];
    k.owner = number;
    k.worn = true;
    holds_[number].worn = copy;
}

void Share::Fill() {
    for (const auto& [number, parts] : theirs_) {   // in player order: the same copies every time
        Assign(number);
    }
}

std::vector<Share::Job> Share::Jobs(std::uint64_t now_ms) {
    std::vector<Job> out;
    if (pool_ == 0) {
        return out;
    }
    now_ms_ = now_ms;
    for (std::size_t c = 1; c <= pool_; ++c) {
        if (copies_[c - 1].paint_ms == kUnknown) {
            copies_[c - 1].paint_ms = now_ms + kCopyDwellMs;   // freed since the last call: its dwell from now
        }
    }
    Fill();   // a copy freed and out of its dwell goes to a player waiting on the neutral one
    // A double-buffered repaint under way frees a copy when it is Done.
    bool swapping = false;
    for (const Hold& h : holds_) {
        swapping = swapping || (h.worn != 0 && h.next != 0);
    }
    for (const auto& [number, parts] : theirs_) {
        if (number == 0 || number > coop::protocol::kMaxPlayers) {
            continue;
        }
        Hold& h = holds_[number];
        const auto painted = [&](std::size_t c) {
            return c != 0 && copies_[c - 1].player == number && copies_[c - 1].parts == parts;
        };
        if (painted(h.worn)) {
            if (h.next != 0) {   // back to the look it wears: the copy being painted is not needed
                Release(h.next);
                h.next = 0;
            }
            continue;
        }
        std::size_t target = 0;
        if (h.worn != 0 && copies_[h.worn - 1].player != number) {
            target = h.worn;   // (row 198) its first look: the copy it wears from the start
        } else if (h.worn != 0 || h.next != 0) {
            if (h.next == 0) {
                if (const std::size_t c = FreeCopy(now_ms); c != 0) {
                    copies_[c - 1].owner = number;   // a new look: a second copy, the puppet keeps its painted one
                    h.next = c;
                    swapping = swapping || h.worn != 0;   // (its old copy is freed when this one is Done)
                } else if (AnyFree() == 0 && !swapping) {
                    // Every copy is worn: through the neutral copy. The puppet leaves its copy, which is painted
                    // after its dwell and worn again.
                    h.next = h.worn;
                    h.worn = 0;
                    Copy& k = copies_[h.next - 1];
                    k.worn = false;
                    k.paint_ms = now_ms + kCopyDwellMs;
                }   // (else a copy is freed soon, in its dwell or by a repaint under way: wait for it)
            }
            target = h.next;
        }
        if (target != 0 && copies_[target - 1].paint_ms <= now_ms) {
            out.push_back({target, number, parts});
        }
    }
    return out;
}

void Share::Done(const Job& job, std::uint64_t now_ms) {
    if (job.copy < 1 || job.copy > pool_) {
        return;
    }
    now_ms_ = now_ms;
    Copy& k = copies_[job.copy - 1];
    k.player = job.player;
    k.parts = job.parts;
    if (job.player == 0 || job.player > coop::protocol::kMaxPlayers || k.owner != job.player) {
        return;   // the player left meanwhile: the copy is free, painted
    }
    Hold& h = holds_[job.player];
    if (h.next == job.copy) {
        const std::size_t old = h.worn;
        h.next = 0;
        Wear(job.player, job.copy);   // the puppet (and its Navi) moves onto the new copy...
        if (old != 0) {
            Release(old);             // ...and the old one is freed after its dwell
            copies_[old - 1].paint_ms = now_ms + kCopyDwellMs;
        }
    }
}

std::optional<std::size_t> Share::CopyOf(std::uint8_t number) const {
    if (pool_ == 0 || number == 0 || number > coop::protocol::kMaxPlayers || holds_[number].worn == 0) {
        return std::nullopt;
    }
    return holds_[number].worn;
}

std::vector<std::size_t> Share::CopiesOf(std::uint8_t number) const {
    std::vector<std::size_t> out;
    if (number != 0 && number <= coop::protocol::kMaxPlayers) {
        for (const std::size_t c : {holds_[number].worn, holds_[number].next}) {
            if (c != 0) out.push_back(c);
        }
    }
    return out;
}

void Share::EnableCopies(std::size_t copies) {
    pool_ = std::min(copies, kMaxCopies);
    copies_.fill({});
    holds_.fill({});
    Fill();   // every player, gear colours or not (OnEvent)
}

void Share::Assign(std::uint8_t number) {
    if (pool_ == 0 || number == 0 || number > coop::protocol::kMaxPlayers) {
        return;
    }
    const Hold& h = holds_[number];
    if (h.worn != 0 || h.next != 0) {
        return;
    }
    // (row 198) Worn from now: marked, never the game's own item. One out of its dwell first; else one still in
    // it (the puppet that wore it may be moving off: both draw it as painted, and it is not painted before its dwell).
    std::size_t c = FreeCopy(now_ms_);
    if (c == 0) {
        c = AnyFree();
    }
    if (c != 0) {
        Wear(number, c);
    }   // (else the neutral copy until one is freed: Jobs gives it)
}

void Share::Free(std::uint8_t number) {
    if (number == 0 || number > coop::protocol::kMaxPlayers) {
        return;
    }
    Hold& h = holds_[number];
    Release(h.worn);
    Release(h.next);
    h = {};
}

namespace {
std::mutex g_mutex;
Share g_share;   // guarded
}  // namespace

void Set(Parts parts) {
    std::lock_guard lock(g_mutex);
    g_share.Set(std::move(parts));
}

void SetCharacter(std::uint16_t number) {
    std::lock_guard lock(g_mutex);
    g_share.SetCharacter(number);
}

std::uint16_t CharacterOf(std::uint8_t number) {
    std::lock_guard lock(g_mutex);
    return g_share.CharacterOf(number);
}

void SetCustom(std::uint32_t options) {
    std::lock_guard lock(g_mutex);
    g_share.SetCustom(options);
}

std::uint32_t CustomOf(std::uint8_t number) {
    std::lock_guard lock(g_mutex);
    return g_share.CustomOf(number);
}

void OnEvent(const coop::net::Event& event, coop::net::Client& client) {
    std::optional<coop::protocol::PlayerLook> send;
    bool changed = false;
    std::uint16_t character = 0;
    {
        std::lock_guard lock(g_mutex);
        changed = g_share.OnEvent(event);
        send = g_share.TakeSend();
        if (const auto* look = std::get_if<coop::protocol::PlayerLook>(&event.message);
            event.kind == EventKind::message && look != nullptr) {
            character = g_share.CharacterOf(look->player_number);
        }
    }
    if (send) {
        client.send(*send);   // the network thread: its own client, no lock taken twice
    }
#ifdef LICHII_COOP
    if (const auto* look = std::get_if<coop::protocol::PlayerLook>(&event.message);
        changed && event.kind == EventKind::message && look != nullptr) {
        LOG_INFO(Core, "coop: look: P{} wears {} part colour(s), character {} (PLAYER_LOOK)", look->player_number,
                 look->parts.size() - (character != 0 ? 1 : 0), character);
    }
#else
    (void)changed;
    (void)character;
#endif
}

void Frame(coop::host::Session* session) {
    if (session == nullptr) {
        return;
    }
    std::optional<coop::protocol::PlayerLook> send;
    {
        std::lock_guard lock(g_mutex);
        send = g_share.TakeSend();
    }
    if (send) {
        session->with_client([&](coop::net::Client& c) { c.send(*send); });
#ifdef LICHII_COOP
        LOG_INFO(Core, "coop: look: {} part colour(s) sent (PLAYER_LOOK)", send->parts.size());
#endif
    }
}

std::optional<Parts> Of(std::uint8_t number) {
    std::lock_guard lock(g_mutex);
    return g_share.Of(number);
}

std::vector<Share::Job> Jobs(std::uint64_t now_ms) {
    std::lock_guard lock(g_mutex);
    return g_share.Jobs(now_ms);
}

void Done(const Share::Job& job, std::uint64_t now_ms) {
    std::lock_guard lock(g_mutex);
    g_share.Done(job, now_ms);
}

std::optional<std::size_t> CopyOf(std::uint8_t number) {
    std::lock_guard lock(g_mutex);
    return g_share.CopyOf(number);
}

void EnableCopies(std::size_t copies) {
    std::lock_guard lock(g_mutex);
    g_share.EnableCopies(copies);
}

}  // namespace CoopLookShare
