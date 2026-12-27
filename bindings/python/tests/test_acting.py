"""Overlays, gestures, faces, mouths and springs (#541-#550); mirrors tests/c/test_c_acting.c."""

import json
from pathlib import Path

import mge
import pytest

DATA = Path(__file__).resolve().parents[2] / "testdata"
GESTURES = {
    "format": "mge-gestures",
    "gestures": {
        "wave": {"clip": "Spin", "blend": "additive"},
        "bow": {"turns": {"Bone": [[0, [0, 0, 0]], [0.1, [30, 0, 0]], [0.2, [0, 0, 0]]]}},
        "fly": {"clip": "Fly"},
    },
}
FACE = {"format": "mge-face", "emotions": {"proud": {"turns": {"Bone": [-10, 0, 0]}}}}


class Stage(mge.Application):
    def __init__(self, frames=101):
        super().__init__(headless=True, max_frames=frames)
        self.set_manual_clock(1.0 / 60.0)
        self.ana = mge.Model.load(str(DATA / "skinned.gltf"), self).instantiate()
        self.bea = mge.Model.load(str(DATA / "face.gltf"), self).instantiate()


def test_viseme_tracks():
    track = mge.VisemeTrack.from_text("Mama, papa.", 1.0, "es")
    assert track.duration == pytest.approx(1.0)
    seconds, names, weights = zip(*track.keys)
    assert "PP" in names and list(seconds) == sorted(seconds) and min(weights) >= 0
    assert mge.VisemeTrack.from_text("Hello there").duration > 0.3
    with pytest.raises(mge.EngineError):
        mge.VisemeTrack.parse("nothing of the kind")
    with pytest.raises(mge.EngineError):
        mge.VisemeTrack.load("no/such.visemes")


def test_errors():
    stage = Stage()
    ana = stage.ana
    with pytest.raises(KeyError):
        ana.overlay_clip("Jump", 0)
    with pytest.raises(KeyError):
        ana.gesture("nod")  # It knows none yet
    with pytest.raises(mge.EngineError, match="mge-gestures"):
        ana.parse_gestures("{}")
    with pytest.raises(mge.EngineError):
        ana.load_gestures("no/such.gestures.json")
    with pytest.raises(mge.EngineError):
        ana.face_from_model()  # Without morph targets
    with pytest.raises(mge.EngineError, match="/nose"):
        ana.parse_face('{"format": "mge-face", "nose": 1}')
    with pytest.raises(mge.EngineError):
        ana.load_face("no/such.face.json")
    with pytest.raises(KeyError):
        ana.viseme("zz")
    assert ana.emotion("proud") == 0 and ana.lids == 0 and not ana.is_speaking and not ana.is_gesturing()
    stage.world.destroy(ana.entity)
    with pytest.raises(mge.EngineError):
        ana.gesture("nod")


def test_acting():
    class Play(Stage):
        def on_init(self):
            ana, bea = self.ana, self.bea
            ana.basic_gestures("Bone")
            ana.parse_gestures(json.dumps(GESTURES))  # Together with the others
            for name in ("nod", "wave", "bow"):
                ana.gesture(name)
            for name in ("fly", "shrug"):  # No such clip, no shoulders
                with pytest.raises(KeyError):
                    ana.gesture(name)
            ana.parse_face(json.dumps(FACE))
            ana.feel("proud", 0.8, seconds=0)
            bea.face_from_model()
            bea.set_idle_face(blink_every=0, glance_every=0)
            bea.feel("angry", 0.6, 0.2)
            with pytest.raises(KeyError):
                bea.feel("proud")
            bea.speak(mge.VisemeTrack.from_text("Mama, papa.", 1.0, "es"))

        def on_update(self, dt):
            ana, bea, frame = self.ana, self.bea, self.time.frame_count
            ana.clear_overlay()
            ana.overlay_clip("Idle", frame / 60, weight=0.5, joint="Bone", blend=mge.LayerBlend.ADDITIVE_FROM_REST)
            ana.overlay_turn("Bone", mge.Vec3(10, 0, 0))
            bea.clear_overlay()
            bea.overlay_morph("mouthFrownLeft", 0.5)
            if frame == 6:
                assert 0.05 < bea.emotion("angry") < 0.55 and bea.is_speaking
                assert ana.is_gesturing("bow") and ana.is_gesturing("wave")
                assert ana.emotion("proud") == pytest.approx(0.8)
            elif frame == 30:
                assert bea.emotion("angry") == pytest.approx(0.6) and bea.lids == 0
                assert ana.is_gesturing("nod") and not ana.is_gesturing("bow")
                bea.blink()
                bea.look(left=10, up=-5)
                bea.feel(seconds=0.1)
                ana.stop_gesture()
            elif frame == 35:
                assert bea.lids > 0.3
            elif frame == 60:
                assert not ana.is_gesturing() and bea.lids == 0 and bea.emotion("angry") < 1e-3
            elif frame == 80:
                assert not bea.is_speaking
            if frame > 80:
                bea.voice_level(0.9)
            if frame == 99:
                assert bea.viseme("aa") > 0.2
                self.done = True

    play = Play()
    assert play.run() == 0 and play.done


def test_mouth_follows_the_audio():
    class Talk(Stage):
        def on_init(self):
            self.bea.speak(mge.VisemeTrack.from_text("Hello", 1.0))

        def on_update(self, dt):
            self.bea.follow_voice(0.1)  # The voice has stopped there
            if self.time.frame_count == 100:
                self.held = self.bea.is_speaking
                self.bea.stop_speaking()
                self.stopped = not self.bea.is_speaking

    talk = Talk()
    assert talk.run() == 0 and talk.held and talk.stopped


def test_attention():
    class Watch(Stage):
        def on_init(self):
            ana, bea = self.ana, self.bea
            with pytest.raises(KeyError):
                ana.set_attention("Nose")
            with pytest.raises(mge.EngineError):
                ana.attention_settings
            assert ana.attention_target is None and ana.attention_gaze[2] == 0
            ana.set_attention("Bone")
            ana.set_attention_joint("Bone", share=1, sides=40, up=20)
            with pytest.raises(KeyError):
                ana.set_attention_joint("Body", 1, 40, 20)
            bea.set_attention()  # Only a face
            settings = bea.attention_settings
            assert settings.strength == 1 and settings.reach.x > 90
            settings.eyes = mge.Vec3(0, 0.5, 0)
            bea.attention_settings = settings
            assert bea.attention_settings.eyes.y == 0.5
            settings.reach = mge.Vec2(-1, 0)
            with pytest.raises(ValueError):
                bea.attention_settings = settings
            self.world.get(bea.entity, mge.Transform).position = mge.Vec3(0, 0, 4)
            for wrong in ({}, {"target": ana.entity}):
                with pytest.raises(ValueError):
                    ana.look_at("it", **wrong)
            ana.look_at("bea", bea.entity, priority=1)
            ana.look_at("noise", point=mge.Vec3(-3, 0.5, 3), priority=2)
            bea.look_at("ana", ana.entity)

        def on_update(self, dt):
            ana, frame = self.ana, self.time.frame_count
            if frame == 30:
                head, eyes, weight = ana.attention_gaze
                assert ana.attention_target == "noise" and weight > 0.5
                assert head.x == pytest.approx(-45, abs=3) and eyes.x == pytest.approx(-45, abs=3)
                assert self.bea.attention_target is None  # It is behind her
                ana.look_away("noise")
            elif frame == 60:
                assert ana.attention_target == "bea"
                ana.look_away()
            elif frame == 90:
                assert ana.attention_target is None
                self.done = True

    watch = Watch()
    assert watch.run() == 0 and watch.done


def test_springs():
    class Cat(mge.Application):
        def on_init(self):
            self.set_manual_clock(1.0 / 60.0)
            self.cat = cat = mge.Model.load(str(DATA / "tail.gltf"), self).instantiate()
            with pytest.raises(KeyError):
                cat.add_spring("Ear")
            with pytest.raises(mge.EngineError):
                cat.set_springs()
            assert cat.add_springs("TAIL") == 1 and cat.add_springs("ear") == 0
            chain = mge.SpringChain()
            assert chain.stiffness > 0 and chain.max_degrees > 0
            chain.stiffness = 1.5
            cat.add_spring("Tail_1", chain)  # The same one
            cat.add_spring_collider(mge.Vec3(0, -0.5, 0), 0.05, joint="Head")
            cat.add_spring_bone_collider("Head", "Tail_1", 0.01)
            with pytest.raises(KeyError):
                cat.add_spring_bone_collider("Head", "Ear", 0.01)
            with pytest.raises(ValueError):
                cat.add_spring_collider(mge.Vec3(0, 0, 0), -1)
            assert cat.joint("Ear") is None

        def behind(self):  # How far the end of the tail is
            return self.cat.joint("Head").position.x - self.cat.joint("Tail_3").position.x

        def on_update(self, dt):
            frame = self.time.frame_count
            if 10 <= frame < 30:  # 3 m/s, all of a sudden
                self.world.get(self.cat.entity, mge.Transform).position += mge.Vec3(0.05, 0, 0)
            if frame == 9:
                assert abs(self.behind()) < 1e-3
            elif frame == 15:
                assert self.behind() > 0.05
                self.cat.reset_springs()
            elif frame == 40:
                self.cat.set_springs(wind=mge.Vec3(-9, 0, 0))
            elif frame == 98:
                assert self.behind() > 0.03
                self.cat.clear_springs()
            elif frame == 100:
                assert abs(self.behind()) < 1e-3
                self.done = True

    cat = Cat(headless=True, max_frames=101)
    assert cat.run() == 0 and cat.done
