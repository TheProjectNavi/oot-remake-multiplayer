// SPDX-License-Identifier: GPL-3.0-or-later
// Row 312 (patch 0062): the lift's mode word for Hookshot's action-prompt guard (coop_lift_prompt.h).
#include "coop_lift_prompt.h"

#include <atomic>

namespace CoopLiftPrompt {
namespace {
// A plain word (Hookshot's C reads it with __atomic_load_n); written here only through std::atomic_ref.
alignas(64) std::uint32_t g_word = 0;
std::atomic_ref<std::uint32_t> TheWord() { return std::atomic_ref<std::uint32_t>(g_word); }
}  // namespace

void Set(Mode mode) { TheWord().store(static_cast<std::uint32_t>(mode), std::memory_order_relaxed); }

Mode Get() { return static_cast<Mode>(TheWord().load(std::memory_order_relaxed)); }

const std::uint32_t* Word() { return &g_word; }

}  // namespace CoopLiftPrompt
