# The co-op window (`system/squadala`)

A script system mod: co-op's tabs (Multiplayer, Mods) drawn in a window of their own, titled Navi. The co-op module
(`hookshot_coop`) says every row and rule over a local endpoint; this mod only draws them and sends back what the
player does (docs/hookshot.md "The Squadala window"). `tools/squadala_ui_mod.py` copies this folder into the engine
tree as `game/mods/squadala`.

**Settings.** `open`: the key that opens and closes the window (default F2).

**Permissions.** `ipc` (the module's endpoint, `squadala-ui-<pid>`; for system mods only), `ui.window` (its window),
`input.read` (its key), `settings.host` and `mods.host` (the rows it shows). No sites: it hooks nothing in the game.

**Testing.** `Navi.exe mod test game/mods/squadala` runs `test/window.test.ts` on the fake game: the window opens and
closes, and shows the rows the module sends.
