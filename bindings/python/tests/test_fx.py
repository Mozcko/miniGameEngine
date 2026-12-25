"""Tweens, easing, sequences and events (mirrors tests/c/test_c_fx.c)."""

import struct

import pytest

import mge


def test_ease_curves():
    assert mge.ease(mge.Ease.LINEAR, 0.25) == pytest.approx(0.25)
    assert mge.ease(mge.Ease.OUT_QUAD, 0.5) == pytest.approx(0.75)
    assert mge.ease(mge.Ease.IN_QUAD, 2.0) == pytest.approx(1.0)  # Clamped


def test_sequence_without_app():
    calls = []
    seq = (
        mge.Sequence()
        .call(lambda: calls.append("a"))
        .wait(0.1)
        .during(0.2, lambda t: calls.append(round(t, 2)))
        .call(lambda: calls.append("b"))
    )
    seq.play()
    assert seq.playing
    for _ in range(20):
        seq.update(0.05)
    assert seq.finished and not seq.playing
    assert calls[0] == "a" and calls[-1] == "b"
    assert 1.0 in calls


def test_sequence_without_app_raises_from_update():
    seq = mge.Sequence().call(lambda: 1 / 0)
    seq.play()
    with pytest.raises(ZeroDivisionError):
        seq.update(0.0)


class FxApp(mge.Application):
    def __init__(self):
        super().__init__(title="FxTest", headless=True, max_frames=200)
        self.set_manual_clock(1.0 / 60.0)
        self.updates = []
        self.value_at_complete = None
        self.completes = 0
        self.sequence_calls = 0
        self.during_last = 0.0
        self.events = []
        self.gate = False
        self.frames = 0

    def on_complete(self):
        self.completes += 1
        self.value_at_complete = self.updates[-1]

    def on_init(self):
        self.tween_id = self.tween(2.0, 4.0, 0.05, self.updates.append, self.on_complete, ease=mge.Ease.OUT_QUAD)
        assert self.tween_active(self.tween_id)
        self.forever = self.tween(0.0, 1.0, 0.1, plays=-1, yoyo=True)
        assert self.tween_count >= 2

        self.seq = mge.Sequence(self)
        self.seq.call(self.count_call).wait(0.02).during(0.03, self.set_during).wait_until(
            lambda: self.gate
        ).call(self.count_call)
        self.seq.play()

        self.sub = self.subscribe(7, lambda t, payload: self.events.append((t, payload)))
        self.publish(7, struct.pack("<i", 42))  # Delivered now
        assert len(self.events) == 1
        return True

    def count_call(self):
        self.sequence_calls += 1

    def set_during(self, t):
        self.during_last = t

    def on_update(self, dt):
        self.frames += 1
        if self.frames == 2:
            self.emit(7, struct.pack("<i", 5))  # Queued: delivered after this update
            assert len(self.events) == 1
        if self.frames == 3:
            assert len(self.events) == 2
            assert self.unsubscribe(self.sub)
            self.emit(7)
        if self.frames > 10:
            self.gate = True
        if self.completes and self.seq.finished and self.frames > 12:
            assert self.cancel_tween(self.forever)
            self.request_stop()


def test_tweens_sequences_and_events_run_on_the_app_clock():
    app = FxApp()
    assert app.run() == 0
    assert app.completes == 1
    assert app.updates[-1] == pytest.approx(4.0)
    assert app.value_at_complete == pytest.approx(4.0)  # on_complete comes after the final value
    assert app.sequence_calls == 2
    assert app.during_last == pytest.approx(1.0)
    assert [struct.unpack("<i", p)[0] for _, p in app.events] == [42, 5]
    assert not app.tween_active(app.tween_id)


class FailingApp(mge.Application):
    def __init__(self):
        super().__init__(title="FxFail", headless=True, max_frames=50)
        self.set_manual_clock(1.0 / 60.0)
        self.frames = 0

    def on_init(self):
        self.tween(0.0, 1.0, 0.05, on_complete=lambda: 1 / 0)
        return True

    def on_update(self, dt):
        self.frames += 1


def test_callback_exception_stops_the_app_and_is_raised_by_run():
    app = FailingApp()
    with pytest.raises(ZeroDivisionError):
        app.run()
    assert app.frames < 50
