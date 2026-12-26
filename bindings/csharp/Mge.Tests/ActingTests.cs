// Overlays, gestures, faces and mouths (#541-#545); mirrors tests/c/test_c_acting.c
using Xunit;

namespace Mge.Tests;

public class ActingTests
{
    private const string Gestures = """
        {"format":"mge-gestures","gestures":{"wave":{"clip":"Spin","blend":"additive"},"fly":{"clip":"Fly"}}}
        """;
    private const string Proud = """{"format":"mge-face","emotions":{"proud":{"turns":{"Bone":[-10,0,0]}}}}""";

    private sealed class Stage : Game
    {
        private Model? _body, _head;
        private Entity _ana, _bea;
        private float _elapsed;
        public bool Angry, Waved, Silent, Looks;

        public override bool Init(App app)
        {
            _body = Model.Load(app, Path.Combine(AppContext.BaseDirectory, "data", "skinned.gltf"))!;
            _head = Model.Load(app, Path.Combine(AppContext.BaseDirectory, "data", "face.gltf"))!;
            _ana = _body.Instantiate(app)!.Value;
            _bea = _head.Instantiate(app)!.Value;

            var ana = new Actor(app, _ana);
            Assert.Throws<MgeException>(() => ana.Gesture("nod")); // It knows none yet
            Assert.Throws<MgeException>(() => ana.LoadGestures("no/such.gestures.json"));
            Assert.Throws<MgeException>(() => ana.LoadFace("no/such.face.json"));
            Assert.Throws<MgeException>(() => ana.FaceFromModel()); // Without morph targets
            Assert.Contains("mge-gestures", Assert.Throws<MgeException>(() => ana.ParseGestures("{}")).Message);
            ana.BasicGestures("Bone");
            ana.ParseGestures(Gestures);
            ana.Gesture("nod");
            ana.Gesture("wave", from: 0.8f);
            Assert.Throws<MgeException>(() => ana.Gesture("fly")); // No such clip
            Assert.True(ana.IsGesturing() && ana.IsGesturing("nod"));
            ana.StopGesture("nod");
            ana.ParseFace(Proud);
            ana.Feel("proud", 0.8f, 0);
            Assert.Throws<MgeException>(() => ana.Feel("angry"));

            Assert.Throws<MgeException>(() => ana.SetAttention("Nose"));
            Assert.Throws<MgeException>(() => ana.AttentionSettings);
            Assert.Null(ana.AttentionTarget);
            ana.SetAttention("Bone");
            ana.SetAttentionJoint("Bone", 1, 40, 20);
            Assert.Throws<MgeException>(() => ana.SetAttentionJoint("Body", 1, 40, 20));
            Assert.Throws<MgeException>(() => ana.LookAt("it", _ana)); // At itself
            ana.LookAt("bea", _bea, (0, 0, 9), priority: 1);
            ana.LookAt("noise", (-3, 0.5f, 3), priority: 2);
            var settings = ana.AttentionSettings;
            Assert.True(settings.Strength == 1 && settings.Reach.Sides > 90);
            settings.HeadSeconds = 0.2f;
            ana.SetAttentionSettings(settings);
            Assert.Equal(settings, ana.AttentionSettings);
            settings.Reach.Sides = -1;
            Assert.Throws<MgeException>(() => ana.SetAttentionSettings(settings));

            var bea = new Actor(app, _bea);
            bea.FaceFromModel();
            bea.SetIdleFace(0, 0);
            bea.Look(10, -5);
            bea.Feel("angry", 0.6f, 0.2f);
            using var track = VisemeTrack.FromText("Mama, papa.", 0.3f, "es");
            Assert.Equal(0.3f, track.Duration, 0.001f);
            Assert.Contains(track.Keys, k => k.Viseme == "PP");
            bea.Speak(track);
            Assert.True(bea.IsSpeaking);
            return true;
        }

        public override void Update(App app, float dt)
        {
            _elapsed += dt;
            var ana = new Actor(app, _ana);
            ana.ClearOverlay();
            ana.OverlayClip("Idle", _elapsed, weight: 0.5f, joint: "Bone", blend: LayerBlend.Additive);
            ana.OverlayTurn("Bone", (10, 0, 0));
            Assert.Throws<MgeException>(() => ana.OverlayClip("Jump", 0));
            if (_elapsed < 0.1f) Assert.True(ana.AttentionTarget is null or "noise");
            else ana.LookAway("noise");
            var gaze = ana.AttentionGaze;
            Looks = ana.AttentionTarget == "bea" && gaze.Weight > 0.5f && MathF.Abs(gaze.Head.Left) < 5 && MathF.Abs(gaze.Eyes.Left) < 5;
            Waved = !ana.IsGesturing("wave");

            var bea = new Actor(app, _bea);
            bea.OverlayMorph("mouthFrownLeft", 0.5f);
            Angry = MathF.Abs(bea.Emotion("angry") - 0.6f) < 0.001f;
            Silent = !bea.IsSpeaking;
            if (!(Angry && Waved && Silent && Looks) && _elapsed < 5) return;
            Assert.Equal(0, bea.Lids);
            Assert.InRange(bea.Viseme("PP"), 0, 1);
            Assert.Equal(0, bea.Viseme("zz"));
            bea.Blink();
            bea.VoiceLevel(0.5f);
            bea.FollowVoice(0);
            bea.StopSpeaking();
            app.RequestStop();
        }

        public override void Shutdown(App app)
        {
            _body?.Dispose();
            _head?.Dispose();
        }
    }

    [Fact]
    public void Acting()
    {
        Assert.Throws<MgeException>(() => VisemeTrack.Load("no/such.visemes"));
        Assert.Throws<MgeException>(() => VisemeTrack.Parse("nothing of the kind"));
        var stage = new Stage();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), stage));
        Assert.True(stage.Angry && stage.Waved && stage.Silent && stage.Looks);
    }
}
