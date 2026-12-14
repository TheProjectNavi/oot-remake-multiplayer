// SPDX-License-Identifier: GPL-3.0-or-later
//
// The form swap effect (coop_form_swap_effect.h; design-form-swap-effect-0143).

#include "coop_form_swap_effect.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <utility>

#include "coop_link_sound.h"
#include "coop_puppet.h"
#include "coop_puppet_sound.h"

namespace CoopFormSwapEffect {
namespace {

std::uint64_t Read64(CoopPuppet::Guest& guest, std::uint64_t at) {
    std::uint64_t v = 0;
    return at != 0 && guest.Read(at, &v, sizeof v) ? v : 0;
}

std::string Hex(std::uint64_t v) {
    std::array<char, 24> b{};
    std::snprintf(b.data(), b.size(), "0x%llx", static_cast<unsigned long long>(v));
    return b.data();
}

std::atomic<bool> g_quiet_next{false};

}  // namespace

std::string_view EmitName(Emit e) {
    switch (e) {
    case Emit::none: return "none";
    case Emit::in: return "in";
    case Emit::cover: return "in (cover)";
    case Emit::out: return "out";
    }
    return "?";
}

void Rule::Begin(std::uint64_t epoch, bool in_shown, std::uint64_t now_ms) {
    epoch_ = epoch;
    in_shown_ = in_shown;
    live_seen_ = false;
    asked_ms_ = now_ms;
}

Rule::Out Rule::Step(const In& in, std::uint64_t now_ms) {
    Out o;
    if (epoch_ != 0 && in.epoch != epoch_) {
        // The body went (or another took its place the same frame: a switch, one out and no in).
        if (in.effect_leave) {
            o.emit = Emit::out;
        }
        epoch_ = 0;
        if (in.epoch != 0) {
            Begin(in.epoch, false, now_ms);
        }
    } else if (in.epoch != 0 && epoch_ == 0) {
        Begin(in.epoch, !in.quiet_start, now_ms);
        if (in_shown_) {
            o.emit = Emit::in;
        }
    }
    if (epoch_ != 0 && in.live && !live_seen_) {
        live_seen_ = true;
        o.went_live = true;
        o.live_after_ms = now_ms - std::min(now_ms, asked_ms_);
        if (in_shown_ && o.emit == Emit::none && o.live_after_ms > kCoverMs) {
            o.emit = Emit::cover;  // a slow make: the swirl once more as the body arrives
        }
    }
    return o;
}

void Starter::Ask(Emit e) {
    if (e == Emit::none) {
        return;
    }
    std::lock_guard lock(mutex_);
    if (asks_.size() >= kAsksMax) {
        asks_.pop_front();  // (the oldest: a newer swap is the one on screen)
    }
    asks_.push_back(e);
}

Starter::Found& Starter::FoundOf(Asset a) {
    return a == Asset::effect ? effect_ : a == Asset::sound_in ? sound_in_ : sound_out_;
}

std::uint64_t Starter::CellOf(Asset a) const {
    return block_ + (a == Asset::effect ? kEffectAsset : a == Asset::sound_in ? kSoundInAsset : kSoundOutAsset);
}

namespace {
const char* NameOf(bool effect, bool in) {
    return effect ? kEffectKey : in ? kSoundIn : kSoundOut;
}
}  // namespace

std::optional<CoopPuppet::Call> Starter::Search(CoopPuppet::Guest& guest, std::uint64_t main_base, Asset a,
                                                std::uint64_t user, const Say& say) {
    Found& f = FoundOf(a);
    const char* name = NameOf(a == Asset::effect, a == Asset::sound_in);
    const std::uint64_t resource = Read64(guest, user + CoopLinkSound::addr::kUserResource);
    const std::uint64_t accessor = Read64(guest, resource != 0 ? resource + CoopLinkSound::addr::kResourceAccessor : 0);
    std::array<char, kTextMax> text{};
    for (std::size_t i = 0; name[i] != '\0' && i + 1 < text.size(); ++i) {
        text[i] = name[i];
    }
    const std::uint64_t zero = 0;
    if (accessor == 0 || !guest.Write(block_ + kText, text.data(), text.size()) ||
        !guest.Write(CellOf(a), &zero, sizeof zero)) {
        f.tried = true;
        f.found = false;
        if (say) {
            say("swap effect: '" + std::string(name) + "' not searched (" +
                (accessor == 0 ? "its user has no asset accessor" : "the block could not be written") + ")");
        }
        return std::nullopt;
    }
    searching_ = a;
    pending_ = Pending::search;
    CoopPuppet::Call c;
    c.function = main_base + CoopLinkSound::addr::kSearchAsset;
    c.x[0] = accessor;
    c.x[1] = CellOf(a);
    c.x[2] = block_ + kText;
    return c;
}

std::optional<CoopPuppet::Call> Starter::Next(CoopPuppet::Guest& guest, bool after_call, std::uint64_t result,
                                              std::uint64_t now_ms, std::uint64_t main_base, std::uint64_t link,
                                              const Say& say, std::string_view note) {
    std::lock_guard lock(mutex_);
    const Pending was = std::exchange(pending_, Pending::none);
    const auto line = [&](const std::string& text) {
        if (say) say(text);
    };
    switch (was) {
    case Pending::malloc: {
        const std::array<std::uint8_t, kBlockSize> clean{};
        block_ = result != 0 && guest.Write(result, clean.data(), clean.size()) ? result : 0;
        if (block_ == 0) {
            return std::nullopt;  // (no memory: next frame)
        }
        if (own_) {
            CoopLinkSound::SetSwapBlock(block_, kBlockSize);
        }
        break;
    }
    case Pending::search: {
        Found& f = FoundOf(searching_);
        f.tried = true;
        f.found = (result & 1) != 0 && Read64(guest, CellOf(searching_)) != 0;
        if (!f.found) {
            const bool effect = searching_ == Asset::effect;
            const std::uint64_t user = effect ? effect_user_ : sound_user_;
            line("swap effect: '" + std::string(NameOf(effect, searching_ == Asset::sound_in)) + "' not in " +
                 CoopPuppetSound::UserName(guest, user) + " (" + Hex(user) + ")");
        }
        break;
    }
    case Pending::emit_effect:
        effect_ms_ = std::max<std::uint64_t>(now_ms, 1);
        alive_frames_ = 0;
        line("swap effect " + std::string(EmitName(job_.value_or(Emit::none))) + ": '" + kEffectKey +
             "' started on " + who_ + " (handle " + Hex(Read64(guest, block_ + kEffectHandle)) + ")" +
             (note.empty() ? std::string() : " " + std::string(note)));
        break;
    case Pending::emit_sound:
        sound_ms_ = std::max<std::uint64_t>(now_ms, 1);
        job_.reset();
        break;
    case Pending::kill_effect:
        effect_ms_ = 0;
        break;
    case Pending::kill_sound:
        sound_ms_ = 0;
        break;
    case Pending::none:
        break;
    }
    if (main_base == 0) {
        return std::nullopt;
    }
    if (!after_call) {
        // A new frame: design N1's line (how long the key plays by itself), then the next ask.
        if (effect_ms_ != 0 && effect_user_ != 0 && alive_frames_ != ~std::uint64_t{0}) {
            if (CoopPuppetSound::Playing(guest, effect_user_).find(kEffectKey) != std::string::npos) {
                ++alive_frames_;
            } else {
                line("swap effect: '" + std::string(kEffectKey) + "' " +
                     (alive_frames_ == 0 ? std::string("never listed as playing by its user")
                                         : "ended by itself after " + std::to_string(alive_frames_) + " frame(s)"));
                alive_frames_ = ~std::uint64_t{0};  // (said; the handle kill still follows at kEffectMaxMs)
            }
        }
        if (!job_ && !asks_.empty()) {
            job_ = asks_.front();
            asks_.pop_front();
            effect_done_ = false;
        }
    }
    const auto kill = [&](Pending p, std::uint64_t cell) {
        pending_ = p;
        CoopPuppet::Call c;
        c.function = main_base + CoopPuppetSound::addr::kKill;
        c.x[0] = block_ + cell;
        return c;
    };
    if (block_ != 0 && effect_ms_ != 0 && now_ms - std::min(now_ms, effect_ms_) >= kEffectMaxMs) {
        if (alive_frames_ != ~std::uint64_t{0}) {
            line("swap effect: '" + std::string(kEffectKey) + "' stopped after " + std::to_string(kEffectMaxMs) +
                 " ms (" + std::to_string(alive_frames_) + " frame(s) seen playing)");
        }
        return kill(Pending::kill_effect, kEffectHandle);
    }
    if (block_ != 0 && sound_ms_ != 0 && now_ms - std::min(now_ms, sound_ms_) >= kEffectMaxMs) {
        return kill(Pending::kill_sound, kSoundHandle);
    }
    if (!job_) {
        return std::nullopt;  // nothing asked: no call, no memory
    }
    if (block_ == 0) {
        if (after_call) {
            return std::nullopt;
        }
        pending_ = Pending::malloc;
        CoopPuppet::Call c;
        c.function = main_base + CoopPuppet::addr::kMalloc;
        c.x[0] = kBlockSize;
        return c;
    }
    if (link == 0) {
        line("swap effect " + std::string(EmitName(*job_)) + ": " + who_ + " is not known: not started");
        job_.reset();
        return std::nullopt;
    }
    namespace sa = CoopPuppetSound::addr;
    const std::uint64_t parts = Read64(guest, link + sa::kActorParts);
    const std::uint64_t xlink = Read64(guest, parts != 0 ? parts + sa::kPartsXLink : 0);
    const std::uint64_t effects = Read64(guest, xlink != 0 ? xlink + sa::kXLinkEffectUser : 0);
    const std::uint64_t sounds = Read64(guest, xlink != 0 ? xlink + sa::kXLinkSoundUser : 0);
    if (effects != effect_user_) {
        effect_user_ = effects;  // (another Link: child / adult, a reload; its assets are looked for again)
        effect_ = {};
        effect_ms_ = 0;  // (the old handle was on the old user: not killed through the new one)
        alive_frames_ = 0;
    }
    if (sounds != sound_user_) {
        sound_user_ = sounds;
        sound_in_ = {};
        sound_out_ = {};
        sound_ms_ = 0;
    }
    const Emit e = *job_;
    if (!effect_done_) {
        if (effect_user_ != 0 && !effect_.tried) {
            if (auto c = Search(guest, main_base, Asset::effect, effect_user_, say)) {
                return c;
            }
        }
        if (effect_user_ != 0 && effect_.found) {
            if (effect_ms_ != 0) {
                return kill(Pending::kill_effect, kEffectHandle);  // (the last one first: one handle cell)
            }
            effect_done_ = true;
            pending_ = Pending::emit_effect;
            CoopPuppet::Call c;
            c.function = main_base + CoopLinkSound::addr::kEmit;
            c.x[0] = effect_user_;
            c.x[1] = block_ + kEffectAsset;
            c.x[2] = block_ + kEffectHandle;
            c.x[3] = 0;
            return c;
        }
        effect_done_ = true;
    }
    if (e != Emit::cover && sound_user_ != 0) {  // (the cover is the swirl only: one sound per swap)
        const Asset a = e == Emit::in ? Asset::sound_in : Asset::sound_out;
        if (!FoundOf(a).tried) {
            if (auto c = Search(guest, main_base, a, sound_user_, say)) {
                return c;
            }
        }
        if (FoundOf(a).found) {
            if (sound_ms_ != 0) {
                return kill(Pending::kill_sound, kSoundHandle);
            }
            pending_ = Pending::emit_sound;
            CoopPuppet::Call c;
            c.function = main_base + CoopLinkSound::addr::kEmit;
            c.x[0] = sound_user_;
            c.x[1] = CellOf(a);
            c.x[2] = block_ + kSoundHandle;
            c.x[3] = 0;
            return c;
        }
    }
    job_.reset();
    return std::nullopt;
}

bool Starter::Busy() {
    std::lock_guard lock(mutex_);
    return !asks_.empty() || job_ || effect_ms_ != 0 || sound_ms_ != 0 || pending_ != Pending::none;
}

Starter& TheStarter() {
    static Starter s;
    return s;
}

Starters::Starters() {
    starters_.emplace_back("nobody", false);
    for (std::uint8_t n = 1; n <= kPlayers; ++n) {
        starters_.emplace_back("P" + std::to_string(n) + "'s Link copy", false);
    }
}

void Starters::Ask(std::uint8_t player, Emit e) {
    if (player >= 1 && player <= kPlayers) {
        starters_[player].Ask(e);
    }
}

bool Starters::Busy() {
    for (std::uint8_t n = 1; n <= kPlayers; ++n) {
        if (starters_[n].Busy()) return true;
    }
    return false;
}

std::optional<CoopPuppet::Call> Starters::Next(CoopPuppet::Guest& guest, bool after_call, std::uint64_t result,
                                               std::uint64_t now_ms, std::uint64_t main_base, const BodyOf& body_of,
                                               const Starter::Say& say) {
    const auto run = [&](std::uint8_t n, bool after, std::uint64_t r) {
        const Body b = body_of ? body_of(n) : Body{};
        return starters_[n].Next(guest, after, r, now_ms, main_base, b.actor, say,
                                 b.actor == 0 ? "" : b.shown ? "(Link copy shown)" : "(Link copy hidden, parked)");
    };
    std::uint8_t from = 1;
    if (after_call) {
        if (active_ == 0) {
            return std::nullopt;
        }
        if (auto c = run(active_, true, result)) {
            return c;
        }
        from = static_cast<std::uint8_t>(active_ + 1);
    }
    active_ = 0;
    for (std::uint8_t n = from; n <= kPlayers; ++n) {
        if (!starters_[n].Busy()) {
            continue;  // (nothing of this player's: no body looked for)
        }
        if (auto c = run(n, false, 0)) {
            active_ = n;
            return c;
        }
    }
    return std::nullopt;
}

Starters& TheCopyStarters() {
    static Starters s;
    return s;
}

void QuietNextStart() {
    g_quiet_next.store(true, std::memory_order_release);
}

bool TakeQuietNextStart() {
    return g_quiet_next.exchange(false, std::memory_order_acq_rel);
}

}  // namespace CoopFormSwapEffect
