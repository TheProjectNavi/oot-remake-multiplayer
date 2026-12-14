// SPDX-License-Identifier: GPL-3.0-or-later
// coop_mod_labels.h: the labels' plan and log, pure.
#include "coop_mod_labels.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace CoopModLabels {

Plan PlanLabels(const std::vector<CoopModPlugins::Label>& labels,
                const std::vector<std::optional<std::array<float, 3>>>& placed, const char* hide) {
    Plan plan;
    plan.state.assign(labels.size(), State());
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (hide != nullptr) {
            plan.state[i] = hide;
        } else if (i >= placed.size() || !placed[i] || !std::isfinite((*placed[i])[0]) ||
                   !std::isfinite((*placed[i])[1]) || !std::isfinite((*placed[i])[2])) {
            plan.state[i] = kBehind;
        } else {
            order.push_back(i);
        }
    }
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return (*placed[a])[2] < (*placed[b])[2]; });
    for (const std::size_t i : order) {
        const auto& l = labels[i];
        plan.spots.push_back({l.text, (*placed[i])[0], (*placed[i])[1], 1.0f, l.rgb & 0xFFFFFFu, ""});
        plan.label_of.push_back(i);
    }
    return plan;
}

void TakeFates(Plan& plan, const std::vector<CoopNativeTags::LabelFate>& fates) {
    using F = CoopNativeTags::LabelFate;
    for (std::size_t s = 0; s < plan.label_of.size(); ++s) {
        State& st = plan.state[plan.label_of[s]];
        if (s >= fates.size()) {
            st = kTitleOrLoad;   // (no balloon screen: the title or a load)
            continue;
        }
        switch (fates[s]) {
            case F::shown: st.clear(); break;
            case F::off_picture: st = kOffPicture; break;
            case F::in_hud: st = kInHud; break;
            case F::over_cap: st = kOverCap; break;
            case F::bad: st = kOffPicture; break;   // (a point the step could not use)
        }
    }
}

std::vector<std::string> Log::Update(const std::vector<CoopModPlugins::LabelGone>& gone,
                                     const std::vector<CoopModPlugins::Label>& labels,
                                     const std::vector<State>& state, std::uint64_t now_ms) {
    std::vector<std::string> lines;
    for (const auto& g : gone) {
        const auto it = entries_.find({g.mod, g.slot});
        if (it == entries_.end()) continue;   // (set and taken away before it was ever logged)
        it->second.want = g.why;
        it->second.gone = true;
    }
    std::size_t shown = 0, over = 0;
    std::vector<std::pair<std::size_t, std::uint32_t>> now;
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto key = std::make_pair(labels[i].mod, labels[i].slot);
        Entry& e = entries_[key];
        e.mod_id = labels[i].mod_id;
        e.want = i < state.size() ? state[i] : State(kOffPicture);
        e.gone = false;
        shown += e.want.empty();
        over += e.want == kOverCap;
        now.push_back(key);
    }
    for (auto it = entries_.begin(); it != entries_.end();) {
        Entry& e = it->second;
        const bool here = std::find(now.begin(), now.end(), it->first) != now.end();
        if (!here && !e.gone) {   // (gone with no word why: taken without a line)
            it = entries_.erase(it);
            continue;
        }
        if ((!e.said || *e.said != e.want) && (!e.said || now_ms - e.said_ms >= kEveryMs)) {
            lines.push_back("mod " + e.mod_id + ": label " + std::to_string(it->first.second) +
                            (e.want.empty() ? std::string(" shown") : " hidden (" + e.want + ")"));
            e.said = e.want;
            e.said_ms = now_ms;
        }
        if (e.gone && e.said && *e.said == e.want) {
            it = entries_.erase(it);
            continue;
        }
        ++it;
    }
    if ((shown != said_shown_ || over != said_over_) && (!summary_ms_ || now_ms - *summary_ms_ >= kEveryMs)) {
        lines.push_back("labels: " + std::to_string(shown) + " shown, " + std::to_string(over) + " over the cap");
        said_shown_ = shown, said_over_ = over;
        summary_ms_ = now_ms;
    }
    return lines;
}

}  // namespace CoopModLabels
