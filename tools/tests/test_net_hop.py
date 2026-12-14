# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for tools/net_hop.py (design-direct-links phase 0 read rule) on fake logs.

The line shape is coop/net/src/traffic.cpp traffic_line (docs/problem-reports.md "The net line").
"""
from __future__ import annotations

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import net_hop  # noqa: E402

P = "[  95.500000] Core <Info> coop: net: "


def net(rt, late, s=30, skipped=0, queued=0):
    rt_s = "-" if rt is None else f"{rt} ms"
    late_s = " -" if not late else "".join(f" P{n} " + ("-" if ms is None else f"{ms} ms") for n, ms in late.items())
    return (
        P + f"{s} s: out 14.2 KB/s (PLAYER_POSE 11.0, PLAYER_SAMPLE 1.9, other 0.7), in 27.9 KB/s (PLAYER_POSE 20.0, "
        f"other 7.9), refused 0, skipped {skipped}, waiting 0 B, queued {queued} B, round trip {rt_s}, late{late_s}"
    )


class ParseTest(unittest.TestCase):
    def test_fields(self):
        line = net_hop.parse_line(net(48, {2: 112, 3: None}, skipped=2, queued=300))
        self.assertEqual((line.seconds, line.skipped, line.queued, line.round_trip), (30, 2, 300, 48))
        self.assertEqual(line.late, {2: 112, 3: None})

    def test_no_round_trip_no_late(self):
        line = net_hop.parse_line(net(None, {}, s=12))
        self.assertIsNone(line.round_trip)
        self.assertEqual(line.late, {})
        self.assertEqual(line.seconds, 12)

    def test_other_lines_ignored(self):
        self.assertIsNone(net_hop.parse_line("[  1.0] Core <Info> coop: seen: p3 shown"))


class KeptTest(unittest.TestCase):
    def test_first_line_of_each_connection_left_out(self):
        lines = [net(999, {2: 999}), net(40, {2: 90}), net(41, {2: 91}, s=7), net(888, {2: 888}), net(42, {2: 92})]
        self.assertEqual([k.round_trip for k in net_hop.kept_lines(lines)], [40, 41, 42])

    def test_backlog_lines_left_out(self):
        lines = [
            net(10, {}), net(20, {}), net(30, {}, skipped=3), net(40, {}, queued=500), net(50, {}, queued=200),
            net(60, {}, queued=200),
        ]
        # skipped > 0 and queued grown are left out; queued shrinking or flat is kept
        self.assertEqual([k.round_trip for k in net_hop.kept_lines(lines)], [20, 50, 60])


class ReadRuleTest(unittest.TestCase):
    def pair(self, pairs, reader, other):
        return next(p for p in pairs if p.reader == reader and p.other == other)

    def test_far_server_reads_the_hop(self):
        # Both guests 150 ms from the server: the old rule (late - round trip) read about 0 here.
        p2 = [net(150, {1: 80, 3: 160})] + [net(150, {1: 80, 3: 160 + i}) for i in range(5)]
        p3 = [net(150, {1: 80, 2: 160})] + [net(150, {1: 80, 2: 170}) for _ in range(5)]
        pairs = net_hop.read_session({"P2": p2, "P3": p3})
        p = self.pair(pairs, "P2", 3)
        self.assertEqual(p.one_way_ms, 150)
        self.assertTrue(p.hop_costs)
        self.assertEqual(p.players, 3)
        self.assertEqual(p.lowest_late_ms, 160)

    def test_near_server_is_under_the_hop(self):
        p2 = [net(30, {3: 60})] + [net(30, {3: 60}) for _ in range(4)]
        p3 = [net(40, {2: 60})] + [net(40, {2: 60}) for _ in range(4)]
        p = self.pair(net_hop.read_session({"P2": p2, "P3": p3}), "P2", 3)
        self.assertEqual(p.one_way_ms, 35)
        self.assertFalse(p.hop_costs)

    def test_median_not_mean(self):
        p2 = [net(0, {3: 0})] + [net(rt, {3: 200}) for rt in (40, 40, 40, 900)]
        p3 = [net(0, {2: 0})] + [net(40, {2: 200}) for _ in range(4)]
        p = self.pair(net_hop.read_session({"P2": p2, "P3": p3}), "P2", 3)
        self.assertEqual(p.one_way_ms, 40)

    def test_reader_log_only_is_lowest_late_upper_bound(self):
        p2 = [net(30, {3: 999})] + [net(30, {3: ms}) for ms in (120, 70, None, 95)]
        p = self.pair(net_hop.read_session({"P2": p2}), "P2", 3)
        self.assertIsNone(p.one_way_ms)
        self.assertEqual(p.lowest_late_ms, 70)
        self.assertEqual(p.figure_ms, 70)
        self.assertTrue(p.hop_costs)
        self.assertIn("upper bound", net_hop.report([p]))

    def test_unknown_player_log_reads_as_reader_only(self):
        lines = [net(30, {3: 999})] + [net(30, {3: 40})]
        pairs = net_hop.read_session({"a.log": lines, "P3": [net(1, {}), net(500, {})]})
        p = self.pair(pairs, "a.log", 3)
        self.assertEqual(p.one_way_ms, 265)

    def test_cross_check_flagged(self):
        p2 = [net(0, {3: 0})] + [net(100, {3: 20}) for _ in range(3)]
        p3 = [net(0, {2: 0})] + [net(100, {2: 20}) for _ in range(3)]
        self.assertIn("cross-check", net_hop.report(net_hop.read_session({"P2": p2, "P3": p3})))

    def test_no_data(self):
        p = self.pair(net_hop.read_session({"P2": [net(None, {3: None}), net(None, {3: None})]}), "P2", 3)
        self.assertIsNone(p.hop_costs)


class WelcomeTest(unittest.TestCase):
    W = "[  2.0] Core <Info> coop: welcomed as player {} on {}"

    def test_welcome_starts_a_connection_without_a_closing_line(self):
        # the game lost the link without a closing line (crash, killed): the welcome still starts a new connection
        lines = [net(999, {}), net(40, {}), self.W.format(2, "a:1"), net(888, {}), net(42, {})]
        self.assertEqual([k.round_trip for k in net_hop.kept_lines(lines)], [40, 42])

    def test_bare_path_takes_the_welcome_number(self):
        seen = net_hop.welcomes([self.W.format(3, "a:1"), self.W.format(3, "a:1")])
        self.assertEqual(net_hop.log_key("x.log", "x.log", seen), ("P3", ""))

    def test_two_sessions_flagged(self):
        seen = net_hop.welcomes([self.W.format(2, "a:1"), self.W.format(4, "b:2")])
        key, note = net_hop.log_key("x.log", "x.log", seen)
        self.assertEqual(key, "x.log")
        self.assertIn("more than one session", note)

    def test_given_number_disagrees(self):
        _, note = net_hop.log_key("P2", "g.log", net_hop.welcomes([self.W.format(3, "a:1")]))
        self.assertIn("welcomed as player 3", note)


if __name__ == "__main__":
    unittest.main()
