"""Particles (#383): emitters stepped by the app or by hand, settings and presets."""

import gc

import mge
import pytest


def test_desc_presets_and_keys():
    desc = mge.ParticleEmitterDesc()
    assert (desc.capacity, desc.rate, desc.shape) == (256, 20.0, mge.EmitterShape.POINT)
    assert not desc.additive

    sparks = mge.ParticleEmitterDesc.preset(mge.ParticlePreset.SPARKS)
    assert sparks.burst_count == 40 and sparks.additive
    assert len(sparks.color_over_life) == 3

    desc.color_over_life = [(0.0, mge.Vec4(1, 0, 0, 1)), (0.5, mge.Vec4(0, 1, 0, 1)), (1.0, mge.Vec4(0, 0, 1, 0))]
    times = [t for t, _ in desc.color_over_life]
    assert times == [0.0, 0.5, 1.0] and desc.color_over_life[1][1].y == 1.0
    desc.size_over_life = [(0.0, 1.0), (1.0, 3.0)]
    assert desc.size_over_life == [(0.0, 1.0), (1.0, 3.0)]
    for bad in ([], [(0.0, 1.0)] * 5, [(0.5, 1.0), (0.2, 1.0)], [(-1.0, 1.0)]):
        with pytest.raises(ValueError):
            desc.size_over_life = bad
    desc.capacity = 0  # At least one particle
    assert desc.capacity == 1


def test_emitter_without_an_app():
    desc = mge.ParticleEmitterDesc()
    desc.capacity, desc.rate, desc.duration = 8, 1000.0, 0.05
    desc.life_min = desc.life_max = 0.1
    emitter = mge.ParticleEmitter(desc)
    assert emitter.emitting and emitter.alive_count == 0
    emitter.update(0.04)
    assert emitter.alive_count == 8  # The pool is full
    emitter.clear()
    assert emitter.alive_count == 0
    emitter.stop()
    emitter.burst(3)
    emitter.burst(-1)
    assert emitter.alive_count == 3 and not emitter.finished
    emitter.update(0.2)
    assert emitter.finished
    emitter.play()
    assert emitter.emitting and not emitter.finished
    with pytest.raises(ValueError, match="app"):
        emitter.attach(mge.World().create())


def test_the_app_steps_its_emitters():
    class Game(mge.Application):
        def on_init(self):
            self.sparks = mge.ParticleEmitter(mge.ParticlePreset.SPARKS, self)
            self.sparks.position = mge.Vec3(1, 2, 3)
            self.dropped = mge.ParticleEmitter(mge.ParticlePreset.RAIN, app=self)
            self.peak = 0
            self.finished_at = 0

        def on_update(self, dt):
            frame = self.time.frame_count
            self.dropped = None  # No longer stepped
            self.peak = max(self.peak, self.sparks.alive_count)
            if frame == 3:
                self.sparks.burst(10)
                self.sparks.stop()
            if self.sparks.finished and not self.finished_at:
                self.finished_at = frame

    app = Game(headless=True, max_frames=60)
    app.set_manual_clock(1 / 60)
    assert app.run() == 0
    assert app.peak >= 40
    assert 15 < app.finished_at < 50  # Sparks live 0.25 to 0.5 s
    assert app.sparks.position.z == 3.0

    # Usable by hand after the app is gone
    emitter = app.sparks
    del app
    gc.collect()
    emitter.burst(2)
    assert emitter.alive_count == 2


def test_attached_emitters_follow_their_entity():
    class Game(mge.Application):
        def on_init(self):
            self.target = self.world.create()
            self.world.add(self.target, mge.Transform())
            desc = mge.ParticleEmitterDesc()
            desc.rate = 0
            self.emitter = mge.ParticleEmitter(desc, self)
            self.emitter.attach(self.target)
            assert self.emitter.attached == self.target
            self.emitter.burst(1)
            self.world.destroy(self.target)
            self.emitter.burst(1)  # Its entity is gone: emits from `position`
            self.emitter.position = mge.Vec3(0, 1, 0)
            assert self.emitter.attached is None

    app = Game(headless=True, max_frames=1)
    assert app.run() == 0
    assert app.emitter.alive_count == 2
