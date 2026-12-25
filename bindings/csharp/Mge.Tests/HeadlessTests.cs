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

    private sealed class Pad : Game
    {
        public int Frame;
        public bool Done;

        public override bool Init(App app)
        {
            Assert.Equal(0, app.GamepadCount);
            Assert.Equal("", app.GamepadName(0));
            app.InjectGamepad(1, true, "Test Pad");
            Assert.Equal(1, app.GamepadCount);
            Assert.True(app.GamepadConnected(1));
            Assert.Equal("Test Pad", app.GamepadName(1));

            app.BindAction("Jump", "Space");
            app.BindActionGamepad("Jump", 1, "South");
            Assert.Throws<MgeException>(() => app.BindActionGamepad("Jump", 1, "Banana"));
            app.BindAxis("MoveX", "A", "D");
            app.BindAxisGamepad("MoveX", 1, "LeftX");
            Assert.Throws<MgeException>(() => app.BindAxisGamepad("MoveX", 9, "LeftX"));

            Assert.Equal(InputDevice.KeyboardMouse, app.LastInputDevice);
            app.InjectGamepadButton(1, "South", true);
            Assert.True(app.GamepadButtonDown(1, "South"));
            Assert.True(app.GamepadButtonPressed(1, "South"));
            Assert.True(app.ActionPressed("Jump"));
            Assert.Equal(InputDevice.Gamepad, app.LastInputDevice);
            Assert.Equal(1, app.LastGamepad);

            app.InjectGamepadAxis(1, "LeftX", 0.05f); // Drift: removed by the deadzone
            Assert.Equal(0f, app.GamepadAxis(1, "LeftX"));
            app.InjectGamepadAxis(1, "LeftX", -1f);
            Assert.Equal(-1f, app.Axis("MoveX"));
            Assert.Equal((-1f, 0f), app.GamepadStick(1, true));
            Assert.False(app.GamepadRumble(1, 0.5f, 0.5f, 100)); // No window: false, not an error

            Assert.Equal((0f, 0f), app.MouseDelta);
            app.SetCursorLocked(false);
            // Headless: rendering, sky, UI and audio calls are harmless no-ops
            app.SetLighting(Lighting.Default);
            app.SetTimeOfDay(18.5f);
            app.AdvanceSky(0.5f);
            app.RectOutline(1, 2, 30, 40, (1, 1, 1, 1), 2);
            app.Line(0, 0, 10, 10, (1, 1, 1, 1));
            app.SetMasterVolume(0.8f);
            app.SetSfxVolume(0.5f);
            app.SetMusicVolume(0.5f);
            app.SetMuted(true);
            app.PlaySong("platformer", 0.5f);
            app.StopSong();
            Mesh.Plane(app, 2, 2)?.Dispose(); // Inert without a GPU
            Mesh.Cylinder(app, 0.5f, 1, 12)?.Dispose();
            return true;
        }

        public override void Update(App app, float dt)
        {
            if (++Frame != 2) return;
            // Pressed lasts one frame; held stays down
            Assert.True(app.GamepadButtonDown(1, "South"));
            Assert.False(app.GamepadButtonPressed(1, "South"));
            app.InjectGamepadButton(1, "South", false);
            Assert.True(app.GamepadButtonReleased(1, "South"));
            app.InjectGamepad(1, false);
            Assert.Equal(0, app.GamepadCount);
            Done = true;
        }
    }

    [Fact]
    public void GamepadsBindingsAndSimpleCallsWorkHeadless()
    {
        var pad = new Pad();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(4), pad));
        Assert.True(pad.Done);
    }

    private sealed class Models : Game
    {
        private Model? _model;
        private AnimatorController? _controller;
        private Entity _root, _second;
        private int _frames, _steps;
        private float _elapsed;
        public int Phase;
        public bool TimeAdvanced;

        public override bool Init(App app)
        {
            var gltf = File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "data", "skinned.gltf"));
            _model = Model.LoadMemory(app, gltf);
            Assert.NotNull(_model);
            Assert.Equal(2, _model!.NodeCount);
            Assert.Equal(1, _model.MeshCount);
            Assert.Equal(2, _model.ClipCount);
            Assert.Equal("Spin", _model.ClipName(0));
            Assert.Null(_model.ClipName(2));
            Assert.Equal(1, _model.FindClip("Idle"));
            Assert.Null(_model.FindClip("Jump"));
            Assert.Equal(1f, _model.ClipDuration(0), 5);
            Assert.Null(Model.Load(app, "does/not/exist.glb"));
            Assert.Null(Model.LoadMemory(app, "not gltf"u8));

            _root = _model.Instantiate(app)!.Value;
            var body = app.FindNode(_root, "Body");
            Assert.NotNull(body);
            Assert.NotEqual(body, app.FindNode(_root, "Bone"));
            Assert.Null(app.FindNode(_root, "Nope"));
            Assert.Throws<MgeException>(() => app.PlayAnimation(app.CreateEntity(), 0));
            app.PlayAnimation(_root, 0, true, 2f);

            // Idle → Run while speed > 0.5, back when it drops; "step" event inside Run
            var c = new AnimatorController();
            c.AddParameter("speed", AnimatorParameter.Float);
            Assert.Throws<MgeException>(() => c.AddParameter("speed", AnimatorParameter.Bool));
            c.AddParameter("hit", AnimatorParameter.Trigger);
            int idle = c.AddState("Idle", 1, _model.ClipDuration(1))!.Value;
            int run = c.AddState("Run", 0, 0.1f)!.Value;
            Assert.Equal((0, 1), (idle, run));
            Assert.Null(c.AddState("Bad", 0, 0f));
            c.AddEvent(run, 0.05f, "step");
            c.SetDefaultState(idle);
            int toRun = c.AddTransition(idle, run)!.Value;
            int toIdle = c.AddTransition(run, idle)!.Value;
            c.AddCondition(toRun, "speed", AnimatorCondition.Greater, 0.5f);
            c.AddCondition(toIdle, "speed", AnimatorCondition.Less, 0.5f);
            Assert.Throws<MgeException>(() => c.AddCondition(toIdle, "nope", AnimatorCondition.IsTrue));

            _second = _model.Instantiate(app)!.Value;
            app.AttachAnimator(_second, c);
            Assert.Equal(idle, app.AnimatorState(_second));
            Assert.Equal("Idle", app.AnimatorStateName(_second));
            Assert.Null(app.AnimatorState(_root));
            app.SetAnimatorBool(_second, "speed", false); // Wrong type: ignored
            app.SetAnimatorTrigger(_second, "hit");
            _controller = c;
            return true;
        }

        public override void Update(App app, float dt)
        {
            _frames++;
            _elapsed += dt;
            if (app.AnimationTime(_root) > 0f) TimeAdvanced = true;
            foreach (var e in app.AnimatorEvents(_second))
                if (e == "step") _steps++;
            int? state = app.AnimatorState(_second);
            if (Phase == 0 && _frames > 3)
            {
                app.SetAnimatorFloat(_second, "speed", 1f);
                Phase = 1;
            }
            else if (Phase == 1 && state == 1 && _steps >= 2)
            {
                Assert.True(app.AnimatorNormalizedTime(_second) >= 0f);
                app.SetAnimatorFloat(_second, "speed", 0f);
                Phase = 2;
            }
            else if (Phase == 2 && state == 0)
            {
                Phase = 3;
                app.StopAnimation(_root);
            }
            if (Phase == 3 || _elapsed > 5f) app.RequestStop();
        }

        public override void Shutdown(App app)
        {
            _controller?.Dispose();
            _model?.Dispose(); // Instances go with the model
        }
    }

    [Fact]
    public void ModelsAnimationPlayersAndAnimatorsWorkHeadless()
    {
        var models = new Models();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), models));
        Assert.Equal(3, models.Phase);
        Assert.True(models.TimeAdvanced);
    }

    private sealed class Rendering : Game
    {
        public bool Done;
        public override bool Init(App app)
        {
            // Lights are plain components and work without a GPU
            var lamp = app.CreateEntity();
            var point = PointLight.Default;
            Assert.True(point.Enabled && point.Range > 0);
            point.Color = (1f, 0.5f, 0.25f);
            point.CastShadow = true;
            app.SetPointLight(lamp, point);
            Assert.True(app.HasPointLight(lamp));
            Assert.Equal(point, app.GetPointLight(lamp));
            app.RemovePointLight(lamp);
            Assert.False(app.HasPointLight(lamp));
            Assert.Null(app.GetPointLight(lamp));

            var spot = SpotLight.Default;
            Assert.True(spot.InnerAngle <= spot.OuterAngle);
            spot.Intensity = 3f;
            app.SetSpotLight(lamp, spot);
            Assert.Equal(spot, app.GetSpotLight(lamp));
            app.RemoveSpotLight(lamp);
            Assert.False(app.HasSpotLight(lamp));

            // Settings round-trip through the C defaults; headless set calls are harmless
            Assert.False(PostSettings.Default.Bloom);
            var modern = PostSettings.Modern;
            Assert.True(modern.Bloom);
            Assert.Equal(Tonemap.Aces, modern.Tonemap);
            try { app.SetPost(modern); app.SetPost(null); } catch (MgeException) { }
            var shadows = ShadowSettings.Default;
            Assert.True(shadows.Enabled && shadows.CascadeCount is >= 1 and <= 4);
            try { app.SetShadows(shadows); } catch (MgeException) { }

            app.SetSkyEnabled(true);
            app.SetTimeOfDay(9f);
            Assert.Equal(9f, app.TimeOfDay, 3);
            app.SetDayLength(0f);
            app.SetSkyAutoLighting(false);
            app.SetLighting(Lighting.Default with { FogDensity = 0.25f });
            Assert.Equal(0.25f, app.GetLighting().FogDensity, 5);

            // No GPU: wrong sizes and missing files fail, progress starts full
            Assert.Null(Texture.FromRgba(app, 2, 2, new byte[3]));
            Assert.Null(Texture.Load(app, "does/not/exist.png"));
            Assert.False(App.AssetExists("does/not/exist.png"));
            Assert.Throws<MgeException>(() => App.MountAssetPack("does/not/exist.pak"));
            App.UnmountAssetPacks();
            app.ResetAssetProgress();
            app.FinishAssets();
            Assert.Equal(0u, app.AssetProgress.Requested);
            Assert.Equal(1f, app.AssetProgress.Fraction);
            Done = true;
            return true;
        }
    }

    [Fact]
    public void RenderingSetupLightsTexturesAndAssetsWorkHeadless()
    {
        var game = new Rendering();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(2), game));
        Assert.True(game.Done);
    }
}
