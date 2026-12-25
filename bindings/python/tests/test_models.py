"""glTF models and animation (#383), headless: node tree, clips, instances and animators."""

import gc
from pathlib import Path

import mge
import pytest

SKINNED = Path(__file__).resolve().parents[2] / "testdata" / "skinned.gltf"


class ModelApp(mge.Application):
    def __init__(self, frames=30):
        super().__init__(headless=True, max_frames=frames)
        self.set_manual_clock(1.0 / 60.0)
        self.model = mge.Model.load(str(SKINNED), self)


def test_model_contents():
    app = ModelApp()
    model = app.model
    assert (model.node_count, model.mesh_count, model.clip_count) == (2, 1, 2)
    assert model.clip_names == ["Spin", "Idle"]
    assert model.clip_duration("Spin") == pytest.approx(1.0) == model.clip_duration(0)
    assert model.find_clip("Idle") == 1 and model.find_clip("Jump") == -1
    with pytest.raises(KeyError):
        model.clip_duration("Jump")
    with pytest.raises(IndexError):
        model.clip_duration(2)

    copy = mge.Model.load_memory(SKINNED.read_bytes(), app)
    assert copy.clip_names == model.clip_names
    with pytest.raises(mge.EngineError):
        mge.Model.load("does/not/exist.glb", app)
    with pytest.raises(mge.EngineError):
        mge.Model.load_memory(b"not gltf", app)


def test_instances_and_clips():
    app = ModelApp()
    world = app.world
    hero = app.model.instantiate()
    body, bone = hero.find_node("Body"), hero.find_node("Bone")
    assert world.is_alive(body) and world.is_alive(bone) and body != bone
    assert hero.find_node("Nope") is None
    world.get(hero.entity, mge.Transform).position = mge.Vec3(3, 0, 0)

    with pytest.raises(KeyError):
        hero.play("Jump")
    hero.play("Spin", speed=2.0)
    assert hero.state == -1 and hero.state_name is None
    with pytest.raises(mge.EngineError):
        hero.set_float("speed", 1.0)  # Plays a clip, no animator

    doomed = app.model.instantiate()
    doomed_body = doomed.find_node("Body")
    world.destroy(doomed.entity)
    assert not doomed.is_alive

    assert app.run() == 0
    assert not world.is_alive(doomed_body)  # The nodes followed their root
    assert not app.model.is_alive and not hero.is_alive  # Inert after the app
    assert app.model.clip_names == ["Spin", "Idle"]
    with pytest.raises(mge.EngineError):
        app.model.instantiate()
    with pytest.raises(mge.EngineError):
        hero.find_node("Body")


def test_animation_time_and_model_lifetime():
    class Game(ModelApp):
        times = []

        def on_init(self):
            self.hero = self.model.instantiate()
            self.hero.play("Spin", speed=2.0)
            self.model = None  # Its instance keeps it loaded
            gc.collect()

        def on_update(self, dt):
            self.times.append(self.hero.animation_time)
            if self.time.frame_count == 20:
                self.hero.stop()

    app = Game()
    assert app.run() == 0
    assert app.times[0] == 0.0 and app.times[10] == pytest.approx(10 * 2 / 60, abs=1e-3)
    assert app.times[-1] == 0.0  # Stopped


def test_destroying_a_model_destroys_its_instances():
    app = ModelApp()
    hero = app.model.instantiate()
    body = hero.find_node("Body")
    app.model.destroy()
    app.model.destroy()
    assert not app.model.is_alive and not hero.is_alive and not app.world.is_alive(body)
    hero.destroy()  # Nothing left: no error


def locomotion(model):
    """Idle <-> Run by speed, with a "step" event halfway through Run."""
    controller = mge.AnimatorController()
    controller.add_parameter("speed")
    controller.add_parameter("hit", mge.AnimatorParameter.TRIGGER)
    idle = controller.add_state("Idle", model.find_clip("Idle"), model.clip_duration("Idle"))
    run = controller.add_state("Run", model.find_clip("Spin"), 0.1)
    controller.add_event(run, 0.05, "step")
    to_run = controller.add_transition(idle, run, duration=0.0)
    to_idle = controller.add_transition(run, idle, duration=0.0)
    controller.add_condition(to_run, "speed", mge.AnimatorCondition.GREATER, 0.5)
    controller.add_condition(to_idle, "speed", mge.AnimatorCondition.LESS, 0.5)
    return controller


def test_animator():
    class Game(ModelApp):
        def on_init(self):
            self.hero = self.model.instantiate()
            self.hero.attach(locomotion(self.model))
            self.start = (self.hero.state, self.hero.state_name)
            self.states, self.steps = [], 0

        def on_update(self, dt):
            self.steps += self.hero.events.count("step")
            self.states.append(self.hero.state_name)
            frame = self.time.frame_count
            self.hero.set_float("speed", 1.0 if 3 <= frame < 20 else 0.0)
            if frame == 10:
                assert 0.0 <= self.hero.normalized_time <= 1.0
                self.hero.set_trigger("hit")

    app = Game()
    assert app.run() == 0
    assert app.start == (0, "Idle")
    assert app.states[0] == "Idle" and app.states[10] == "Run" and app.states[-1] == "Idle"
    assert app.steps >= 2


def test_animator_errors():
    app = ModelApp()
    hero = app.model.instantiate()
    empty = mge.AnimatorController()
    with pytest.raises(ValueError):
        hero.attach(empty)
    controller = locomotion(app.model)
    with pytest.raises(ValueError):
        controller.add_parameter("speed", mge.AnimatorParameter.BOOL)
    with pytest.raises(ValueError):
        controller.add_state("Bad", 0, 0.0)
    with pytest.raises(ValueError):
        controller.add_transition(1, 1)
    with pytest.raises(IndexError):
        controller.add_transition(0, 9)
    with pytest.raises(KeyError):
        controller.add_condition(0, "nope")
    with pytest.raises(IndexError):
        controller.set_default_state(5)
    hero.attach(controller)
    with pytest.raises(KeyError):
        hero.set_bool("speed", True)  # A float
