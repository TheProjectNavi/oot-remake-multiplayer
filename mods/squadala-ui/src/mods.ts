// The Mods page's edits on Longshot v4 (design-longshot4-p4 2.9 P-A; the module's side is hookshot/src/coop_mods_edits.h).
// The module never writes profile.json while the game runs: it asks this window, the one mod of ours holding
// "mods.host", to make the change through v4's longshot/mods-host:
//   mods_set {seq, mods:[{id,on}]}                -> setMods, as is (a required row: refused; a gone one: unknown_mod)
//   mods_set {seq, original:"on", own:[ids]}      -> every row that is on and not required, not system, not ours: off
//                                                    (Original game OFF is a plain mods list, from coop-original.txt)
//   mods_move {seq, id, to}                       -> edit("moveTo", {id, to})  (`to`: the id of the mod whose place)
//   answer: mods_r {seq, ok, why, skipped:[ids]}
// setMods is all-or-nothing and takes at most 256 entries (reference.md setMods), so for Original game the list is
// built here, from tab() at the moment of the request, and a long one goes in calls of 256, in order. A plain list
// (the module's switch of one row, or Original game OFF from coop-original.txt) drops the ids tab() no longer has
// (deleted meanwhile) only when there are several: those are named in `skipped`; a single row goes as is, so its
// refused / unknown_mod reaches the page (so Original game OFF with one saved id that is gone answers unknown_mod, not
// skipped: the page says "no longer installed" either way).

export const SET_MAX = 256;

/** The part of a tab() row this file reads (game/crates/api/src/services/mods_host.rs:131) */
export interface HostRow {
  id: string;
  enabled: boolean;
  required: boolean;
  system: boolean;
}

/** The part of longshot/mods-host this file calls; the real module in main.tsx, a fake in the tests */
export interface Host {
  tab(): { mods: HostRow[] };
  state(): { channel: boolean; why: string };
  setMods(mods: { id: string; on: boolean }[]): Promise<boolean>;
  edit(op: string, args: object): Promise<boolean>;
}

export interface ModsR {
  t: "mods_r";
  seq: number;
  ok: boolean;
  why: string;
  skipped: string[];
}

type Want = { id: string; on: boolean };

/** Original game ON: the rows to switch off and the ones left as they were (required rows that are on) */
export function originalOn(rows: readonly HostRow[], own: readonly string[]): { set: Want[]; skipped: string[] } {
  const set: Want[] = [];
  const skipped: string[] = [];
  for (const r of rows) {
    if (!r.enabled || r.system || own.includes(r.id)) continue;
    if (r.required) skipped.push(r.id);
    else set.push({ id: r.id, on: false });
  }
  return { set, skipped };
}

/** A plain list of several: the ids tab() has, and the ones it no longer has (skipped). One row: as is. */
export function known(rows: readonly HostRow[], mods: readonly Want[]): { set: Want[]; skipped: string[] } {
  if (mods.length <= 1) return { set: [...mods], skipped: [] };
  const set: Want[] = [];
  const skipped: string[] = [];
  for (const m of mods) {
    if (rows.some((r) => r.id === m.id)) set.push(m);
    else skipped.push(m.id);
  }
  return { set, skipped };
}

/** The list in calls of at most SET_MAX, in order */
export function chunks<T>(list: readonly T[], size = SET_MAX): T[][] {
  const out: T[][] = [];
  for (let i = 0; i < list.length; i += size) out.push(list.slice(i, i + size));
  return out;
}

/** The ModsHostError word of a rejection (`code`), else its text */
function word(e: unknown): string {
  const o = e as { code?: unknown; message?: unknown } | null;
  if (o && typeof o.code === "string" && o.code !== "") return o.code;
  if (o && typeof o.message === "string") return o.message;
  return String(e);
}

const isWant = (m: unknown): m is Want =>
  typeof m === "object" && m !== null && typeof (m as Want).id === "string" && typeof (m as Want).on === "boolean";

/** One request from the module, carried out: its mods_r */
export async function handle(host: Host, m: Record<string, unknown>): Promise<ModsR> {
  const seq = typeof m.seq === "number" ? m.seq : 0;
  const answer = (ok: boolean, why = "", skipped: string[] = []): ModsR => ({ t: "mods_r", seq, ok, why, skipped });
  const st = host.state();
  if (!st.channel) return answer(false, st.why || "read_only");
  try {
    if (m.t === "mods_move") {
      if (typeof m.id !== "string" || typeof m.to !== "string") return answer(false, "bad request");
      await host.edit("moveTo", { id: m.id, to: m.to });
      return answer(true);
    }
    let plan: { set: Want[]; skipped: string[] };
    if (m.original === "on" && Array.isArray(m.own) && m.mods === undefined) {
      plan = originalOn(host.tab().mods, m.own.filter((x): x is string => typeof x === "string"));
    } else if (Array.isArray(m.mods) && m.original === undefined && m.mods.every(isWant)) {
      plan = known(host.tab().mods, m.mods as Want[]);
    } else {
      return answer(false, "bad request");
    }
    for (const part of chunks(plan.set)) await host.setMods(part);   // (a later call's error: earlier ones stay made)
    return answer(true, "", plan.skipped);
  } catch (e) {
    return answer(false, word(e));
  }
}
