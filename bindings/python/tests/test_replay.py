"""Replays (mirrors tests/c/test_c_replay.c)"""

import pytest

import mge
from mge import ReplayMode


class Dice(mge.Application):
    """A game with a seed whose state isn't in entities"""

    def __init__(self, path, play=False, wrong=None):
        super().__init__(headless=True)
        self.path, self.play, self.wrong = str(path), play, wrong
        self.rolls = []

    def on_init(self):
        with pytest.raises(ValueError):
            self.replay.play("no such file")
        assert self.replay.mode == ReplayMode.OFF
        if self.play:
            self.replay.play(self.path)
        else:
            self.replay.record(self.path)
        self.seed = self.replay.value("seed", 1 if self.play else 2**63 + 5)
        return True

    def on_fixed_update(self, dt):
        self.seed = (self.seed * 6364136223846793005 + 1442695040888963407) % 2**64
        self.rolls.append(self.seed % 6 + 1 + (len(self.rolls) == self.wrong))

    def on_update(self, dt):
        self.replay.add_state(self.seed, self.rolls, 0.5)
        if not self.play and len(self.rolls) >= 5:
            self.request_stop()

    def on_shutdown(self):
        self.result = (self.replay.frame, self.replay.frame_count, self.replay.diverged_at)


def test_recorded_played_and_another_state(tmp_path):
    first = Dice(tmp_path / "dice.replay")
    first.run()
    frames = first.result[0]
    assert frames > 0

    again = Dice(tmp_path / "dice.replay", play=True)
    again.run()
    assert again.rolls == first.rolls
    assert again.result == (frames, frames, 0)

    other = Dice(tmp_path / "dice.replay", play=True, wrong=2)
    other.run()
    assert 0 < other.result[2] <= frames
