// Tests for design-form-buttons-0143 phase 2's rules between the enemy forms and the revive (lichii/hook/coop_pad_claims.h).
#include <doctest/doctest.h>

#include "coop_pad_claims.h"

using namespace CoopPadClaims;

TEST_CASE("pad claims R3: the forms button is not armed while the revive hold counts") {
    CHECK(OpenerArmed(true, false));
    CHECK_FALSE(OpenerArmed(true, true));
    CHECK_FALSE(OpenerArmed(false, false));
    CHECK_FALSE(OpenerArmed(false, true));
}

TEST_CASE("pad claims R4: a form is frozen by a stun or a revive hold, one no-input path") {
    CHECK_FALSE(FormFrozen(false, false));
    CHECK(FormFrozen(true, false));
    CHECK(FormFrozen(false, true));
    CHECK(FormFrozen(true, true));
}

TEST_CASE("pad claims R5a: B counts for the revive only while the strip is closed") {
    CHECK(ReviveButton(true, false));
    CHECK_FALSE(ReviveButton(true, true));
    CHECK_FALSE(ReviveButton(false, false));
    CHECK_FALSE(ReviveButton(false, true));
}

TEST_CASE("pad claims R5a: the B that closed the strip stays the strip's until let go (no ring on the next read)") {
    ReviveGate g;
    CHECK(g.Step(true, false));         // (strip closed: B is the revive's)
    CHECK_FALSE(g.Step(false, false));
    CHECK_FALSE(g.Step(true, true));    // B pressed with the strip open: its cancel
    CHECK_FALSE(g.Step(true, false));   // the strip closed, B still held: not a revive
    CHECK_FALSE(g.Step(true, false));
    CHECK_FALSE(g.Step(false, false));  // let go
    CHECK(g.Step(true, false));         // a new press beside the downed teammate revives
    CHECK_FALSE(g.Step(true, true));    // a revive B held when the strip shows: the strip's from then on
    CHECK_FALSE(g.Step(true, false));
}

TEST_CASE("pad claims: a claim holds while refreshed, reads false kFreshMs after its last set") {
    Claim c;
    CHECK_FALSE(c.On(0));
    c.Set(true, 1000);
    CHECK(c.On(1000));
    CHECK(c.On(1000 + kFreshMs - 1));
    CHECK_FALSE(c.On(1000 + kFreshMs));  // (the frame stopped: co-op ended, nothing set it again)
    c.Set(true, 2000);
    c.Set(false, 2016);
    CHECK_FALSE(c.On(2016));
    // (one read late across threads: the claim set this frame is seen by the next pad read; accepted, design 7.)
    SetReviveHeld(true);
    CHECK(ReviveHeld());
    SetReviveHeld(false);
    CHECK_FALSE(ReviveHeld());
    SetStripOpen(true);
    CHECK(StripOpen());
    SetStripOpen(false);
    CHECK_FALSE(StripOpen());
}
