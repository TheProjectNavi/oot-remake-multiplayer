// SPDX-License-Identifier: GPL-3.0-or-later
//
// Enemy forms, the pure part (coop_enemy_forms.h).

#include "coop_enemy_forms.h"

#include <algorithm>
#include <cmath>

namespace CoopEnemyForms {

std::optional<std::string_view> FormActorFor(std::string_view enemy, const std::set<std::string>& pack_forms) {
    for (const Form& f : kForms) {
        if (f.enemy == enemy && pack_forms.contains(std::string(f.actor))) {
            return f.actor;
        }
    }
    return std::nullopt;
}

std::set<std::string> PackFormsIn(std::string_view manifest) {
    // tools/puppet_pack/build.py: "forms": [{"actor": "CoopForm_<Enemy>", "from": ..., ...}], only in a pack made
    // with --enemy-forms. A name counts only after the "forms" key (the same name nowhere else in the manifest).
    std::set<std::string> out;
    const std::size_t key = manifest.find("\"forms\"");
    if (key == std::string_view::npos) {
        return out;
    }
    const std::string_view rest = manifest.substr(key);
    for (const Form& f : kForms) {
        const std::string quoted = "\"" + std::string(f.actor) + "\"";
        if (rest.find(quoted) != std::string_view::npos) {
            out.insert(std::string(f.actor));
        }
    }
    return out;
}

bool HoldToggle::Step(bool held, std::uint64_t now_ms) {
    if (!held) {
        since_ms_.reset();
        fired_ = false;
        return false;
    }
    if (!since_ms_) {
        since_ms_ = now_ms;
    }
    if (!fired_ && now_ms - *since_ms_ >= kHoldMs) {
        fired_ = true;
        return true;
    }
    return false;
}

bool DownArmed(const ArmWorld& w) {
    if (w.form_on) {
        return true;
    }
    if (!w.switch_on || !w.form_in_pack || !w.killed || !w.in_play || w.event || w.menu) {
        return false;
    }
    if (w.link_known) {
        return (w.child || w.adult_ok) && w.link_life && *w.link_life > 0;
    }
    return (w.adult_ok || !w.reading_adult.value_or(false)) && w.reading_life.value_or(1) > 0;
}

DownButton::Out DownButton::Step(bool held, std::uint64_t now_ms, bool armed) {
    Out out;
    if (!armed) {
        // The game's as it comes; a hold under way is dropped, so arming again starts afresh.
        hold_.Reset();
        fired_ = held;  // (still held when armed again: that hold is the game's, not a toggle)
        out.down = held;
        return out;
    }
    if (fired_ && held && !hold_.Started()) {
        out.down = true;  // (a hold that began unarmed stays the game's until let go)
        return out;
    }
    out.toggle = hold_.Step(held, now_ms);
    if (out.toggle) {
        fired_ = true;
    }
    // Every press is the game's at once (a short tap the same read it comes); only the rest of a hold that toggled
    // (the form change itself) is not, so leaving the form never hands Link a held D-pad Down.
    out.down = held && !fired_;
    if (!held) {
        fired_ = false;
    }
    return out;
}

// P1's Stalchild timings are its row's (the tests use the constants).
static_assert(kKinds[0].attack_ms == Driver::kAttackMs && kKinds[0].a_ms == Driver::kSinkMs);
static_assert(kKinds[0].attack == verb::kBasicAttack && kKinds[0].a_verb == verb::kDisappear &&
              kKinds[0].a_back == verb::kAppear && kKinds[0].walk == verb::kWalk && kKinds[0].run == verb::kRun);

std::optional<Move> Driver::Press(std::int32_t v, bool start_over, const std::array<float, 3>& at, const Pad& pad) {
    Move m;
    m.verb = v;
    m.start_over = start_over;
    if (kind_->places) {
        // Where the enemy's own AI puts its foe (every ask node's TargetPos): ahead along the stick, else the way
        // the last walk went, else the camera's forward; none known: its own place (it stays facing as it is).
        const float length = std::sqrt(pad.stick_x * pad.stick_x + pad.stick_y * pad.stick_y);
        std::optional<float> yaw;
        if (length >= kDeadZone) {
            yaw = pad.camera_yaw + std::atan2(pad.stick_x, pad.stick_y);
        } else if (last_yaw_) {
            yaw = last_yaw_;
        } else {
            yaw = pad.face_yaw;
        }
        const float r = yaw ? kind_->reach_m : 0.0f;
        const float y = yaw.value_or(0.0f);
        m.place = std::array<float, 3>{at[0] + r * std::sin(y), at[1], at[2] + r * std::cos(y)};
    }
    asked_ = m;
    return asked_;
}

std::optional<Move> Driver::Step(const Pad& pad, const std::array<float, 3>& at, std::uint64_t now_ms) {
    if (retry_) {
        asked_ = retry_;
        retry_.reset();
        return asked_;
    }
    const Kind& k = *kind_;
    // A, B or R starts a move even while the stick is held; a move asked while an attack or a sink still plays is
    // only the next press (the game's own verb ends the swing; the kind's time keeps a walk from cutting it).
    if (k.a_press == APress::hide && k.a_verb != 0 && pad.sink && now_ms >= busy_until_ms_) {
        Move m;
        m.verb = sunk_ ? k.a_back : k.a_verb;
        asked_ = m;
        return asked_;
    }
    if (sunk_) {
        return std::nullopt;  // under the ground: only A brings it up (the game's Stalchild walks only above)
    }
    if (now_ms >= busy_until_ms_) {
        if (pad.attack && k.attack != 0) {
            return Press(k.attack, moving_ == k.attack, at, pad);
        }
        if (k.a_press == APress::move && pad.sink && k.a_verb != 0) {
            return Press(k.a_verb, moving_ == k.a_verb, at, pad);
        }
        if (pad.second && k.r_verb != 0) {
            return Press(k.r_verb, moving_ == k.r_verb, at, pad);
        }
    }
    if (now_ms < busy_until_ms_) {
        return std::nullopt;
    }
    const float length = std::sqrt(pad.stick_x * pad.stick_x + pad.stick_y * pad.stick_y);
    if (length < kDeadZone) {
        if (moving_ == verb::kWait) {
            return std::nullopt;
        }
        asked_ = Move{};
        return asked_;
    }
    // The stick on the camera's ground plane: forward is the camera's yaw, right is a quarter turn clockwise.
    const float yaw = pad.camera_yaw + std::atan2(pad.stick_x, pad.stick_y);
    Move m;
    m.verb = length >= kRunAt && k.run != 0 ? k.run : k.walk;
    if (moving_ == m.verb && walk_yaw_ && now_ms - walk_at_ms_ < kReaskMs) {
        float turn = std::fabs(yaw - *walk_yaw_);
        turn = std::fmod(turn, 6.2831853f);
        if (turn > 3.1415927f) {
            turn = 6.2831853f - turn;
        }
        if (turn < kReaskTurnRad) {
            return std::nullopt;  // the same walk goes on (see kReaskMs)
        }
    }
    m.place = std::array<float, 3>{at[0] + kStrideM * std::sin(yaw), at[1], at[2] + kStrideM * std::cos(yaw)};
    asked_ = m;
    asked_yaw_ = yaw;
    return asked_;
}

void Driver::Answer(bool taken, std::uint64_t now_ms) {
    if (!asked_) {
        return;
    }
    if (!taken) {
        retry_ = asked_;
        asked_.reset();
        return;
    }
    const Kind& k = *kind_;
    const std::int32_t v = asked_->verb;
    moving_ = v;
    const bool walk = v == k.walk || (k.run != 0 && v == k.run);
    if (walk) {
        walk_yaw_ = asked_yaw_;
        walk_at_ms_ = now_ms;
        last_yaw_ = asked_yaw_;
    } else {
        walk_yaw_.reset();
    }
    if (v == k.attack && k.attack != 0) {
        busy_until_ms_ = now_ms + k.attack_ms;
    } else if (k.a_press == APress::hide && k.a_verb != 0 && (v == k.a_verb || v == k.a_back)) {
        sunk_ = v == k.a_verb;
        busy_until_ms_ = now_ms + k.a_ms;
    } else if (k.a_press == APress::move && v == k.a_verb && k.a_verb != 0) {
        busy_until_ms_ = now_ms + k.a_ms;
    } else if (v == k.r_verb && k.r_verb != 0) {
        busy_until_ms_ = now_ms + k.r_ms;
    }
    asked_.reset();
}

std::optional<Stick> StickOnGround(const std::array<float, 16>& m, float stick_x, float stick_y) {
    for (const float v : m) {
        if (!std::isfinite(v)) {
            return std::nullopt;
        }
    }
    if (!std::isfinite(stick_x) || !std::isfinite(stick_y)) {
        return std::nullopt;
    }
    // (As MoveAxes: forward from the w row, right from the x row less its part along forward.)
    double fx = m[12], fz = m[14];
    const double fl = std::hypot(fx, fz);
    if (!(fl > 1e-6)) {
        return std::nullopt;
    }
    fx /= fl, fz /= fl;
    double rx = m[0], rz = m[2];
    const double along = rx * fx + rz * fz;
    rx -= along * fx, rz -= along * fz;
    const double rl = std::hypot(rx, rz);
    if (!(rl > 1e-6 * std::max(1.0, std::hypot(static_cast<double>(m[0]), static_cast<double>(m[2]))))) {
        return std::nullopt;
    }
    rx /= rl, rz /= rl;
    const double length = std::min(1.0, std::hypot(static_cast<double>(stick_x), static_cast<double>(stick_y)));
    Stick s;
    s.length = static_cast<float>(length);
    const double dx = stick_x * rx + stick_y * fx, dz = stick_x * rz + stick_y * fz;
    s.yaw = static_cast<float>(std::hypot(dx, dz) > 1e-9 ? std::atan2(dx, dz) : std::atan2(fx, fz));
    return s;
}

std::string_view LeaveName(Leave l) {
    switch (l) {
    case Leave::none: return "none";
    case Leave::not_made: return "the form actor was not made";
    case Leave::no_driver: return "the form's AI named no node to ask moves with";
    case Leave::button: return "the form button";
    case Leave::link_dead: return "Link's life ran out";
    case Leave::form_gone: return "the form's actor went";
    case Leave::do_action: return "a door, ladder, crawlspace or talk";
    case Leave::event: return "an event";
    case Leave::scene: return "a scene change";
    case Leave::void_out: return "a void out";
    case Leave::switch_off: return "forms turned off";
    }
    return "?";
}

Leave LeaveFor(const World& w) {
    // Order: what the game does to Link first (his death, the void, the scene, an event), then the player's own.
    if (!w.switch_on) {
        return Leave::switch_off;
    }
    if (w.link_life && *w.link_life <= 0) {
        return Leave::link_dead;
    }
    if (w.void_out) {
        return Leave::void_out;
    }
    if (w.scene_changed) {
        return Leave::scene;
    }
    if (w.event) {
        return Leave::event;
    }
    if (!w.form_live) {
        return Leave::form_gone;
    }
    if (SendsBackToLink(w.do_action)) {
        return Leave::do_action;
    }
    if (w.toggle) {
        return Leave::button;
    }
    return Leave::none;
}

NoStart CanStart(const StartWorld& w) {
    if (!w.switch_on) {
        return NoStart::switch_off;
    }
    if (!w.form_in_pack) {
        return NoStart::not_in_pack;
    }
    if (!w.killed) {
        return NoStart::not_killed;
    }
    if (!w.link_life || *w.link_life <= 0) {
        return NoStart::dead;
    }
    if (w.event) {
        return NoStart::event;
    }
    if (w.menu) {
        return NoStart::menu;
    }
    if (!w.on_ground) {
        return NoStart::in_air;
    }
    if (!w.child && !w.adult_ok) {
        return NoStart::adult;
    }
    return NoStart::none;
}

std::string_view NoStartName(NoStart n) {
    switch (n) {
    case NoStart::none: return "none";
    case NoStart::switch_off: return "forms are off";
    case NoStart::not_in_pack: return "the puppet pack has no form actor (made before forms, or with them off)";
    case NoStart::not_killed: return "no enemy of this kind killed on this save yet";
    case NoStart::event: return "an event";
    case NoStart::menu: return "a menu";
    case NoStart::in_air: return "not on the ground";
    case NoStart::adult: return "adult Link (this form is the child's: the Stalchild)";
    case NoStart::dead: return "no life";
    }
    return "?";
}

Hearts::Out Hearts::Step(std::optional<std::int32_t> form_life) {
    Out out;
    if (!form_life) {
        return out;
    }
    if (!raised_) {
        raised_ = true;
        out.write_form = kFormLife;
        return out;
    }
    if (!base_) {
        if (*form_life > 0) {
            base_ = *form_life;  // (what the game kept of kFormLife)
        }
        return out;
    }
    if (*form_life < *base_) {
        out.hurt_link = *base_ - std::max(*form_life, std::int32_t{0});
        out.write_form = *base_;
    } else if (*form_life > *base_) {
        base_ = *form_life;
    }
    return out;
}

Session::Out Session::Step(const In& in, std::uint64_t now_ms) {
    Out out;
    bool started = false;
    if (state_ == State::off) {
        if (in.toggle) {
            started = true;
            const NoStart why = in.link_known ? CanStart(in.start) : NoStart::event;
            if (why != NoStart::none) {
                out.refused = why;
                return out;
            }
            state_ = State::making;
            since_ms_ = now_ms;
            at_ = in.link;
            scene_ = in.scene;
            ++epoch_;
        } else {
            return out;
        }
    }
    World w;
    w.toggle = in.toggle && !started;  // (a second hold while it is being made: back to Link too)
    w.link_life = in.start.link_life;
    w.form_live = state_ == State::making || in.form_live;
    w.do_action = state_ == State::live ? in.do_action : action::kNone;
    w.event = in.start.event;
    w.scene_changed = in.scene != scene_;
    w.switch_on = in.start.switch_on;
    Leave left = LeaveFor(w);
    if (left == Leave::none && state_ == State::making) {
        if (in.form_live && in.node) {
            state_ = State::live;
        } else if (in.form_live && now_ms - since_ms_ >= kMakeMs + kNodeMs) {
            left = Leave::no_driver;
        } else if (!in.form_live && now_ms - since_ms_ >= kMakeMs) {
            left = Leave::not_made;
        }
    }
    if (left != Leave::none) {
        state_ = State::off;
        out.left = left;
        return out;
    }
    out.want = true;
    out.epoch = epoch_;
    out.at = at_;
    return out;
}

bool NoHit::Marked(std::uint64_t body, std::uint32_t before) {
    if (!Ours(body)) {
        ours_.push_back(body);
    }
    return before == 0;
}

bool NoHit::Ours(std::uint64_t body) const {
    return std::find(ours_.begin(), ours_.end(), body) != ours_.end();
}

}  // namespace CoopEnemyForms
