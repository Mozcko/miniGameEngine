"""Scenes, floating origin and cell streaming (mirrors tests/c/test_c_worlds.c and the scene tests)."""

import gc
import json
import weakref
from dataclasses import dataclass, field

import pytest

import mge


@dataclass
class Health:
    current: float = 100.0
    lives: int = 3
    boss: bool = False
    title: str = ""
    spawn: mge.Vec3 = field(default_factory=lambda: mge.Vec3(0, 0, 0))
    target: mge.Entity = field(default_factory=mge.Entity)
    tags: list = field(default_factory=list)


def test_scene_round_trip_with_python_components(tmp_path):
    world = mge.World()
    world.register_component(Health)
    player = world.create()
    enemy = world.create()
    world.add(player, mge.Transform(position=mge.Vec3(1, 2, 3)))
    world.add(
        enemy,
        Health(12.5, 1, True, "Señor", mge.Vec3(4, 5, 6), player, ["a", 2, 0.5, None, {"k": [True]}]),
    )
    path = tmp_path / "scene.json"
    world.save_scene(path)
    assert [p.name for p in tmp_path.iterdir()] == ["scene.json"]  # No temporary file left

    other = mge.World()
    other.register_component(Health)
    other.create()  # Shifts the indices: references must be remapped
    entities = other.load_scene(str(path))
    assert len(entities) == 2
    t = other.get(entities[0], mge.Transform)
    assert (t.position.x, t.position.y, t.position.z) == (1, 2, 3)
    h = other.get(entities[1], Health)
    assert (h.current, h.lives, h.boss, h.title) == (12.5, 1, True, "Señor")
    assert isinstance(h.lives, int)
    assert (h.spawn.x, h.spawn.y, h.spawn.z) == (4, 5, 6)
    assert h.target == entities[0]
    assert h.tags == ["a", 2, 0.5, None, {"k": [True]}]
    assert [e for e, _ in other.each(Health)] == [entities[1]]


def test_scene_errors_and_defaults():
    world = mge.World()
    world.register_component(Health, name="hp")
    text = json.dumps(
        {
            "format": "mge-scene",
            "version": 1,
            "entities": [{"id": 0, "components": {"hp": {"lives": "many", "current": 5}, "Other": {}}}],
        }
    )
    (entity,) = world.scene_from_json(text)
    h = world.get(entity, Health)
    assert h.current == 5.0 and h.lives == 3  # A field of the wrong type keeps its default
    assert '"hp"' in world.scene_to_json()

    with pytest.raises(mge.EngineError):
        world.scene_from_json("{")
    with pytest.raises(mge.EngineError):
        world.scene_from_json("[]")
    with pytest.raises(mge.EngineError):
        world.load_scene("/nonexistent/scene.json")
    with pytest.raises(ValueError):
        world.register_component(Health, name="Transform")
    with pytest.raises(TypeError):
        world.register_component("Health")

    h.tags = [mge.Vec3(1, 2, 3)]  # Engine types are only saved directly in a field
    with pytest.raises(TypeError, match="hp.tags"):
        world.scene_to_json()


class Loot:
    def __init__(self, gold):
        self.gold = gold


def test_register_component_factory():
    world = mge.World()
    with pytest.raises(TypeError):
        world.register_component(Loot)  # Needs an argument
    world.register_component(Loot, factory=lambda: Loot(0))
    e = world.create()
    world.add(e, Loot(7))
    copy = world.scene_from_json(world.scene_to_json())
    assert world.get(copy[0], Loot).gold == 7


def test_floating_origin():
    origin = mge.FloatingOrigin(threshold=100.0, granularity=10.0)
    world = mge.World()
    e = world.create()
    world.add(e, mge.Transform(position=mge.Vec3(150, 0, 0)))
    assert origin.update(mge.Vec3(50, 0, 0), world) is None
    shift = origin.update(mge.Vec3(150, 0, 0), world)
    assert shift is not None and shift.x == pytest.approx(150)
    assert world.get(e, mge.Transform).position.x == pytest.approx(0)
    assert origin.rebase_count == 1
    assert origin.origin == pytest.approx((150, 0, 0))
    assert origin.to_world(mge.Vec3(1, 2, 3)) == pytest.approx((151, 2, 3))
    assert origin.to_local((1e6 + 150.25, 0, 0)).x == pytest.approx(1e6 + 0.25)
    with pytest.raises(ValueError):
        mge.FloatingOrigin(threshold=0.0)


def cell_scene(x, y, z):
    return {
        "format": "mge-scene",
        "version": 1,
        "entities": [
            {"id": 0, "components": {"Transform": {"position": [1, 0, 2]}, "Health": {"lives": x + 10}}}
        ],
    }


def test_cell_streamer_loads_and_unloads():
    world = mge.World()
    world.register_component(Health)
    calls = []

    def loader(x, y, z):
        calls.append((x, y, z))
        if x < 0:
            return None  # Empty cell
        scene = cell_scene(x, y, z)
        return json.dumps(scene) if x % 2 else scene  # Text or a dict

    origin = mge.FloatingOrigin()
    streamer = mge.CellStreamer(
        world, origin, loader, cell_size=10, load_radius=5, unload_radius=8, max_loads_per_update=2
    )
    streamer.flush(mge.Vec3(5, 0, 5))
    assert streamer.resident_count == len(set(calls)) > 1
    here = streamer.cell_entities(0, 0, 0)
    assert len(here) == 1
    assert world.get(here[0], Health).lives == 10
    p = world.get(here[0], mge.Transform).position
    assert (p.x, p.z) == (1, 2)
    assert streamer.cell_entities(50, 0, 0) is None

    streamer.flush(mge.Vec3(205, 0, 5))
    assert not world.is_alive(here[0])
    assert streamer.cell_entities(0, 0, 0) is None
    far = streamer.cell_entities(20, 0, 0)
    assert world.get(far[0], mge.Transform).position.x == pytest.approx(201)
    assert streamer.entity_count == len(world.each(Health))


def test_cell_streamer_loader_exception_is_raised():
    world = mge.World()
    origin = mge.FloatingOrigin()

    def broken(x, y, z):
        raise RuntimeError(f"cell {x}")

    streamer = mge.CellStreamer(world, origin, broken, cell_size=10, load_radius=5)
    with pytest.raises(RuntimeError, match="cell"):
        streamer.flush(mge.Vec3(5, 0, 5))
    streamer.update(mge.Vec3(5, 0, 5))  # Still usable
    with pytest.raises(ValueError):
        mge.CellStreamer(world, origin, broken, cell_size=0)
    with pytest.raises(TypeError):
        mge.CellStreamer(world, None, broken)

    del world
    gc.collect()
    streamer.update(mge.Vec3(100, 0, 0))  # The world is gone: inert
    assert streamer.resident_count == 0


class StreamingApp(mge.Application):
    def __init__(self):
        super().__init__(title="Stream", headless=True, max_frames=3)
        self.set_manual_clock(1.0 / 60.0)

    def on_init(self):
        self.world.register_component(Health)
        self.origin = mge.FloatingOrigin()
        self.streamer = mge.CellStreamer(self.world, self.origin, self.load_cell, cell_size=10, load_radius=5)
        return True

    def load_cell(self, x, y, z):
        return cell_scene(x, y, z)

    def on_update(self, dt):
        self.streamer.update(mge.Vec3(5, 0, 5))
        self.resident = self.streamer.resident_count


def test_cell_streamer_does_not_keep_the_app_alive():
    app = StreamingApp()
    assert app.run() == 0
    assert app.resident > 0
    ref = weakref.ref(app)
    del app
    gc.collect()
    assert ref() is None
