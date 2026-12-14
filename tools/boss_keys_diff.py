#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Diff two players' boss fight lines (design-boss-sync-adult2 P0).

Every game logs, every 2 s for each walked boss with a carried row or a watched key
(lichii/hook/coop_brain_state.h FightLine, kFightLineUs):

  coop: bosses: fight: <actor> <owner|copy> p<owner>: rows K=V ...; watch K=V ...; back K=N ...

Usage: boss_keys_diff.py <log A> <log B> [--boss NAME]
       boss_keys_diff.py --self-test

For each boss in both logs it prints every key (row or watched) whose value differs between the
two games (the i-th line of A paired with the i-th line of B), and each row's put-back rate in each
log (the copy's own write put back to its owner's value, CopyPlan). A row put back more than once
a second in a fight is marked "LEAVES kKeys" (SH1 rule of the boss-sync designs).
"""
from __future__ import annotations

import re
import sys
from dataclasses import dataclass, field

LINE = re.compile(r"coop: bosses: fight: (\S+) (owner|copy) p(\d+): rows (.*?); watch (.*?); back (.*)$")
STAMP = re.compile(r"^\[\s*(\d+(?:\.\d+)?)\]")
FIGHT_LINE_S = 2.0  # kFightLineUs, when a log line has no time stamp


@dataclass
class Fight:
    t: float | None
    role: str
    owner: int
    rows: dict[str, int] = field(default_factory=dict)
    watch: dict[str, int] = field(default_factory=dict)
    back: dict[str, int] = field(default_factory=dict)


def pairs(text: str) -> dict[str, int]:
    out: dict[str, int] = {}
    for item in text.split():
        if item == "-" or "=" not in item:
            continue
        key, _, value = item.rpartition("=")
        try:
            out[key] = int(value)
        except ValueError:
            continue
    return out


def parse(lines) -> dict[str, list[Fight]]:
    bosses: dict[str, list[Fight]] = {}
    for raw in lines:
        m = LINE.search(raw.rstrip("\r\n"))
        if not m:
            continue
        s = STAMP.match(raw)
        bosses.setdefault(m.group(1), []).append(
            Fight(float(s.group(1)) if s else None, m.group(2), int(m.group(3)), pairs(m.group(4)),
                  pairs(m.group(5)), pairs(m.group(6))))
    return bosses


def rates(fights: list[Fight]) -> dict[str, float]:
    """Put-backs a second per row, over the log's lines of one boss."""
    if len(fights) < 2:
        return {}
    first, last = fights[0], fights[-1]
    span = (last.t - first.t) if first.t is not None and last.t is not None else (len(fights) - 1) * FIGHT_LINE_S
    if span <= 0:
        return {}
    keys = set(first.back) | set(last.back)
    return {k: (last.back.get(k, 0) - first.back.get(k, 0)) / span for k in sorted(keys)}


def diff(a: dict[str, list[Fight]], b: dict[str, list[Fight]], only: str | None = None) -> list[str]:
    out: list[str] = []
    for boss in sorted(set(a) & set(b)):
        if only and boss != only:
            continue
        fa, fb = a[boss], b[boss]
        n = min(len(fa), len(fb))
        out.append(f"{boss}: {len(fa)} lines in A, {len(fb)} in B, {n} paired")
        for kind in ("rows", "watch"):
            keys = sorted({k for f in fa[:n] + fb[:n] for k in getattr(f, kind)})
            for k in keys:
                differ = [(i, getattr(fa[i], kind).get(k), getattr(fb[i], kind).get(k)) for i in range(n)]
                differ = [d for d in differ if d[1] != d[2]]
                if differ:
                    i, va, vb = differ[0]
                    out.append(f"  {kind} {k}: differs in {len(differ)}/{n} (first at line {i}: A={va} B={vb})")
        for name, fights in (("A", fa), ("B", fb)):
            for k, r in rates(fights).items():
                if r > 0:
                    mark = "  LEAVES kKeys (SH1: > 1/s)" if r > 1.0 else ""
                    out.append(f"  back {name} {k}: {r:.2f}/s{mark}")
    for boss in sorted(set(a) ^ set(b)):
        if not only or boss == only:
            out.append(f"{boss}: only in {'A' if boss in a else 'B'}")
    return out


def self_test() -> int:
    a = parse([
        "[  10.000000] Core <Info> coop: bosses: fight: Enemy_DungeonBoss_BongoBongo owner p1: rows L=2 R=1; watch W=1; back -",
        "[  12.000000] Core <Info> coop: bosses: fight: Enemy_DungeonBoss_BongoBongo owner p1: rows L=3 R=1; watch W=0; back -",
    ])
    b = parse([
        "coop: bosses: fight: Enemy_DungeonBoss_BongoBongo copy p1: rows L=2 R=1; watch W=0; back L=1",
        "coop: bosses: fight: Enemy_DungeonBoss_BongoBongo copy p1: rows L=3 R=1; watch W=0; back L=6",
        "coop: bosses: fight: Enemy_DungeonBoss_Twinrova copy p1: rows -; watch -; back -",
    ])
    got = diff(a, b)
    want = [
        "Enemy_DungeonBoss_BongoBongo: 2 lines in A, 2 in B, 2 paired",
        "  watch W: differs in 1/2 (first at line 0: A=1 B=0)",
        "  back B L: 2.50/s  LEAVES kKeys (SH1: > 1/s)",
        "Enemy_DungeonBoss_Twinrova: only in B",
    ]
    if got != want:
        print("SELF-TEST FAIL", got, sep="\n")
        return 1
    print("SELF-TEST OK")
    return 0


def main(argv: list[str]) -> int:
    if argv[1:] == ["--self-test"]:
        return self_test()
    args = [x for x in argv[1:] if not x.startswith("--")]
    only = argv[argv.index("--boss") + 1] if "--boss" in argv else None
    if only:
        args.remove(only)
    if len(args) != 2:
        print(__doc__)
        return 2
    logs = []
    for path in args:
        with open(path, encoding="utf-8", errors="replace") as f:
            logs.append(parse(f))
    for line in diff(logs[0], logs[1], only) or ["no fight lines in both logs"]:
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
