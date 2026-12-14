// SPDX-License-Identifier: GPL-3.0-or-later
// The game's own functions for the module, by name (design-longshot4-p4 R1, patch-v4 0022). Longshot v4 exports no
// hos_coop_* names from the exe (its Linux link lists only its own), so its bridge hands them through
// HosCoopApi.host_sym; a v3 game (0.13.6) has no host_sym and exports them from the exe (GetProcAddress on the exe,
// dlsym(RTLD_DEFAULT) on Linux). Find asks host_sym first and the exe only when the table has no host_sym or it says
// nullptr, so one module works on both games. Every finder of a host function by name goes through here.
#pragma once

#include "hos_coop_api.h"

namespace CoopHostSym {

using HostSymFn = void* (*)(const char* name);
using ExeSymFn = void* (*)(const char* name);

// The table's host_sym when it has one (size covers it and it is set); nullptr for an older table or none.
HostSymFn FromApi(const HosCoopApi* api);
// Keeps api's host_sym for Find (hos_coop_start, once the table is accepted); nullptr forgets it.
void Bind(const HosCoopApi* api);
// `name` from the bound host_sym, else from the exe; nullptr when neither has it.
void* Find(const char* name);
// The rule itself, for tests: host_sym first (when given), then exe (when given).
void* FindWith(HostSymFn host_sym, ExeSymFn exe, const char* name);
// The exe's own lookup (GetProcAddress on the exe / dlsym(RTLD_DEFAULT)): Find's fallback.
void* FromExe(const char* name);

}  // namespace CoopHostSym
