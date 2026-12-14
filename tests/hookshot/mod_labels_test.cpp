// SPDX-License-Identifier: GPL-3.0-or-later
// The code mods' labels (hookshot/src/coop_mod_labels.h, mod API v5): hide reasons, the nearest first across mods,
// what the step made of each, and the log lines once per change and at most one a second.
#include <doctest/doctest.h>

#include <array>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "coop_mod_labels.h"
#include "coop_mod_plugins.h"
#include "coop_native_tags.h"

namespace {

namespace L = CoopModLabels;
using CoopModPlugins::Label;
using CoopModPlugins::LabelGone;
using Placed = std::vector<std::optional<std::array<float, 3>>>;
using F = CoopNativeTags::LabelFate;

Label Make(std::size_t mod, std::uint32_t slot, const std::string& text, std::uint32_t rgb = 0x40C0FF) {
    Label l;
    l.mod = mod;
    l.mod_id = mod == 0 ? "alpha" : "bee";
    l.slot = slot;
    l.text = text;
    l.rgb = rgb;
    return l;
}

template <typename... Ls>
std::vector<Label> List(Ls... ls) {
    std::vector<Label> out;
    (out.push_back(ls), ...);
    return out;
}

}  // namespace

TEST_CASE("mod labels: a hide reason hides every label, nothing handed to the step") {
    const std::vector<Label> labels = List(Make(0, 0, "a"), Make(1, 2, "b"));
    for (const char* why : {L::kTitleOrLoad, L::kMenu, L::kEvent, L::kNoCamera}) {
        const auto plan = L::PlanLabels(labels, {}, why);
        CHECK(plan.spots.empty());
        CHECK(plan.state == std::vector<L::State>{why, why});
    }
}

TEST_CASE("mod labels: behind the camera left out, the rest nearest first, ties by load order then slot") {
    const std::vector<Label> labels = {Make(0, 0, "far"), Make(0, 1, "behind"), Make(0, 5, "tie-a5"),
                                       Make(1, 0, "near", 0xAA123456u), Make(1, 1, "tie-b1")};
    const Placed placed = {std::array<float, 3>{10, 20, 900.0f}, std::nullopt, std::array<float, 3>{30, 40, 300.0f},
                           std::array<float, 3>{50, 60, 100.0f}, std::array<float, 3>{70, 80, 300.0f}};
    const auto plan = L::PlanLabels(labels, placed, nullptr);
    REQUIRE(plan.spots.size() == 4);
    CHECK(plan.spots[0].name == "near");
    CHECK(plan.spots[0].x == 50.0f);
    CHECK(plan.spots[0].y == 60.0f);
    CHECK(plan.spots[0].rgb == 0x123456u);
    CHECK(plan.spots[0].alpha == 1.0f);
    CHECK(plan.spots[1].name == "tie-a5");
    CHECK(plan.spots[2].name == "tie-b1");
    CHECK(plan.spots[3].name == "far");
    CHECK(plan.label_of == std::vector<std::size_t>{3, 2, 4, 0});
    CHECK(plan.state[1] == L::kBehind);
    // not finite from the camera: behind too
    const auto odd = L::PlanLabels({Make(0, 0, "x")}, {std::array<float, 3>{std::numeric_limits<float>::infinity(), 0, 1}}, nullptr);
    CHECK(odd.spots.empty());
    CHECK(odd.state[0] == L::kBehind);
}

TEST_CASE("mod labels: two mods share 8 shown in all, nearest first whichever the mod") {
    std::vector<Label> labels;
    Placed placed;
    for (std::uint32_t i = 0; i < 6; ++i) {   // alpha's at depths 10, 30, .. ; bee's at 20, 40, ..
        labels.push_back(Make(0, i, "a" + std::to_string(i)));
        placed.push_back(std::array<float, 3>{100.0f + i * 150.0f, 400.0f, 10.0f + i * 20.0f});
    }
    for (std::uint32_t i = 0; i < 6; ++i) {
        labels.push_back(Make(1, i, "b" + std::to_string(i)));
        placed.push_back(std::array<float, 3>{120.0f + i * 150.0f, 500.0f, 20.0f + i * 20.0f});
    }
    auto plan = L::PlanLabels(labels, placed, nullptr);
    std::vector<F> fates;
    CoopNativeTags::PlanParts({}, 1280, 720, {}, plan.spots, &fates);
    L::TakeFates(plan, fates);
    int shown = 0;
    for (const auto& s : plan.state) shown += s.empty();
    CHECK(shown == 8);
    // the 4 farthest (alpha 4, 5 at 90, 110; bee 4, 5 at 100, 120) are over the cap
    CHECK(plan.state[4] == L::kOverCap);
    CHECK(plan.state[5] == L::kOverCap);
    CHECK(plan.state[10] == L::kOverCap);
    CHECK(plan.state[11] == L::kOverCap);
    CHECK(plan.state[3].empty());
    CHECK(plan.state[9].empty());
}

TEST_CASE("mod labels: the step's fates become the labels' states, no balloon screen is the title or a load") {
    const std::vector<Label> labels = {Make(0, 0, "a"), Make(0, 1, "b"), Make(0, 2, "c"), Make(0, 3, "d"), Make(0, 4, "e")};
    const Placed placed(5, std::array<float, 3>{1, 2, 3});
    auto plan = L::PlanLabels(labels, placed, nullptr);
    L::TakeFates(plan, {F::shown, F::off_picture, F::in_hud, F::over_cap, F::bad});
    CHECK(plan.state == std::vector<L::State>{"", L::kOffPicture, L::kInHud, L::kOverCap, L::kOffPicture});
    plan = L::PlanLabels(labels, placed, nullptr);
    L::TakeFates(plan, {});
    CHECK(plan.state == std::vector<L::State>(5, L::kTitleOrLoad));
}

TEST_CASE("mod labels: a line on each change, at most one a second per label (its newest state), and the counts") {
    L::Log log;
    CHECK(log.Idle());
    const std::vector<Label> one = List(Make(0, 3, "a"));
    auto lines = log.Update({}, one, {""}, 1000);
    CHECK(lines == std::vector<std::string>{"mod alpha: label 3 shown", "labels: 1 shown, 0 over the cap"});
    CHECK(log.Update({}, one, {""}, 1016).empty());   // the same again: nothing
    // hidden then shown again within the second: no line (it is shown, as last said)
    CHECK(log.Update({}, one, {L::kMenu}, 1100).empty());
    CHECK(log.Update({}, one, {""}, 1200).empty());
    // hidden and still hidden when the second is up: one line, the newest why
    CHECK(log.Update({}, one, {L::kMenu}, 1300).empty());
    CHECK(log.Update({}, one, {L::kNoCamera}, 1500).empty());
    lines = log.Update({}, one, {L::kNoCamera}, 2000);
    CHECK(lines == std::vector<std::string>{"mod alpha: label 3 hidden (no camera)", "labels: 0 shown, 0 over the cap"});
    CHECK_FALSE(log.Idle());
    // cleared: one line, then nothing left to say
    lines = log.Update({{0, "alpha", 3, "cleared"}}, {}, {}, 3100);
    CHECK(lines == std::vector<std::string>{"mod alpha: label 3 hidden (cleared)"});
    CHECK(log.Idle());
    CHECK(log.Update({}, {}, {}, 5000).empty());
}

TEST_CASE("mod labels: over the cap counted, a label set and taken away before any line says nothing") {
    L::Log log;
    const std::vector<Label> two = List(Make(0, 0, "a"), Make(1, 0, "b"));
    auto lines = log.Update({}, two, {"", L::kOverCap}, 0);
    CHECK(lines == std::vector<std::string>{"mod alpha: label 0 shown", "mod bee: label 0 hidden (over the cap)",
                                            "labels: 1 shown, 1 over the cap"});
    CHECK(log.Update({{0, "alpha", 5, "cleared"}}, two, {"", L::kOverCap}, 10).empty());
    // a scene change drops both: one line each, at once only if their second is up
    lines = log.Update({{0, "alpha", 0, L::kSceneChange}, {1, "bee", 0, L::kSceneChange}}, {}, {}, 500);
    CHECK(lines.empty());
    lines = log.Update({}, {}, {}, 1000);
    CHECK(lines == std::vector<std::string>{"mod alpha: label 0 hidden (scene change)",
                                            "mod bee: label 0 hidden (scene change)",
                                            "labels: 0 shown, 0 over the cap"});
    CHECK(log.Idle());
}

TEST_CASE("mod labels: label_set's text check is Clean's: refused exactly when nothing is left once cleaned") {
    for (const std::string& text : {std::string("a"), std::string("\x0E"), std::string("\x0E\x01\x7F"),
                                   std::string("\xC3"), std::string(" "), std::string("\x0E" "b"),
                                   std::string("\xE2\x99\xAA")}) {
        CHECK(CoopModPlugins::LabelTextProblem(text.c_str()).empty() ==
              !CoopNativeTags::Clean(text, CoopNativeTags::kNameBytes).empty());
    }
    CHECK(CoopModPlugins::LabelTextProblem(nullptr) == "no text");
    CHECK(CoopModPlugins::LabelTextProblem(std::string(48, 'x').c_str()).empty());
    CHECK(CoopModPlugins::LabelTextProblem(std::string(49, 'x').c_str()) == "longer than 48 bytes");
}
