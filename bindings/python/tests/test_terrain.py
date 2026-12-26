"""Terrain (#525)."""

import array

import mge
import pytest
from mge import Terrain, TerrainRule, Vec3


def test_heights():
    t = Terrain(33, 33, origin=Vec3(-16, 5, -16))
    assert t.size == (33, 33) and t.spacing == 1
    with pytest.raises(ValueError):
        Terrain(1, 33)
    with pytest.raises(mge.EngineError):
        Terrain.from_png("no/such/file.png", 0, 1)
    t.raise_ground(0, 0, 6, 3)
    assert t.height_at(0, 0) == 8 and t.height_at(9, 0) == 5
    point, normal = t.raycast(Vec3(0.5, 50, 0.5), Vec3(0, -2, 0), 100)
    assert 7 < point.y < 8 and normal.y > 0.5
    assert t.raycast(Vec3(0.5, 50, 0.5), Vec3(0, -2, 0), 10) is None
    assert t.normal_at(3, 0).x > 0.1
    t.smooth_all(2)
    t.smooth(0, 0, 3)
    assert t.height_at(0, 0) < 8
    t.flatten(0, 0, 8, 6)
    assert array.array("f", t.heights())[16 * 33 + 16] == 1

    slope = [i % 33 for i in range(33 * 33)]
    for heights in (slope, array.array("f", slope), array.array("d", slope), array.array("f", slope).tobytes()):
        t.raise_ground(0, 0, 6, 3)
        t.set_heights(heights)
        assert t.height_at(-6, 2) == 15 and t.height_at(0, 0) == 21
    with pytest.raises(ValueError):
        t.set_heights(slope[1:])
    with pytest.raises(TypeError):
        t.set_heights(array.array("i", slope))

    t.add_noise(height=4, size=20, bend=3)
    assert t.height_at(-6, 2) != 15 and abs(t.height_at(-6, 2) - 15) <= 4
    with pytest.raises(ValueError):
        t.add_noise(octaves=0)
    t.origin = Vec3(0, 0, 0)
    assert t.height_at(2, 1) == array.array("f", t.heights())[33 + 2]


def test_layers():
    t = Terrain(65, 65)
    assert t.layer_at(32, 32) == 0
    t.raise_ground(32, 32, 20, 30)
    t.apply_rules([TerrainRule(1, min_slope=35), TerrainRule(2, min_height=26)])
    t.paint(2, 2, 4, layer=5)
    assert [t.layer_at(*at) for at in ((60, 2), (22, 32), (32, 32), (2, 2))] == [0, 1, 2, 5]
    with pytest.raises(ValueError):
        TerrainRule(8)
    with pytest.raises(ValueError):
        t.paint(2, 2, 4, layer=-1)
    t.set_look(pbr=True, variation=0.5)
    t.set_layer(0, color=Vec3(1, 0, 0))  # Nothing without a GPU
    with pytest.raises(ValueError):
        t.set_layer(8)


def test_standing_on_it():
    t = Terrain(65, 65)
    t.raise_ground(32, 32, 20, 6)
    feet, grounded = Vec3(8, 0, 32), False
    for _ in range(480):
        move = t.move_capsule(feet, 0.3, 1.8, Vec3(0.1, -0.05, 0), was_grounded=grounded)
        feet, grounded = move.feet, move.grounded
    assert grounded and feet.x > 50

    world = mge.World()
    ground = world.create()
    world.add(ground, mge.Transform())
    world.add(ground, t.rigid_body())
    box = world.create()
    world.add(box, mge.Transform(position=Vec3(32, 8, 32)))
    world.add(box, mge.RigidBody.box(Vec3(0.5, 0.5, 0.5)))
    physics = mge.PhysicsWorld()
    for _ in range(120):
        physics.step(world, 1 / 60)
    assert abs(world.get(box, mge.Transform).position.y - 6.5) < 0.1


def test_drawing(tmp_path, monkeypatch):
    """A flat terrain, painted while it is drawn."""
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("SDL_AUDIODRIVER", "dummy")
