// SPDX-License-Identifier: GPL-3.0-or-later
//
// lift-anim-0131: the carried pose's rules (coop_carried_pose.h). Our own carried Link's hold (Body) was removed by
// design-carry-free-actions P3; the third game's carriers (Carriers) are header-only.

#include "coop_carried_pose.h"

#include "coop_lift_player.h"

namespace CoopCarriedPose {

static_assert(kPose == CoopLiftPlayer::kCarriedPose, "the name older builds send for a carried player");

}  // namespace CoopCarriedPose
