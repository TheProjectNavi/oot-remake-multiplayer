# SPDX-License-Identifier: GPL-3.0-or-later
"""Phase 0 of design-direct-links: is the server hop what makes players late?

Reads the 30 s `coop: net:` lines (coop/net/src/traffic.cpp traffic_line, written by LogNetLine in
lichii/hook/coop_hook.cpp; docs/problem-reports.md "The net line") from the logs of the players of ONE session and
applies the design's read rule (reports/design-direct-links-0142.md, Phase 0, review r3):

- per pair (reader, Pn), the server path one way is about (reader's `round trip` + Pn's `round trip`) / 2;
- only the lines after the first of each connection (the first covers the join);
- lines where the upload backs up (`skipped` > 0, or `queued` grown since the line before) are left out;
- the hop costs 50 ms or more for the pair when the median of that figure is 50 ms or more;
- `late Pn` is a cross-check only: its lowest value should be at least the one-way figure. With only the reader's
  log, that lowest `late Pn` is the figure (an upper bound).

Game logs carry the game's own uptime, not a shared clock, so Pn's round trip is Pn's median over its kept lines.

Usage: net_hop.py P1=host.log P2=guest.log P3=other.log   (a bare path: the number its `coop: welcomed as player N`
line names, else unknown: reader-only)
"""
from __future__ import annotations

import re
import statistics
import sys
from dataclasses import dataclass, field

HOP_MS = 50

LINE = re.compile(
    r"coop: net: (?P<s>\d+) s: .*?, refused (?P<refused>\d+), skipped (?P<skipped>\d+), "
    r"waiting (?P<waiting>\d+) B, queued (?P<queued>\d+) B, round trip (?:(?P<rt>\d+) ms|-), late(?P<late>.*)$"
)
LATE = re.compile(r"P(\d+) (?:(\d+) ms|-)")
# lichii/hook/coop_hook.cpp OnSessionEvent: written on every welcome, the first join and each reconnect.
WELCOME = re.compile(r"coop: welcomed as player (?P<n>\d+) on (?P<server>\S+)$")


@dataclass
class NetLine:
    seconds: int
    skipped: int
    queued: int
    round_trip: int | None
    late: dict[int, int | None] = field(default_factory=dict)


def parse_line(text: str) -> NetLine | None:
    m = LINE.search(text)
    if m is None:
        return None
    late = {int(n): (int(ms) if ms else None) for n, ms in LATE.findall(m.group("late"))}
    rt = m.group("rt")
    return NetLine(int(m.group("s")), int(m.group("skipped")), int(m.group("queued")), int(rt) if rt else None, late)


def connections(lines: list[str]) -> list[list[NetLine]]:
    """Net lines grouped per connection: every line is 30 s except the last one written when the link drops."""
    out: list[list[NetLine]] = []
    cur: list[NetLine] = []
    for text in lines:
        if WELCOME.search(text) and cur:  # a new connection starts even when the last one wrote no closing line
            out.append(cur)
            cur = []
        line = parse_line(text)
        if line is None:
            continue
        cur.append(line)
        if line.seconds != 30:
            out.append(cur)
            cur = []
    if cur:
        out.append(cur)
    return out


def kept(conn: list[NetLine]) -> list[NetLine]:
    """The lines the rule reads: after the first, upload backlog lines left out."""
    keep = []
    for i in range(1, len(conn)):
        line, before = conn[i], conn[i - 1]
        if line.skipped > 0 or line.queued > before.queued:
            continue
        keep.append(line)
    return keep


def welcomes(lines: list[str]) -> set[tuple[int, str]]:
    """(player number, server) of every welcome in the log: more than one = more than one session or number."""
    return {(int(m.group("n")), m.group("server")) for m in map(WELCOME.search, lines) if m}


def kept_lines(lines: list[str]) -> list[NetLine]:
    return [line for conn in connections(lines) for line in kept(conn)]


@dataclass
class Pair:
    reader: str
    other: int
    one_way_ms: float | None  # median of (reader rt + other rt) / 2; None when Pn's log is missing
    lines: int
    lowest_late_ms: int | None
    players: int

    @property
    def figure_ms(self) -> float | None:
        return self.one_way_ms if self.one_way_ms is not None else self.lowest_late_ms

    @property
    def hop_costs(self) -> bool | None:
        f = self.figure_ms
        return None if f is None else f >= HOP_MS


def read_session(logs: dict[str, list[str]]) -> list[Pair]:
    """logs: player key ("P2", or a path when the number is unknown) -> log lines."""
    kept_by = {key: kept_lines(lines) for key, lines in logs.items()}
    rt_median: dict[int, float] = {}
    for key, ks in kept_by.items():
        rts = [k.round_trip for k in ks if k.round_trip is not None]
        if key[:1] == "P" and key[1:].isdigit() and rts:
            rt_median[int(key[1:])] = statistics.median(rts)
    pairs = []
    for key, ks in kept_by.items():
        others = sorted({n for k in ks for n in k.late})
        for n in others:
            mine = [k for k in ks if n in k.late]
            lates = [k.late[n] for k in mine if k.late[n] is not None]
            one_way = None
            if n in rt_median:
                ways = [(k.round_trip + rt_median[n]) / 2 for k in mine if k.round_trip is not None]
                one_way = statistics.median(ways) if ways else None
            players = max((len(k.late) + 1 for k in mine), default=0)
            pairs.append(Pair(key, n, one_way, len(mine), min(lates) if lates else None, players))
    return pairs


def report(pairs: list[Pair]) -> str:
    out = []
    for p in pairs:
        how = "both logs" if p.one_way_ms is not None else "reader log only: upper bound"
        f = "-" if p.figure_ms is None else f"{p.figure_ms:.0f} ms"
        verdict = {None: "no data", True: f"hop >= {HOP_MS} ms", False: f"hop < {HOP_MS} ms"}[p.hop_costs]
        late = "-" if p.lowest_late_ms is None else f"{p.lowest_late_ms} ms"
        check = ""
        if p.one_way_ms is not None and p.lowest_late_ms is not None and p.lowest_late_ms < p.one_way_ms:
            check = " (cross-check: lowest late under the one-way figure)"
        out.append(
            f"{p.reader} -> P{p.other}: one way {f} ({how}), {p.lines} lines, lowest late {late}, "
            f"{p.players} players: {verdict}{check}"
        )
    return "\n".join(out)


def log_key(key: str, path: str, seen: set[tuple[int, str]]) -> tuple[str, str]:
    """A bare path takes the player number its welcome lines name; a log of several sessions or numbers is flagged."""
    numbers = {n for n, _ in seen}
    note = ""
    if len(seen) > 1:
        note = f"{path}: welcomed as {sorted(seen)}: more than one session or player number, cut it to one session"
    elif key == path and len(numbers) == 1:
        key = f"P{next(iter(numbers))}"
    elif numbers and key != path and int(key[1:]) not in numbers:
        note = f"{path}: given as {key} but welcomed as player {sorted(numbers)[0]}"
    return key, note


def main(argv: list[str]) -> int:
    if not argv:
        print(__doc__)
        return 2
    logs, notes = {}, []
    for arg in argv:
        key, sep, path = arg.partition("=")
        if not sep or not (key[:1] == "P" and key[1:].isdigit()):
            key, path = arg, arg
        with open(path, encoding="utf-8", errors="replace") as fh:
            lines = fh.read().splitlines()
        key, note = log_key(key, path, welcomes(lines))
        if note:
            notes.append(note)
        logs[key] = lines
    print("\n".join(notes + [report(read_session(logs)) or "no coop: net: lines after the first of a connection"]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
