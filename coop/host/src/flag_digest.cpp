// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop/host/flag_digest.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdio>
#include <string_view>

#include "coop/host/game_items.hpp"

namespace coop::host {

namespace {

constexpr std::uint64_t mix64(std::uint64_t x) {  // splitmix64's finalizer
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ull;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebull;
  x ^= x >> 31;
  return x;
}

std::uint64_t key_word(const FlagKey& key) {
  if (key.kind == FlagKeyKind::named) return mix64((std::uint64_t{key.hash} << 16) | key.index);
  return mix64(key.key ^ mix64(0x100000000ull + key.table));
}

std::string key_text(const protocol::FlagEntry& e) {
  char buf[64];
  if (e.key.kind == FlagKeyKind::named) {
    std::snprintf(buf, sizeof buf, "0x%08x[%u]=%d", static_cast<unsigned>(e.key.hash),
                  static_cast<unsigned>(e.key.index), static_cast<int>(static_cast<std::int32_t>(e.value)));
  } else {
    std::snprintf(buf, sizeof buf, "key64:0x%llx=%u", static_cast<unsigned long long>(e.key.key),
                  static_cast<unsigned>(e.value));
  }
  return buf;
}

// A key's name for the heal lines: the item flag's game name when it is one, else its key.
std::string name_text(const protocol::FlagEntry& e) {
  if (e.key.kind == FlagKeyKind::named && e.key.index == 0) {
    if (const ItemFlag* item = find_item(e.key.hash); item != nullptr) return std::string(item->name);
  }
  return key_text(e);
}

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return out;
}

// The bucket's first keys for a line (as the probe's).
std::string bucket_text(const DigestFold& fold, std::uint8_t b) {
  std::string line = "b" + std::to_string(b) + ":";
  if (fold.set[b] == 0) line += " none set here";
  for (const protocol::FlagEntry& e : fold.shown[b]) line += " " + key_text(e);
  if (fold.set[b] > fold.shown[b].size()) line += " +" + std::to_string(fold.set[b] - fold.shown[b].size()) + " more";
  return line;
}

// ours above the host's (a value the heal never sends).
bool above(const protocol::FlagEntry& ours, const protocol::FlagEntry& host) {
  if (ours.kind == protocol::FlagKind::int32) {
    return static_cast<std::int32_t>(ours.value) > static_cast<std::int32_t>(host.value);
  }
  return ours.value > host.value;
}

}  // namespace

std::uint8_t digest_bucket(const FlagKey& key) { return static_cast<std::uint8_t>(key_word(key) >> 58); }

std::uint32_t digest_entry(const protocol::FlagEntry& entry) {
  if (entry.value == 0) return 0;
  const std::uint64_t x =
      mix64(key_word(entry.key) ^ mix64((std::uint64_t{static_cast<std::uint8_t>(entry.kind)} << 32) | entry.value));
  return static_cast<std::uint32_t>(x ^ (x >> 32));
}

void DigestBuilder::add(const FlagKey& key, FlagWatcher::DigestClass cls, bool held,
                        const std::optional<protocol::FlagEntry>& value) {
  if (cls == FlagWatcher::DigestClass::none) return;
  if (cls == FlagWatcher::DigestClass::monotone) {
    list_ = mix64(list_ ^ key_word(key));
    ++count_;
  }
  const std::uint8_t b = digest_bucket(key);
  if (held || !value) fold_.digest.held |= std::uint64_t{1} << b;
  if (!value) return;
  protocol::FlagEntry e = *value;
  e.key = key;
  fold_.keys[b].push_back(e);
  if (e.value == 0) return;
  fold_.digest.buckets[b] ^= digest_entry(e);
  ++fold_.set[b];
  if (fold_.shown[b].size() < kDigestKeysShown) fold_.shown[b].push_back(e);
}

DigestFold DigestBuilder::done() const {
  DigestFold out = fold_;
  out.digest.list_id = static_cast<std::uint32_t>(list_ ^ (list_ >> 32));
  out.digest.count = static_cast<std::uint16_t>(count_ > 0xffffu ? 0xffffu : count_);
  return out;
}

DigestFold fold_digest(const FlagWatcher& watcher, FlagStore& store) {
  DigestBuilder builder;
  for (const FlagKey key : watcher.shared().keys()) {
    const FlagWatcher::DigestClass cls = watcher.digest_class(key);
    if (cls == FlagWatcher::DigestClass::none) continue;
    builder.add(key, cls, watcher.digest_held(key), store.read(key));
  }
  return builder.done();
}

FlagHealMode flag_heal_mode(const char* env) {
  if (env != nullptr && std::string_view(env) == "0") return FlagHealMode::off;
  if (env != nullptr && std::string_view(env) == "probe") return FlagHealMode::probe;
  return FlagHealMode::heal;
}

std::vector<FlagKey> test_drop_keys(const char* env) {
  std::vector<FlagKey> out;
  if (env == nullptr || *env == 0) return out;
  const std::string want = lower(env);
  for (const ItemFlag& item : item_flags()) {
    if (lower(item.name).find(want) != std::string::npos) out.push_back(FlagKey{item.hash, 0});
  }
  return out;
}

void FlagHeal::reset() {
  clear_marks();
  waiting_.reset();
  settled_since_us_ = 0;
  sent_us_ = 0;
  asked_.fill(std::nullopt);
  tries_.fill(0);
  given_up_ = 0;
  writing_ = 0;
  ask_us_ = 0;
  answered_.clear();
  ahead_.clear();
  ahead_told_.clear();
  asks_.reset();
}

void FlagHeal::receive(const protocol::FlagDigest& digest) {
  if (mode_ != FlagHealMode::off) waiting_ = digest;
}

void FlagHeal::asked(const protocol::FlagDigestAsk& ask) {
  if (mode_ != FlagHealMode::heal) return;
  std::uint64_t mask = 0;
  for (const std::uint8_t b : ask.buckets) {
    if (b < kDigestBuckets) mask |= std::uint64_t{1} << b;
  }
  if (asks_ && asks_->first == ask.list_id) {
    asks_->second |= mask;
  } else {
    asks_.emplace(ask.list_id, mask);
  }
}

void FlagHeal::note_state(const std::vector<protocol::FlagEntry>& flags) {
  if (mode_ != FlagHealMode::heal) return;
  for (const protocol::FlagEntry& e : flags) {
    // The host's value of a key we keep above it moved: fold ours again.
    if (const auto a = ahead_.find(e.key);
        a != ahead_.end() && (a->second.host.value != e.value || a->second.host.kind != e.kind)) {
      ahead_.erase(a);
    }
    if (!asked_[digest_bucket(e.key)]) continue;
    if (answered_.size() >= kAnsweredMax && !answered_.contains(e.key)) continue;
    answered_[e.key] = e;
  }
}

FlagHealStep FlagHeal::frame(const FlagWatcher& watcher, FlagStore& store, bool hosting, bool settled,
                             std::uint64_t now_us, std::vector<std::string>& lines) {
  FlagHealStep step;
  if (mode_ == FlagHealMode::off) return step;
  if (!settled) {
    // A FLAG_RESET, a load, a join: nothing carries over (an ask out is asked again if still needed; tries stay).
    clear_marks();
    waiting_.reset();
    settled_since_us_ = 0;
    asks_.reset();
    asked_.fill(std::nullopt);
    answered_.clear();
    writing_ = 0;
    return step;
  }
  if (settled_since_us_ == 0) settled_since_us_ = now_us == 0 ? 1 : now_us;
  if (now_us - settled_since_us_ < kSettledUs) {
    if (!hosting) waiting_.reset();  // a digest from before we settled: the next one is compared
    asks_.reset();                   // asked again after the next digest
    return step;
  }
  if (hosting) {
    waiting_.reset();
    clear_marks();
    std::optional<DigestFold> fold;
    if (asks_) {
      // The answer: every flag not 0 of the asked buckets, from our game now, as a plain FLAG_STATE (to everyone,
      // idempotent; the guests' rules only raise a monotone value). A bucket we hold now is not answered.
      fold = fold_digest(watcher, store);
      const auto [id, mask] = *asks_;
      asks_.reset();
      char buf[160];
      if (id != fold->digest.list_id) {
        std::snprintf(buf, sizeof buf, "coop: flags: heal: an ask for another flag list (id %08x, ours %08x): not answered",
                      static_cast<unsigned>(id), static_cast<unsigned>(fold->digest.list_id));
        lines.emplace_back(buf);
      } else {
        const std::uint64_t answer = mask & ~fold->digest.held;
        for (std::uint8_t b = 0; b < kDigestBuckets; ++b) {
          if ((answer & (std::uint64_t{1} << b)) == 0) continue;
          for (const protocol::FlagEntry& e : fold->keys[b]) {
            if (e.value != 0) step.answer.push_back(e);
          }
        }
        std::snprintf(buf, sizeof buf, "coop: flags: heal: answered an ask: %d buckets, %zu flags sent as FLAG_STATE (%d held: not answered)",
                      std::popcount(answer), step.answer.size(), std::popcount(mask & fold->digest.held));
        lines.emplace_back(buf);
      }
    }
    if (sent_us_ != 0 && now_us - sent_us_ < kEveryUs) return step;
    sent_us_ = now_us;
    if (!sending_told_) {
      sending_told_ = true;
      lines.push_back(mode_ == FlagHealMode::heal
                          ? "coop: flags: heal: sending the flag digest every 15 s (heal: guests ask for what differs; "
                            "LICHII_COOP_FLAG_HEAL=probe logs only, =0 off)"
                          : "coop: flags: heal: sending the flag digest every 15 s (probe: guests compare and log only; "
                            "off with LICHII_COOP_FLAG_HEAL=0)");
    }
    step.digest = fold ? fold->digest : fold_digest(watcher, store).digest;
    return step;
  }
  asks_.reset();
  if (!waiting_) return step;
  const protocol::FlagDigest host = *waiting_;
  waiting_.reset();
  Result r = compare(host, fold_digest(watcher, store), now_us, lines);
  if (!r.ask.empty()) step.ask = protocol::FlagDigestAsk{protocol::kPlayerSelf, host.list_id, std::move(r.ask)};
  return step;
}

void FlagHeal::fold_ahead(DigestFold& ours) {
  for (auto it = ahead_.begin(); it != ahead_.end();) {
    const std::uint8_t b = digest_bucket(it->first);
    const auto& keys = ours.keys[b];
    const auto now = std::find_if(keys.begin(), keys.end(), [&](const protocol::FlagEntry& e) { return e.key == it->first; });
    if (now == keys.end() || now->value != it->second.ours.value || now->kind != it->second.ours.kind) {
      it = ahead_.erase(it);  // our value moved: fold it as it is
      continue;
    }
    ours.digest.buckets[b] ^= digest_entry(it->second.ours) ^ digest_entry(it->second.host);
    ++it;
  }
}

void FlagHeal::check_asked(const protocol::FlagDigest& host, DigestFold& ours, std::vector<std::string>& lines) {
  std::string healed;
  std::string ahead;
  writing_ = 0;
  for (std::uint8_t b = 0; b < kDigestBuckets; ++b) {
    if (!asked_[b]) continue;
    const std::uint64_t bit = std::uint64_t{1} << b;
    if (((host.held | ours.digest.held) & bit) != 0) continue;  // held now: looked at once the hold ends
    // The host's value of each of our keys: its answer, else 0 (the answer has every flag not 0 of the bucket). It
    // is the whole answer when it folds to the host's bucket; an equal bucket needs no answer.
    const auto host_value = [&](const protocol::FlagEntry& e) {
      const auto a = answered_.find(e.key);
      if (a != answered_.end()) return a->second;
      return protocol::FlagEntry{e.key, e.kind, 0};
    };
    const bool equal = ours.digest.buckets[b] == host.buckets[b];
    std::uint32_t folded = 0;
    for (const protocol::FlagEntry& e : ours.keys[b]) folded ^= digest_entry(host_value(e));
    if (!equal && folded != host.buckets[b]) continue;  // the answer is not (all) in yet
    // The answer is in but a key is still below the host's: its write waits (the game's queue busy, issue 175).
    // Looked at again at the next digest, not asked again meanwhile (asking would only spend a try).
    if (!equal && std::any_of(ours.keys[b].begin(), ours.keys[b].end(),
                              [&](const protocol::FlagEntry& e) { return above(host_value(e), e); })) {
      writing_ |= bit;
      continue;
    }
    for (const protocol::FlagEntry& e : ours.keys[b]) {
      const auto& before = asked_[b]->ours;
      const auto was = std::find_if(before.begin(), before.end(), [&](const protocol::FlagEntry& o) { return o.key == e.key; });
      const bool moved = was == before.end() ? e.value != 0 : (was->value != e.value || was->kind != e.kind);
      const protocol::FlagEntry h = host_value(e);
      if (moved && e.value != 0 && (equal || (h.value == e.value && h.kind == e.kind))) {
        healed += (healed.empty() ? " " : ", ") + name_text(e);
      }
      if (equal || !above(e, h) || ahead_.contains(e.key)) continue;
      // Guest ahead: a finding, never sent (the watcher's own rules send real progress). Folded with the host's
      // value from now on, so the bucket's other keys still heal.
      ahead_[e.key] = Ahead{e, h};
      ours.digest.buckets[b] ^= digest_entry(e) ^ digest_entry(h);
      if (ahead_told_.insert(e.key).second) ahead += (ahead.empty() ? " " : ", ") + key_text(e) + " (host " + std::to_string(static_cast<std::int32_t>(h.value)) + ")";
    }
    asked_[b].reset();
    std::erase_if(answered_, [b](const auto& a) { return digest_bucket(a.first) == b; });
  }
  if (std::none_of(asked_.begin(), asked_.end(), [](const auto& a) { return a.has_value(); })) answered_.clear();
  if (!healed.empty()) lines.push_back("coop: flags: heal: healed:" + healed + " taken from the host");
  if (!ahead.empty()) lines.push_back("coop: flags: heal: guest ahead:" + ahead + " (a finding: never sent)");
}

FlagHeal::Result FlagHeal::compare(const protocol::FlagDigest& host, const DigestFold& ours, std::uint64_t now_us,
                                   std::vector<std::string>& lines) {
  Result r;
  if (host.list_id != ours.digest.list_id || host.count != ours.digest.count) {
    r.list_differs = true;
    clear_marks();
    const std::pair<std::uint32_t, std::uint32_t> ids{host.list_id, ours.digest.list_id};
    if (list_told_ != ids) {
      list_told_ = ids;
      char buf[200];
      std::snprintf(buf, sizeof buf,
                    "coop: flags: heal: the host's flag list is not ours (id %08x, %u flags; ours %08x, %u flags): "
                    "not compared",
                    static_cast<unsigned>(host.list_id), static_cast<unsigned>(host.count),
                    static_cast<unsigned>(ours.digest.list_id), static_cast<unsigned>(ours.digest.count));
      lines.emplace_back(buf);
    }
    return r;
  }
  DigestFold mine = ours;
  if (mode_ == FlagHealMode::heal) {
    fold_ahead(mine);
    check_asked(host, mine, lines);
  }
  r.held = host.held | mine.digest.held;
  std::vector<std::uint8_t> told;
  std::vector<std::uint8_t> want;
  std::vector<std::uint8_t> give_up;
  for (std::uint8_t b = 0; b < kDigestBuckets; ++b) {
    const std::uint64_t bit = std::uint64_t{1} << b;
    const std::uint32_t h = host.buckets[b];
    const std::uint32_t o = mine.digest.buckets[b];
    if ((r.held & bit) != 0 || h == o) {
      marks_[b].reset();
      continue;
    }
    r.differ |= bit;
    auto& mark = marks_[b];
    if (mark && mark->host == h && mark->ours == o) {
      r.twice |= bit;
      if (mode_ == FlagHealMode::heal) {
        if ((given_up_ & bit) != 0 || (writing_ & bit) != 0) continue;
        if (tries_[b] >= kTries) {
          given_up_ |= bit;
          give_up.push_back(b);
        } else {
          want.push_back(b);
        }
        continue;
      }
      if (!mark->told) {
        mark->told = true;
        told.push_back(b);
      }
    } else {
      mark = Mark{h, o, false};
    }
  }
  if (!told.empty()) {
    std::string line = "coop: flags: heal: " + std::to_string(told.size()) + " bucket" +
                       (told.size() == 1 ? "" : "s") + " differ (keys";
    for (std::size_t i = 0; i < told.size(); ++i) line += (i == 0 ? " " : "; ") + bucket_text(mine, told[i]);
    line += ") (probe: not asked)";
    lines.push_back(std::move(line));
  }
  // Heal: one ask for every bucket due, at most one per kAskEveryUs (the server's limit per guest); a bucket not
  // asked now is asked at the next digest (its mark stays).
  if (!want.empty() && (ask_us_ == 0 || now_us - ask_us_ >= kAskEveryUs)) {
    ask_us_ = now_us == 0 ? 1 : now_us;
    std::string line = "coop: flags: heal: " + std::to_string(want.size()) + " bucket" +
                       (want.size() == 1 ? "" : "s") + " differed twice: asked (keys";
    for (std::size_t i = 0; i < want.size(); ++i) {
      const std::uint8_t b = want[i];
      ++tries_[b];
      asked_[b] = Asked{mine.keys[b]};
      line += (i == 0 ? " " : "; ") + bucket_text(mine, b) + " try " + std::to_string(tries_[b]) + " of " +
              std::to_string(kTries);
    }
    line += ")";
    lines.push_back(std::move(line));
    r.ask = std::move(want);
  }
  if (!give_up.empty()) {
    std::string line = "coop: flags: heal: given up after " + std::to_string(kTries) + " asks: keys";
    for (std::size_t i = 0; i < give_up.size(); ++i) line += (i == 0 ? " " : "; ") + bucket_text(mine, give_up[i]);
    lines.push_back(std::move(line));
  }
  if (r.differ == 0 && (equal_told_us_ == 0 || now_us - equal_told_us_ >= kEqualLineUs)) {
    equal_told_us_ = now_us == 0 ? 1 : now_us;
    lines.push_back("coop: flags: heal: digests equal (" + std::to_string(host.count) + " flags, " +
                    std::to_string(std::popcount(r.held)) + " buckets held)");
  }
  return r;
}

}  // namespace coop::host
