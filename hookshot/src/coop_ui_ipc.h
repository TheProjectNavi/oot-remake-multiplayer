// SPDX-License-Identifier: GPL-3.0-or-later
// The Squadala window's endpoint (design-longshot4-ui 1.3): one server thread of the module, started with co-op
// (CoopHookshot::Start) and stopped and joined with it (CoopHookshot::Stop). The protocol is coop_ui_ipc_codec.h.
//
// One endpoint per game process (local co-op runs several games on one PC), named by the pid
// (CoopUiIpc::EndpointName): Windows \\.\pipe\squadala-ui-<hi>-<lo>, created for this user only and refusing remote
// clients; elsewhere a unix socket in $XDG_RUNTIME_DIR, else $TMPDIR, else /tmp, mode 0600, removed at stop.
// One client at a time; a client that goes is forgotten (its shown tab hidden) and the next connect is served.
//
// The thread calls the hos_coop_menu exports itself (as Hookshot's menu tick did on v3: they never wait on the game's
// thread, coop_menu_handoff.h), every kTickMs while a client is connected, and waits with no timeout while none is.
// The game's thread never touches the endpoint, and nothing here waits on the game's thread: a stalled or dead mod
// cannot slow the game. Its waits are cancellable (an event on Windows, a wake pipe elsewhere), so Stop is prompt.
#ifndef COOP_UI_IPC_H
#define COOP_UI_IPC_H

#include "coop_ui_ipc_codec.h"

namespace CoopUiIpc {

// Starts the server thread with these menu functions (idempotent). false: the endpoint could not be made (logged once;
// co-op goes on without the window).
bool StartServer(MenuCalls menu);
// The same at a given endpoint name (tests: a name of their own, so a test never meets a running game).
bool StartServerAt(MenuCalls menu, const std::string& name);
// The endpoint the server listens at ("" while none): the pipe's full name on Windows, the socket path elsewhere.
std::string ServingAt();
// Where the server's lines go (the module's log; nullptr: nowhere). Any thread.
using LogFn = void (*)(const char* line);
void SetLog(LogFn log);
// Stops it and waits for the thread (idempotent; also with no server).
void StopServer();

}  // namespace CoopUiIpc

#endif
