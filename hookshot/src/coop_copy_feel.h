// Copy feel (reports/design-copy-feel-guards-0142.md phase 1: count only; hos_coop_copy_feel.h, Hookshot patch 0092).
// The Player's code asks the ONE pad, camera and HUD of this game for rumble, a camera shake and a HUD notice with no
// "is this the viewer's Player" test, so another player's Link (a native copy, a seat's Link) updated in our game would
// rumble our pad, shake our camera and put notices on our HUD. Patch 0092 wraps the three requests; 0089's filter
// calls the module only while a copy context note is open (coop_copy_ctx.h), and the table counts a request made inside
// a note by its kind (copy, seat, named) and names each caller once. Phase 2 refuses a request only once a play has
// counted it (the design's "no guard without a count"); nothing here changes what the game does.
//
// Threads: Count runs on the game's threads and fibers (relaxed atomics, no lock); Now / Line on the frame step.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "hos_coop_copy_feel.h"

namespace CoopCopyFeel {

inline constexpr std::size_t kFeels = 3;
inline constexpr std::size_t kKinds = 3;      // = CoopCopyCtx::kKinds: copy, seat, named (its Kind order)
inline constexpr std::size_t kCallers = 256;  // distinct (request, caller, kind) named in the log (more: counted)

struct Row {
    std::uint32_t id;        // the wrap id (hos_coop_copy_feel.h)
    std::string_view name;   // as the log says it
};
inline constexpr std::array<Row, kFeels> kRows{{
    {HOS_COOP_WRAP_FEEL_RUMBLE, "rumble"},
    {HOS_COOP_WRAP_FEEL_SHAKE, "camera shake"},
    {HOS_COOP_WRAP_FEEL_NOTICE, "HUD notice"},
}};

// The row of a wrap id; nullopt for any other id (a save setter's).
std::optional<std::size_t> RowOf(std::uint32_t id);

// A request from a caller not seen before (for this request and kind): what the log line names.
struct NewCaller {
    std::size_t row = 0;
    std::uint64_t caller = 0;   // the return address (x30) at the request's entry
    std::uint32_t kind = 0;     // the note's kind bits
    std::uint64_t actor = 0;    // the note's actor
};

using Totals = std::array<std::array<std::uint64_t, kKinds>, kFeels>;

class Counters {
public:
    // A request (row) made inside a note (kind index as CoopCopyCtx::KindOf, its bits, its actor) from caller:
    // counted; a (row, caller, kind index) not seen before comes back once.
    std::optional<NewCaller> Count(std::size_t row, std::size_t kind, std::uint32_t bits, std::uint64_t actor,
                                   std::uint64_t caller);
    Totals Now() const;
    std::uint64_t Callers() const { return callers_n_.load(std::memory_order_relaxed); }
    bool CallersFull() const { return callers_full_.load(std::memory_order_relaxed) != 0; }

private:
    std::array<std::array<std::atomic<std::uint64_t>, kKinds>, kFeels> n_{};
    std::array<std::atomic<std::uint64_t>, kCallers> keys_{};
    std::atomic<std::uint64_t> callers_n_{0}, callers_full_{0};
};

// The summary line (totals since the start): "copy ctx: feel (totals): rumble copy 3 seat 0 named 0; camera shake
// ...; HUD notice ...; callers 4". The frame step says it when the totals changed.
std::string Line(const Totals& t, std::uint64_t callers, bool callers_full);

}  // namespace CoopCopyFeel
