// SPDX-License-Identifier: GPL-3.0-or-later
// The Mods page's edits on Longshot v4 (design-longshot4-p4 2.9 P-A): the module never writes profile.json while the
// game runs; it asks the Squadala window (system/squadala, the only mod with "mods.host") to make the change through
// v4's mods-host, over the squadala-ui pipe:
//   module -> mod  mods_set  {seq, mods:[{id,on}]}  or  {seq, original:"on", own:[ids]}   -> modsHost.setMods
//   module -> mod  mods_move {seq, id, to}   (to: a mod id)                               -> modsHost.edit("moveTo")
//   mod -> module  mods_r    {seq, ok, why, skipped:[ids]}
//   mod -> module  mods_changed {}                   (profileChanged: an edit made anywhere, v4's own Mods tab too)
// The page thread asks (SetMods / Move / OriginalOn) and never waits; the pipe thread sends (TakeJson, from
// Session::Tick) and answers (Answer, from Session::Receive); the page reads what came back at its next build
// (TakeResults, TakeChanged). Rules (review G7 CHANGES 4): the requests are answers in the outbox (never dropped);
// edits only when the connected window's hello had caps "mods" (else ok:false why:"old window" at once); no mods_r
// within kAnswerMs = ok:false why:"no answer". Every call may come from any thread.
#ifndef COOP_MODS_EDITS_H
#define COOP_MODS_EDITS_H
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace CoopModsEdits {

inline constexpr std::uint64_t kAnswerMs = 5000;
inline constexpr const char* kOldWindow = "old window";   // the window's hello had no caps "mods"
inline constexpr const char* kNoAnswer = "no answer";

struct Result {
    std::uint64_t seq = 0;
    bool ok = false;
    std::string why;                    // the ModsHostError word, state().why, "no answer", "old window"
    std::vector<std::string> skipped;   // ids left as they were (Original game: required / no longer installed)
    std::vector<std::string> ids;       // the ids the request was about (the rows that showed "Saving...")
};

class Edits {
public:
    // The page thread: a request, its seq back (never 0).
    // watch: its result is kept for TakeWatched as well (see there).
    std::uint64_t SetMods(const std::vector<std::pair<std::string, bool>>& mods, bool watch = false);
    // to: the id of the mod whose place it takes (mods-host moveTo: those between move one toward where it was)
    std::uint64_t Move(const std::string& id, const std::string& to);
    std::uint64_t OriginalOn(const std::vector<std::string>& own);

    // The pipe thread. The JSON texts of the requests not sent yet (when the window cannot edit, they are answered
    // ok:false why:"old window" instead); then the ones waiting kAnswerMs (sent, or with no window to send them to)
    // answered "no answer".
    std::vector<std::string> TakeJson(bool caps_mods, std::uint64_t now_ms);
    void Expire(std::uint64_t now_ms);
    void Answer(std::uint64_t seq, bool ok, std::string why, std::vector<std::string> skipped);
    void Changed();
    void SetCaps(bool caps_mods);

    // The page thread.
    std::vector<Result> TakeResults();
    bool TakeChanged();                       // a mods_changed or an ok answer came: read profile.json again
    bool Pending(std::string_view id) const;  // a request about it waits for its answer: the row says "Saving..."
    bool CapsMods() const;                    // the window can edit (hello caps "mods")

    // Any thread: a request whose outcome its sender needs besides the page (Original game's restore at a start
    // removes coop-original.txt on ok, design 2.9 P-A), asked with SetMods(..., watch = true): TakeWatched gives its
    // result once it is done (the page still gets it from TakeResults too), nullopt while it waits.
    std::optional<Result> TakeWatched(std::uint64_t seq);

private:
    struct Request {
        std::uint64_t seq = 0;
        std::string json;
        std::vector<std::string> ids;
        bool sent = false;
        std::uint64_t sent_ms = 0;
        std::uint64_t seen_ms = 0;   // the first Expire that saw it unsent (no window to send it to yet)
    };
    std::uint64_t Add(std::string json_tail, std::vector<std::string> ids, bool watch = false);   // locked inside
    void Done(std::vector<Request>::iterator it, bool ok, std::string why, std::vector<std::string> skipped);   // locked

    mutable std::mutex mutex_;
    std::uint64_t next_ = 1;
    std::vector<Request> requests_;
    std::vector<Result> results_;
    bool changed_ = false;
    bool caps_ = false;
    std::map<std::uint64_t, std::optional<Result>> watched_;
};

// The module's one queue (the Mods page and the pipe's session share it).
Edits& Global();

}  // namespace CoopModsEdits
#endif
