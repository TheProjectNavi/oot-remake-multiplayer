"""Selftests of Pair.until's `chunk` and Pair.step_both's `chunk` (no game).

smoke-copy-rc4 (rc4 smoke 00:26 UTC 12-02 FAIL 'B: never made the other player's native copy'): the module makes a
copy only after 750 ms of unbroken drawing (wall clock, Director::Drawn / StampDrawing in lichii/hook/coop_puppet.cpp);
CHUNK (10) frames a game a step never gave that (rc0121-6e1b7a209-smoke game-out-B: one 'camera lost' a chunk). The
smoke's create wait steps test_smoke.CREATE_CHUNK frames a game a step; every other wait keeps CHUNK.
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "ingame"))
import pair as P  # noqa: E402
import test_smoke as S  # noqa: E402


class CallPair(P.Pair):
    """A Pair with two stub games: each bridge call recorded."""

    def __init__(self):
        self.c = {"A": None, "B": None}
        self.calls = []

    def call(self, x, cmd, **args):
        self.calls.append((x, cmd, args.get("frames")))
        return {}


class OldStub(P.Pair):
    """A selftest stub whose step_both takes no chunk (test_stale_state.StubPair's form)."""

    def __init__(self):
        self.steps = []

    def step_both(self, frames):
        self.steps.append(frames)


class UntilChunkTest(unittest.TestCase):
    def test_create_chunk_steps_each_game_its_frames_at_once(self):
        p = CallPair()
        n = [0]

        def pred():
            n[0] += 1
            return n[0] > 2
        self.assertTrue(p.until("x", pred, max_frames=S.CREATE_FRAMES, chunk=S.CREATE_CHUNK))
        self.assertEqual(p.calls, [("A", "step", S.CREATE_CHUNK), ("B", "step", S.CREATE_CHUNK)] * 2)

    def test_create_chunk_long_enough_for_the_drawn_gate(self):
        # 750 ms unbroken drawing + 1 s settle (coop_puppet.h kDrawnMs, StampDrawing settle_ms) inside one step; the
        # boot's 6.6 stepped fps: pair.until docstring (row286-wake-182cd53b-3).
        self.assertGreaterEqual(S.CREATE_CHUNK / 30.0, 1.75)      # (at full speed: 30 fps)
        # the bridge's step allowance (Gate::Step: 5 s + 100 ms a frame) holds at the boot's 6.6 stepped fps
        self.assertLess(S.CREATE_CHUNK / 6.6, 5.0 + 0.1 * S.CREATE_CHUNK)
        self.assertLessEqual(S.CREATE_CHUNK, 3600)                # coop_playtest_core.h kMaxFrames
        self.assertEqual(S.CREATE_FRAMES % S.CREATE_CHUNK, 0)       # (the wait's frame count stays exact)

    def test_timeout_counts_chunk_frames(self):
        p = CallPair()
        with self.assertRaises(AssertionError) as c:
            p.until("never", lambda: False, max_frames=120, chunk=60)
        self.assertIn("not after 120 frames", str(c.exception))
        self.assertEqual(len(p.calls), 4)

    def test_default_keeps_chunk_and_old_stubs(self):
        p = CallPair()
        n = [0]

        def pred():
            n[0] += 1
            return n[0] > 1
        p.until("x", pred)
        self.assertEqual(p.calls, [("A", "step", P.CHUNK), ("B", "step", P.CHUNK)])
        s = OldStub()
        m = [0]

        def pred2():
            m[0] += 1
            return m[0] > 3
        s.until("x", pred2)
        self.assertEqual(s.steps, [P.CHUNK] * 3)


if __name__ == "__main__":
    unittest.main()
