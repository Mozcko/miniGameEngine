"""Characters that go to their marks (#546); mirrors tests/c/test_c_staging.c."""

from pathlib import Path

import mge
import pytest

DATA = Path(__file__).resolve().parents[2] / "testdata"
DOOR = mge.Vec3(3, 0, 0)
BENCH = mge.Vec3(0, 0, 3)


def stage():
    marks = mge.StageSet()
    marks.set_mark("door", DOOR, yaw=90)
    marks.set_mark("bench", BENCH, yaw=-90, pose="sit")
    with pytest.raises(ValueError):
        marks.set_mark("", BENCH)
    corners = [mge.Vec3(-9, 0, -9), mge.Vec3(9, 0, -9), mge.Vec3(-9, 0, 9), mge.Vec3(9, 0, 9)]
    marks.set_floor(mge.NavMesh(corners, [0, 2, 1, 1, 2, 3]))
    return marks


class Scene(mge.Application):
    def __init__(self):
        super().__init__(headless=True, max_frames=200)
        self.set_manual_clock(1.0 / 60.0)
        self.ana = mge.Model.load(str(DATA / "skinned.gltf"), self).instantiate()
        self.stage = stage()

    def position(self):
        return self.world.get(self.ana.entity, mge.Transform).position

    def is_at(self, x, z):
        at = self.position()
        return at.x == pytest.approx(x, abs=1e-3) and at.z == pytest.approx(z, abs=1e-3)


def test_errors():
    scene = Scene()
    ana = scene.ana
    with pytest.raises(mge.EngineError, match="set_staging"):
        ana.walk_to_mark(scene.stage, "door")
    assert ana.staging_seconds_left == 0 and ana.staging_pose is None
    for wrong in ({"idle": "Jump"}, {"root": "Nose"}):
        with pytest.raises(KeyError):
            ana.set_staging(**wrong)
    ana.set_staging("Idle")
    with pytest.raises(KeyError):
        ana.walk_to_mark(scene.stage, "door")  # How?
    with pytest.raises(KeyError):
        ana.set_gait("walk", "Jump")
    with pytest.raises(ValueError):
        ana.set_gait("walk", "Spin", -1)
    ana.set_gait("walk", "Spin", 2)
    with pytest.raises(KeyError):
        ana.set_staging_pose("sit", loop="Jump")
    with pytest.raises(KeyError):
        ana.walk_to_mark(scene.stage, "window")
    with pytest.raises(KeyError):
        ana.place_at_mark(scene.stage, "window")
    with pytest.raises(KeyError):
        ana.walk_to(DOOR, gait="run")
    with pytest.raises(ValueError):
        ana.walk_to(DOOR, seconds=-1)
    with pytest.raises(mge.EngineError):
        ana.walk_to(mge.Vec3(90, 0, 0), scene.stage)  # Outside of the floor


def test_walks():
    class Walks(Scene):
        done = False

        def on_init(self):
            self.ana.set_staging("Idle")
            self.ana.set_gait("walk", "Spin", 2)
            self.ana.set_staging_pose("sit", loop="Idle", approach=0.5)

        def on_update(self, dt):
            ana, frame = self.ana, self.time.frame_count
            if frame == 1:
                ana.walk_to_mark(self.stage, "door", seconds=1)
                assert ana.staging_seconds_left == pytest.approx(1, abs=1e-4)
            elif frame == 70:
                assert ana.staging_seconds_left == 0 and self.is_at(3, 0)
                ana.walk_to_mark(self.stage, "bench")
                assert ana.staging_pose == "sit"
                ana.finish_staging()
            elif frame == 72:
                assert self.is_at(0, 3)
                ana.stand()
                assert ana.staging_pose is None
                ana.finish_staging()
            elif frame == 74:
                assert self.is_at(-0.5, 3)  # In front of the bench
                ana.walk_to(DOOR, short_of=1, seconds=0.5)
            elif frame == 110:
                at = self.position()
                assert (mge.Vec3(at.x - 3, 0, at.z)).length() == pytest.approx(1, abs=1e-3)
                ana.turn_to(BENCH, 0.2)
                assert ana.staging_seconds_left == pytest.approx(0.2, abs=1e-4)
                ana.stop_staging()
                assert ana.staging_seconds_left == 0
                ana.place_at_mark(self.stage, "bench")
            elif frame == 112:
                assert self.is_at(0, 3)
                self.done = True
                self.request_stop()

    scene = Walks()
    assert scene.run() == 0
    assert scene.done
