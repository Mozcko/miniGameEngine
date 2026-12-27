// Characters that go to their marks (#546); mirrors tests/c/test_c_staging.c
using Xunit;

namespace Mge.Tests;

public class StagingTests
{
    private sealed class Scene(StageSet stage) : Game
    {
        private Model? _model;
        private Entity _ana;
        private int _step;
        private float _elapsed;
        public bool Done;

        public override bool Init(App app)
        {
            _model = Model.Load(app, Path.Combine(AppContext.BaseDirectory, "data", "skinned.gltf"))!;
            _ana = _model.Instantiate(app)!.Value;
            var ana = new Actor(app, _ana);
            Assert.Throws<MgeException>(() => ana.WalkTo(stage, "door")); // No staging yet
            Assert.Throws<MgeException>(() => ana.SetStaging("Jump"));
            Assert.Throws<MgeException>(() => ana.SetStaging(root: "Nose"));
            ana.SetStaging("Idle");
            Assert.Throws<MgeException>(() => ana.WalkTo(stage, "door")); // How?
            Assert.Throws<MgeException>(() => ana.SetGait("walk", "Jump"));
            ana.SetGait("walk", "Spin", 20);
            Assert.Throws<MgeException>(() => ana.SetStagingPose("sit", loop: "Jump"));
            ana.SetStagingPose("sit", loop: "Idle", approach: 0.5f);
            Assert.Throws<MgeException>(() => ana.WalkTo(stage, "window"));
            Assert.Throws<MgeException>(() => ana.PlaceAt(stage, "window"));
            Assert.Throws<MgeException>(() => ana.WalkTo((90, 0, 0), stage)); // Outside of the floor
            Assert.Equal(0, ana.StagingSecondsLeft);
            Assert.Null(ana.StagingPose);
            return true;
        }

        private static void IsAt(Actor actor, float x, float z)
        {
            var at = actor.App.GetTransform(actor.Entity)!.Value.Position;
            Assert.Equal(x, at.X, 1e-3f);
            Assert.Equal(z, at.Z, 1e-3f);
        }

        public override void Update(App app, float dt)
        {
            _elapsed += dt;
            Assert.True(_elapsed < 5, $"stuck at {_step}");
            var ana = new Actor(app, _ana);
            if (ana.StagingSecondsLeft > 0) return;
            switch (++_step)
            {
                case 1:
                    ana.WalkTo(stage, "door", seconds: 0.1f);
                    Assert.Equal(0.1f, ana.StagingSecondsLeft, 1e-4f);
                    break;
                case 2:
                    IsAt(ana, 3, 0);
                    ana.WalkTo(stage, "bench");
                    Assert.Equal("sit", ana.StagingPose);
                    break;
                case 3:
                    IsAt(ana, 0, 3);
                    ana.Stand();
                    Assert.Null(ana.StagingPose);
                    break;
                case 4:
                    IsAt(ana, -0.5f, 3); // In front of the bench
                    ana.WalkTo((3, 0, 0), yaw: 180, shortOf: 1, seconds: 0.1f);
                    break;
                case 5:
                    var at = app.GetTransform(_ana)!.Value.Position;
                    Assert.Equal(1, MathF.Sqrt((at.X - 3) * (at.X - 3) + at.Z * at.Z), 1e-3f);
                    ana.TurnTo((0, 0, 3), 60);
                    Assert.True(ana.StagingSecondsLeft > 50);
                    ana.StopStaging();
                    Assert.Equal(0, ana.StagingSecondsLeft);
                    ana.PlaceAt(stage, "bench");
                    ana.FinishStaging();
                    break;
                case 7:
                    IsAt(ana, 0, 3);
                    Done = true;
                    app.RequestStop();
                    break;
            }
        }
    }

    [Fact]
    public void GoesToItsMarks()
    {
        using var stage = new StageSet();
        stage.SetMark("door", (3, 0, 0), 90);
        stage.SetMark("bench", (0, 0, 3), -90, "sit");
        Assert.Throws<MgeException>(() => stage.SetMark("", (0, 0, 0)));
        stage.SetFloor(null);
        using (var floor = NavMesh.Build([-9, 0, -9, 9, 0, -9, -9, 0, 9, 9, 0, 9], [0, 2, 1, 1, 2, 3])!)
            stage.SetFloor(floor); // It keeps a copy
        var scene = new Scene(stage);
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), scene));
        Assert.True(scene.Done);
    }
}
