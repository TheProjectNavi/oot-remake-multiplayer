// owner8 form control phase 1: the form's controller wants (coop_form_drive.h).
#include "coop_form_drive.h"

#include <algorithm>
#include <cmath>

namespace CoopFormDrive {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg = kPi / 180.0f;

// a - b wrapped to -pi..pi.
float Delta(float a, float b) {
    float d = std::fmod(a - b, 2.0f * kPi);
    if (d > kPi) {
        d -= 2.0f * kPi;
    } else if (d < -kPi) {
        d += 2.0f * kPi;
    }
    return d;
}
}  // namespace

float TurnToward(float from, float to, float max_deg) {
    const float d = Delta(to, from);
    const float m = max_deg * kDeg;
    return from + std::clamp(d, -m, m);
}

float AngleDeg(float a, float b) {
    return std::fabs(Delta(a, b)) / kDeg;
}

std::array<float, 3> DirOf(float yaw) {
    return {std::sin(yaw), 0.0f, std::cos(yaw)};
}

bool CallOk(std::uint64_t main, std::uint64_t vtable, std::uint64_t function, Want want) {
    if (main == 0 || want == Want::none || vtable != main + addr::kControllerVtable) {
        return false;
    }
    return function == main + (want == Want::head ? addr::kSetDir : addr::kSetVelocity);
}

Out Step(const In& in) {
    Out out;
    if (in.busy) {
        return out;
    }
    if (in.held) {
        if (in.hop_now || !in.stick_yaw || !in.facing_yaw || !std::isfinite(*in.stick_yaw) ||
            !std::isfinite(*in.facing_yaw)) {
            return out;  // (a hop kind hops natively; an unread yaw: today's place along the stick, no call)
        }
        const float turn = in.turn_deg > 0.0f ? in.turn_deg : kTurnDegPerFrame;
        out.want = Want::head;
        out.dir = DirOf(TurnToward(*in.facing_yaw, *in.stick_yaw, turn));
        return out;
    }
    if (in.rest_verb) {
        out.want = Want::stop;  // (dir stays 0: slot 0x78 with a zero vector = wanted speed 0)
    }
    return out;
}

std::optional<std::uint32_t> Probe::Step(bool in_run) {
    if (!in_run) {
        frame_.reset();
        return std::nullopt;
    }
    frame_ = frame_ ? *frame_ + 1 : 0;
    if (lines_ >= kLines || std::find(at_.begin(), at_.end(), *frame_) == at_.end()) {
        return std::nullopt;
    }
    ++lines_;
    return frame_;
}

}  // namespace CoopFormDrive
