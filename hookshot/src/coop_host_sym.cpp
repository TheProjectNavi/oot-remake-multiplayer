// SPDX-License-Identifier: GPL-3.0-or-later
// coop_host_sym.h: the game's own functions by name, host_sym first, the exe after (design-longshot4-p4 R1).
#include "coop_host_sym.h"

#include <atomic>
#include <cstddef>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace CoopHostSym {
namespace {
std::atomic<HostSymFn> g_host_sym{nullptr};
}  // namespace

HostSymFn FromApi(const HosCoopApi* api) {
    if (api == nullptr || api->size < offsetof(HosCoopApi, host_sym) + sizeof(api->host_sym)) return nullptr;
    return api->host_sym;
}

void Bind(const HosCoopApi* api) { g_host_sym.store(FromApi(api), std::memory_order_release); }

void* FromExe(const char* name) {
#ifdef _WIN32
    const HMODULE exe = GetModuleHandleW(nullptr);
    return exe != nullptr ? reinterpret_cast<void*>(GetProcAddress(exe, name)) : nullptr;
#else
    return dlsym(RTLD_DEFAULT, name);
#endif
}

void* FindWith(HostSymFn host_sym, ExeSymFn exe, const char* name) {
    if (name == nullptr) return nullptr;
    if (host_sym != nullptr) {
        if (void* f = host_sym(name)) return f;
    }
    return exe != nullptr ? exe(name) : nullptr;
}

void* Find(const char* name) { return FindWith(g_host_sym.load(std::memory_order_acquire), &FromExe, name); }

}  // namespace CoopHostSym
