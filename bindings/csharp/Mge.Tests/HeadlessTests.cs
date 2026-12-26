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
    public void CrashReportsAreWritten()
    {
        string directory = Path.Combine(Path.GetTempPath(), $"mge-cs-crash-{Environment.ProcessId}");
        Assert.Null(CrashReports.Write("not installed"));
        CrashReports.Install(directory, "C# test");
        CrashReports.SetNote("level", "7");
        string path = CrashReports.Write("a save that can't be read")!;
        Assert.Equal(path, CrashReports.Newest(directory));
        string text = File.ReadAllText(path);
        CrashReports.Remove();
        Directory.Delete(directory, true);
        Assert.Contains("Crash report of C# test", text);
        Assert.Contains("a save that can't be read", text);
        Assert.Contains("level: 7", text);
        Assert.Null(CrashReports.Newest(directory));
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
            ReflectionProbe probe = ReflectionProbe.Default with { Size = (4, 3, 5) };
            app.SetReflectionProbe(lamp, probe);
            Assert.Equal(probe, app.GetReflectionProbe(lamp));
            app.RemoveReflectionProbe(lamp);
            Assert.False(app.HasReflectionProbe(lamp));
            app.RefreshProbes();
            app.SetScreenReflections(ScreenReflections.Default);
            app.SetScreenReflections(null);
            VolumetricFog fog = VolumetricFog.Default with { Noise = 0.5f };
            Assert.Equal((160u, 90u, 64u), fog.Cells);
            Assert.Equal(1f, fog.Color.Y);
            app.SetVolumetricFog(fog);
            app.SetVolumetricFog(null);
            using var lights2D = new Lighting2D();
            lights2D.SetAmbient(0, 0.1f, 0);
            lights2D.SetDepth(0);
            Light2D light2D = Light2D.Default with { Color = (1, 1, 1), Range = 100, Height = 0, Softness = 0 };
            Assert.True(light2D.CastsShadow);
            lights2D.AddLight(light2D, 40, 40);
            lights2D.AddOccluder([(60, 0), (60, 45)], closed: false);
            lights2D.AddTiles(new[,] { { true, false, true } }, (10, 10), (30, 70));
            lights2D.Build((0, 0), (200, 100));
            Assert.Equal(0.558f, lights2D.LightAt(44, 90).R, 0.01f);
            Assert.Equal(0f, lights2D.LightAt(34, 90).R);
            Assert.Equal(0f, lights2D.LightAt(90, 40).R);
            app.SetLighting2D(lights2D);
            app.SetLit(false);
            Assert.Equal((0.5f, 0.5f), Sprite.Default.Pivot);
            Water water = Water.Default;
            Assert.Contains(Enumerable.Range(0, 50), x => water.HeightAt(x, 0, 1) > 0.01f);
            Assert.True(water.NormalAt(0, 0, 1).Y > 0.9f);
            Assert.Equal(0, (water with { WaveHeight = 0 }).HeightAt(3, 0, 1));
            app.SetDecalMaterial("hole", DecalMaterial.Default);
            Decal hole = Decal.Default with { Material = "hole", Size = new(0.1f, 0.1f, 0.2f), Order = -3 };
            app.SetDecal(lamp, hole);
            Assert.Equal(hole, app.GetDecal(lamp));
            app.RemoveDecal(lamp);
            Assert.False(app.HasDecal(lamp));
            Assert.Equal("hole", app.GetDecal(app.PlaceDecal(hole, new(1, 2, 3), new(0, 1, 0)))?.Material);

            // Settings round-trip through the C defaults; headless set calls are harmless
            Assert.False(PostSettings.Default.Bloom);
            var modern = PostSettings.Modern;
            Assert.True(modern.Bloom);
            Assert.Equal(Tonemap.Aces, modern.Tonemap);
            try { app.SetPost(modern); app.SetPost(null); } catch (MgeException) { }
            app.SetPost(modern with { Antialiasing = Antialiasing.Taa, MotionBlur = 0.5f });
            app.ResetHistory();
            var shadows = ShadowSettings.Default;
            Assert.True(shadows.Enabled && shadows.CascadeCount is >= 1 and <= 4);
            try { app.SetShadows(shadows); } catch (MgeException) { }
            app.SetGpuDriven(true);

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

    private sealed class Menu : Game
    {
        public int Frame, PlayClicks, SoundChanges, Commands;
        public bool Sound, OutsideIgnored;
        public float Volume = 0.5f;
        public string Name = "Bob";

        public override void Update(App app, float dt)
        {
            if (Frame == 0) app.InjectGamepad(0, true, "Test Pad");
            // Frame 1: focus the first widget; 2: confirm it; 3: move to the toggle; 4: confirm it
            app.InjectGamepadButton(0, "DpadDown", Frame == 1 || Frame == 3);
            app.InjectGamepadButton(0, "South", Frame == 2 || Frame == 4);
        }

        public override void Render(App app)
        {
            OutsideIgnored = !app.UiButton("Outside");
            app.UiBegin(320, 240);
            app.UiSetScale(1);
            app.UiBeginPanelAnchored("menu", UiAnchor.Center, 200);
            app.UiLabel("Main menu");
            if (app.UiButton("Play")) PlayClicks++;
            if (app.UiToggle("Sound", ref Sound)) SoundChanges++;
            app.UiSlider("Volume", ref Volume, 0, 1, 0.1f);
            app.UiTextField("Name", ref Name, 16);
            app.UiBeginRow();
            app.UiProgressBar(0.5f, "50%");
            app.UiSpacer(4);
            app.UiProgressBar(0.25f);
            app.UiEndLayout();
            app.UiEndPanel();
            app.UiBeginPanel("hud", 0, 0);
            app.UiBeginColumn();
            app.UiLabel("HUD");
            app.UiEndLayout();
            app.UiEndPanel();
            _ = app.UiBackPressed() || app.UiWantsMouse || app.UiWantsTextInput;
            app.UiEnd();
            Commands = app.UiCommandCount;
            Frame++;
        }
    }

    [Fact]
    public void UiToolkitNavigatesWithAnInjectedGamepad()
    {
        var menu = new Menu();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(6), menu));
        Assert.Equal(6, menu.Frame);
        Assert.True(menu.Commands > 4);
        Assert.Equal(1, menu.PlayClicks);
        Assert.Equal(1, menu.SoundChanges);
        Assert.True(menu.Sound);
        Assert.True(menu.OutsideIgnored);
        Assert.Equal("Bob", menu.Name);
    }

    private sealed class Fx : Game
    {
        public ParticleEmitter? Sparks, Custom;
        public int Frame, Peak;
        public bool Stopped, Finished;
        private float _elapsed;

        public override bool Init(App app)
        {
            var eye = app.CreateEntity();
            var camera = Camera.Default with { FovY = 1f };
            app.SetCameraComponent(eye, camera);
            Assert.True(app.HasCameraComponent(eye));
            Assert.Equal(camera, app.GetCameraComponent(eye));
            app.RemoveCameraComponent(eye);
            Assert.Null(app.GetCameraComponent(eye));

            Sparks = ParticleEmitter.Create(app, ParticlePreset.Sparks)!;
            Sparks.SetPosition(1, 2, 3);
            var p = ParticleParams.Preset(ParticlePreset.Smoke) with
            {
                Capacity = 8, Rate = 1000, SizeEnd = 3, Gpu = true, Collide = true, // No GPU here: on the CPU
            };
            Assert.Equal((0.3f, 0.2f, 0.1f), (p.CollideBounce, p.CollideFriction, p.CollideThickness));
            Custom = ParticleEmitter.Create(app, p)!;
            Custom.Attach(eye);
            Custom.Attach(null);
            Custom.Play();
            return true;
        }

        public override void Update(App app, float dt)
        {
            Frame++;
            _elapsed += dt;
            if (Frame == 2) Sparks!.Burst(10);
            Peak = Math.Max(Peak, Sparks!.Alive);
            if (Frame >= 3 && !Stopped)
            {
                Sparks.Stop();
                Stopped = true;
            }
            if (Stopped && Sparks.Finished) Finished = true;
            if (Finished || _elapsed > 5) app.RequestStop();
        }
    }

    [Fact]
    public void ParticlesAndCameraComponentsWorkHeadless()
    {
        var fx = new Fx();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(0), fx));
        Assert.True(fx.Peak >= 40);
        Assert.True(fx.Finished);
        Assert.True(fx.Custom!.Alive <= 8);
        fx.Sparks!.Dispose();
        fx.Custom.Dispose();
    }

    private sealed class Basics : Game
    {
        public ulong Frame;
        public bool Released;

        public override bool Init(App app)
        {
            Assert.True(app.FixedDelta > 0);
            app.SetTimeScale(1);
            var e = app.CreateEntity();
            app.SetTransform(e, Transform.Identity);
            Assert.True(app.HasTransform(e));
            app.RemoveTransform(e);
            Assert.False(app.HasTransform(e));

            app.SetCharacterController(e, CharacterController.Default with { Mode = MoveMode.Fly, Speed = 7 });
            Assert.True(app.HasCharacterController(e));
            var cc = app.GetCharacterController(e)!.Value;
            Assert.Equal(MoveMode.Fly, cc.Mode);
            Assert.Equal(7f, cc.Speed);
            app.RemoveCharacterController(e);
            Assert.Null(app.GetCharacterController(e));

            app.SetRigidBody(e, RigidBody.Default with { Velocity = (1, 2, 3) });
            Assert.True(app.HasRigidBody(e));
            Assert.Equal((1f, 2f, 3f), app.GetRigidBody(e)!.Value.Velocity);
            app.RemoveRigidBody(e);
            Assert.False(app.HasRigidBody(e));

            Mesh.Upload(app, new float[] { 0, 0, 0, 1, 0, 0, 0, 1, 0 }, new uint[] { 0, 1, 2 })?.Dispose();
            using (var blip = Sound.Custom(app, new SfxParams { SustainTime = 0.1f, DecayTime = 0.1f, StartFrequency = 0.4f, SquareDuty = 0.5f, LpFilterCutoff = 1 }))
                if (blip != null) { Assert.True(blip.Rms > 0); Assert.True(blip.FrameCount > 0); }
            Assert.Null(Sound.LoadWav(app, "does/not/exist.wav"));
            app.BindAction("jump", "Space");
            return true;
        }

        public override void Update(App app, float dt)
        {
            Frame = app.FrameCount;
            app.InjectKey("Space", Frame == 1);
            if (app.ActionReleased("jump")) Released = true;
            _ = app.Alpha + app.Elapsed;
        }
    }

    [Fact]
    public void TimeInputComponentsAndSoundsWorkHeadless()
    {
        var game = new Basics();
        Assert.Equal(0, App.Run(Config.HeadlessFrames(6), game));
        Assert.True(game.Frame >= 5);
        Assert.True(game.Released);
    }
}
