// Headless tests of the safe C# API (no window, GPU or audio device). The engine runs one app at a time on the
// calling thread, so the tests are not parallelised (see xunit.runner.json).
using System.Runtime.InteropServices;
using Mge;
using Xunit;

[StructLayout(LayoutKind.Sequential)]
public struct Velocity
{
    public float X, Y;
}

public class HeadlessTests
{
    private sealed class Sim : Game
    {
        public int Frames, Shutdowns;
        public Entity Entity;
        public ComponentId<Velocity> VelocityId;
        public float FinalX;

        public override bool Init(App app)
        {
            Entity = app.CreateEntity();
            Assert.True(app.IsValid(Entity));
            app.SetTransform(Entity, Transform.Identity with { Position = (1, 2, 3) });
            VelocityId = app.RegisterComponent<Velocity>("Velocity");
            app.AddComponent(Entity, VelocityId, new Velocity { X = 1, Y = 0.5f });
            Assert.Equal(VelocityId, app.RegisterComponent<Velocity>("Velocity")); // Same name and layout
            return true;
        }

        public override void Update(App app, float dt)
        {
            Frames++;
            Assert.True(app.UpdateComponent(Entity, VelocityId, (ref Velocity v) => v.X += 1));
        }

        public override void Shutdown(App app)
        {
            Shutdowns++;
            FinalX = app.GetComponent(Entity, VelocityId)!.Value.X;
            Assert.Equal((1f, 2f, 3f), app.GetTransform(Entity)!.Value.Position);
        }
    }

    [Fact]
    public void RunsHeadlessWithEntitiesComponentsAndCallbacks()
    {
        var sim = new Sim();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(30), sim));
        Assert.Equal(30, sim.Frames);
        Assert.Equal(1, sim.Shutdowns);
        Assert.Equal(31f, sim.FinalX);
    }

    private sealed class Errors : Game
    {
        public override bool Init(App app)
        {
            var missing = new Entity(12345);
            Assert.False(app.IsValid(missing));
            var e = Assert.Throws<MgeException>(() => app.SetTransform(missing, Transform.Identity));
            Assert.NotEqual(0, e.Code);
            Assert.Throws<MgeException>(() => app.RegisterComponent<Velocity>(""));
            Assert.Throws<MgeException>(() => app.LoadScene("no/such/scene.json"));
            return true;
        }
    }

    [Fact]
    public void ErrorsBecomeExceptions() => Assert.Equal(0, App.Run(Config.HeadlessFrames(2), new Errors()));

    private sealed class Thrower : Game
    {
        public override void Update(App app, float dt) => throw new InvalidDataException("boom");
    }

    [Fact]
    public void AnExceptionStopsTheAppAndIsRethrownAfterShutdown()
    {
        var ex = Assert.Throws<InvalidOperationException>(() => App.Run(Config.HeadlessFrames(10), new Thrower()));
        Assert.IsType<InvalidDataException>(ex.InnerException);
    }

    private sealed class Escaper : Game
    {
        public App? Kept;
        public override bool Init(App app)
        {
            Kept = app;
            return true;
        }
    }

    [Fact]
    public void AnAppUsedOutsideItsCallbackThrows()
    {
        var game = new Escaper();
        App.Run(Config.HeadlessFrames(1), game);
        Assert.Throws<ObjectDisposedException>(() => game.Kept!.CreateEntity());
    }

    private sealed class Scenes(string path, bool save) : Game
    {
        public int Loaded;
        public override bool Init(App app)
        {
            if (save)
            {
                var e = app.CreateEntity();
                app.SetTransform(e, Transform.Identity with { Position = (7, 8, 9) });
                app.SaveScene(path);
            }
            else
            {
                Loaded = app.LoadScene(path);
            }
            return true;
        }
    }

    [Fact]
    public void ScenesRoundTripThroughFiles()
    {
        var path = Path.Combine(Path.GetTempPath(), "mge_csharp_scene_test.json");
        Assert.Equal(0, App.Run(Config.HeadlessFrames(1), new Scenes(path, true)));
        var load = new Scenes(path, false);
        Assert.Equal(0, App.Run(Config.HeadlessFrames(1), load));
        Assert.Equal(1, load.Loaded);
        File.Delete(path);
    }

    [Fact]
    public void CallbacksSurviveGarbageCollection()
    {
        // Collect aggressively inside the run: the game and callbacks stay reachable for the engine
        var game = new Collector();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(20), game));
        Assert.Equal(20, game.Frames);
    }

    private sealed class Collector : Game
    {
        public int Frames;
        public override void Update(App app, float dt)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
            Frames++;
        }
    }
}
