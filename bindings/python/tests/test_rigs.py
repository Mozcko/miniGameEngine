"""2D characters on skeletons (#534); mirrors tests/c/test_c_rigs.c."""

import json

import mge
import pytest

ARM = json.dumps(
    {
        "frameRate": 10,
        "armature": [
            {
                "name": "arm",
                "bone": [{"name": "root"}, {"name": "hand", "parent": "root", "length": 10, "transform": {"x": 20}}],
                "animation": [{"name": "point", "duration": 10, "playTimes": 1}],
            }
        ],
    }
)


def test_clips_layers_and_pieces() -> None:
    with pytest.raises(mge.EngineError):
        mge.Rig.load("rigs/missing_ske.json")
    with pytest.raises(mge.EngineError):
        mge.Rig.parse("{")
    rig = mge.Rig.load("rigs/fox_ske.json")
    assert rig.texture == "rigs/fox_tex.png"
    assert rig.clips == ["idle", "run", "jump", "fall", "wave"]
    assert rig.skins == ["default", "arctic"]
    assert "lantern" in rig.slots
    assert rig.clip_duration("idle") > 1

    fox = mge.RigPlayer(rig)
    del rig
    assert fox.clip() == "idle" and fox.clip(1) is None and fox.finished(1)
    fox.play("run")
    fox.play("wave", layer=1, joint="body")
    for bad in (lambda: fox.play("swim"), lambda: fox.play("wave", joint="wing"), lambda: fox.set_skin("desert")):
        with pytest.raises(KeyError):
            bad()
    with pytest.raises(ValueError):
        fox.play("wave", layer=-1)
    steps = 0
    for _ in range(60):
        fox.update(1 / 60)
        if fox.fired("step"):
            steps += 1
            assert "step" in fox.events
    assert steps >= 2
    fox.set_speed(0)
    fox.set_time(0.25)
    fox.stop(1, 0)
    fox.update(0.1)
    assert fox.time() == pytest.approx(0.25) and fox.clip(1) is None

    fox.set_skin("arctic")
    fox.set_piece("lantern", "")
    fox.set_piece("lantern", None)
    fox.set_color("eye", mge.Vec4(1, 0, 0, 1))
    with pytest.raises(KeyError):
        fox.set_piece("lantern", "sword")
    with pytest.raises(KeyError):
        fox.set_piece("hat", None)


def test_joints_and_goals() -> None:
    arm = mge.RigPlayer(mge.Rig.parse(ARM, armature="arm"))
    arm.update(0)
    at, tip = arm.joint("hand")
    assert (at.x, at.y, tip.x) == pytest.approx((20, 0, 30))
    with pytest.raises(KeyError):
        arm.joint("foot")
    place = mge.RigPlace(position=mge.Vec2(100, 50), scale=mge.Vec2(-2, 2))
    at, _ = arm.joint("hand", place)
    assert (at.x, at.y) == pytest.approx((60, 50))
    target = place.to_local(mge.Vec2(60, 90))
    assert (target.x, target.y) == pytest.approx((20, 20))
    arm.set_goal("hand", target)
    arm.update(0)
    _, tip = arm.joint("hand")
    assert (tip.x, tip.y) == pytest.approx((20, 10), abs=1e-3)
    arm.clear_goal("hand")
    arm.play("point")
    arm.update(2)
    assert arm.finished()
    _, tip = arm.joint("hand")
    assert tip.x == pytest.approx(30)


def test_draw(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("SDL_VIDEODRIVER", "offscreen")
    monkeypatch.setenv("SDL_AUDIODRIVER", "dummy")

    class Stage(mge.Application):
        def __init__(self) -> None:
            super().__init__(width=320, height=240, max_frames=3)
            self.drawn = 0

        def on_init(self) -> bool:
            rig = mge.Rig.load("rigs/fox_ske.json")
            self.texture = mge.Texture2D.load(rig.texture)
            self.fox = mge.RigPlayer(rig)
            return True

        def on_update(self, dt: float) -> None:
            self.fox.update(dt)

        def on_render(self) -> None:
            self.renderer.draw_rig(self.texture, self.fox, mge.RigPlace(mge.Vec2(160, 220)))
            self.drawn += 1

    app = Stage()
    if app.run() != 0:
        pytest.skip("No GPU")
    assert app.drawn == 3
