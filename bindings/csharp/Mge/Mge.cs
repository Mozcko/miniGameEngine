// Safe C# API for miniGameEngine (#187) on the stable C API. Main thread only; one app at a time.
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>An error reported by the C API (its result code and mge_last_error text).</summary>
public sealed class MgeException(int code, string message) : Exception($"mge error {code}: {message}")
{
    public int Code { get; } = code;
}

public sealed class Config
{
    public string Title { get; set; } = "miniGameEngine";
    public int Width { get; set; } = 1280;
    public int Height { get; set; } = 720;
    public bool Headless { get; set; }
    public bool Vsync { get; set; } = true;
    public int TickRate { get; set; } = 60;
    public int MaxFrames { get; set; }

    public static Config HeadlessFrames(int frames) => new() { Headless = true, MaxFrames = frames };
}

/// <summary>The game: override what you need. Callbacks run on the thread that called <see cref="App.Run"/>.</summary>
public abstract class Game
{
    public virtual bool Init(App app) => true;
    public virtual void FixedUpdate(App app, float dt) { }
    public virtual void Update(App app, float dt) { }
    public virtual void Render(App app) { }
    public virtual void Shutdown(App app) { }
}

public readonly record struct Entity(ulong Value)
{
    public static readonly Entity Null = new(Native.NullEntity);
}

public struct Transform
{
    public (float X, float Y, float Z) Position;
    public (float X, float Y, float Z, float W) Rotation;
    public (float X, float Y, float Z) Scale;

    public static Transform Identity => new() { Rotation = (0, 0, 0, 1), Scale = (1, 1, 1) };
}

/// <summary>A runtime component type; T must be an unmanaged struct (plain data).</summary>
public readonly record struct ComponentId<T>(uint Id) where T : unmanaged;

public enum SfxPreset { Jump, Coin, Hurt, Explosion, PowerUp, Click }

/// <summary>Which device had the last real input (for button prompts).</summary>
public enum InputDevice
{
    KeyboardMouse = 0, Gamepad = 1,
    /// <summary>Show the controls on the screen.</summary>
    Touch = 2
}

/// <summary>Sun, hemisphere ambient and fog for the mesh renderer (mge_lighting).</summary>
public struct Lighting
{
    /// <summary>Direction the sunlight travels (normalized by the engine).</summary>
    public (float X, float Y, float Z) SunDirection;
    public (float R, float G, float B) SunColor;
    public float SunIntensity;
    public (float R, float G, float B) SkyAmbient;
    public (float R, float G, float B) GroundAmbient;
    public (float R, float G, float B) FogColor;
    /// <summary>0 = no fog.</summary>
    public float FogDensity;

    public static Lighting Default => new()
    {
        SunDirection = (-0.4f, -1f, -0.3f),
        SunColor = (1f, 0.95f, 0.85f),
        SunIntensity = 1f,
        SkyAmbient = (0.35f, 0.4f, 0.5f),
        GroundAmbient = (0.2f, 0.18f, 0.15f),
        FogColor = (0.6f, 0.7f, 0.8f),
    };
}

/// <summary>The running application (valid inside the game callbacks only).</summary>
/// <summary>Registers the native library resolver; Native's static constructor calls it before any P/Invoke, so
/// standalone handles (Localization, Dialogue) find the library as well as App.</summary>
internal static class NativeLoader
{
    internal static void Init()
    {
        // MGE_C_LIB_DIR=<dir with libmge_c> lets the example and the tests run without installing the library
        NativeLibrary.SetDllImportResolver(typeof(Native).Assembly, (name, assembly, path) =>
        {
            if (name != Native.Library) return 0;
            var dir = Environment.GetEnvironmentVariable("MGE_C_LIB_DIR");
            if (!string.IsNullOrEmpty(dir))
            {
                foreach (var file in new[] { "libmge_c.so", "libmge_c.dylib", "mge_c.dll" })
                {
                    var full = Path.Combine(dir, file);
                    if (File.Exists(full)) return NativeLibrary.Load(full);
                }
            }
            return NativeLibrary.TryLoad(name, assembly, path, out var handle) ? handle : 0;
        });
    }
}

public sealed unsafe class App
{
    private nint _raw;
    private App(nint raw) => _raw = raw;

    /// <summary>Runs f with an App valid only during the call (native callbacks outside the game loop).</summary>
    internal static void With(nint raw, Action<App> f)
    {
        var app = new App(raw);
        try
        {
            f(app);
        }
        finally
        {
            app._raw = 0;
        }
    }
    public nint Raw => _raw;

    // ---- Running ----

    private sealed class Runner(Game game)
    {
        public readonly Game Game = game;
        public Exception? Error;
    }

    private static void Guard(nint raw, nint user, Action<Game, App> body)
    {
        var runner = (Runner)GCHandle.FromIntPtr(user).Target!;
        if (runner.Error != null) return;
        var app = new App(raw);
        try
        {
            body(runner.Game, app);
        }
        catch (Exception e)
        {
            // Exceptions must not cross into C: stop the app and rethrow from Run
            runner.Error = e;
            Native.RequestStop(raw);
        }
        finally
        {
            app._raw = 0; // An App kept past its callback is inert
        }
    }

    [UnmanagedCallersOnly]
    private static byte OnInit(nint raw, nint user)
    {
        bool ok = false;
        Guard(raw, user, (g, a) => ok = g.Init(a));
        var runner = (Runner)GCHandle.FromIntPtr(user).Target!;
        return (byte)(ok && runner.Error == null ? 1 : 0);
    }
    [UnmanagedCallersOnly] private static void OnFixedUpdate(nint raw, float dt, nint user) => Guard(raw, user, (g, a) => g.FixedUpdate(a, dt));
    [UnmanagedCallersOnly] private static void OnUpdate(nint raw, float dt, nint user) => Guard(raw, user, (g, a) => g.Update(a, dt));
    [UnmanagedCallersOnly] private static void OnRender(nint raw, nint user) => Guard(raw, user, (g, a) => g.Render(a));
    [UnmanagedCallersOnly] private static void OnShutdown(nint raw, nint user) => Guard(raw, user, (g, a) => g.Shutdown(a));

    /// <summary>Runs the game until it stops; returns the C API's exit code. An exception thrown by a callback
    /// stops the app and is rethrown here after the engine shut down. The callbacks are static functions and
    /// the game is pinned by a GCHandle for the whole run, so nothing can be garbage-collected under the engine.</summary>
    public static int Run(Config config, Game game)
    {
        var runner = new Runner(game);
        var handle = GCHandle.Alloc(runner);
        var title = Marshal.StringToCoTaskMemUTF8(config.Title);
        try
        {
            var raw = new AppConfig
            {
                StructSize = (nuint)sizeof(AppConfig),
                Title = title,
                Width = config.Width,
                Height = config.Height,
                Headless = (byte)(config.Headless ? 1 : 0),
                Vsync = (byte)(config.Vsync ? 1 : 0),
                TickRate = config.TickRate,
                MaxFrames = config.MaxFrames,
                Modules = config.Headless ? Native.ModuleNone : Native.ModuleDefault,
            };
            var callbacks = new AppCallbacks
            {
                StructSize = (nuint)sizeof(AppCallbacks),
                OnInit = &OnInit,
                OnFixedUpdate = &OnFixedUpdate,
                OnUpdate = &OnUpdate,
                OnRender = &OnRender,
                OnShutdown = &OnShutdown,
                UserData = GCHandle.ToIntPtr(handle),
            };
            int code = Native.AppRun(&raw, &callbacks);
            var callbackError = AppCallbacksStore.Reset(); // Tween and event delegates die with the app
            if (runner.Error == null && callbackError != null)
                throw new InvalidOperationException("a tween or event callback threw", callbackError);
            if (runner.Error != null)
                throw new InvalidOperationException("a game callback threw (the app was stopped)", runner.Error);
            return code;
        }
        finally
        {
            Marshal.FreeCoTaskMem(title);
            handle.Free();
        }
    }

    private nint Live => _raw != 0 ? _raw : throw new ObjectDisposedException(nameof(App), "used outside a game callback");

    internal static MgeException LastError(int code) =>
        new(code, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");

    internal static void Check(int result)
    {
        if (result != 0) throw LastError(result);
    }

    public void RequestStop() => Native.RequestStop(Live);
    public float Delta => Native.TimeDelta(Live);
    /// <summary>The fixed step (1 / tick rate).</summary>
    public float FixedDelta => Native.TimeFixedDelta(Live);
    /// <summary>Interpolation factor between the last two fixed steps (for rendering).</summary>
    public float Alpha => Native.TimeAlpha(Live);
    /// <summary>Scaled seconds since the start.</summary>
    public double Elapsed => Native.TimeElapsed(Live);
    public ulong FrameCount => Native.TimeFrameCount(Live);
    /// <summary>0 pauses, 1 = normal speed.</summary>
    public void SetTimeScale(float scale) => Native.TimeSetScale(Live, scale);

    // ---- Input ----
    public void BindAction(string action, string key) => Check(Native.BindAction(Live, action, key));
    public void BindAxis(string axis, string negativeKey, string positiveKey) => Check(Native.BindAxis(Live, axis, negativeKey, positiveKey));
    public bool ActionPressed(string action) => Native.ActionPressed(Live, action);
    public bool ActionDown(string action) => Native.ActionDown(Live, action);
    public bool ActionReleased(string action) => Native.ActionReleased(Live, action);
    /// <summary>Test helper: presses or releases a key by name (needs the platform module; headless apps ignore it).</summary>
    public void InjectKey(string key, bool down) => Native.InjectKey(Live, key, down);
    public float Axis(string axis) => Native.Axis(Live, axis);
    /// <summary>Mouse movement since the last frame, in pixels (x right, y down).</summary>
    public (float X, float Y) MouseDelta
    {
        get
        {
            float x = 0, y = 0;
            Native.MouseDelta(Live, &x, &y);
            return (x, y);
        }
    }
    public void SetCursorLocked(bool locked) => Native.SetCursorLock(Live, locked);

    // ---- Gamepads (slots 0..3; names as in mge_c.h: "South", "DpadUp", "LeftX", "LeftTrigger"…) ----
    public int GamepadCount => Native.GamepadCount(Live);
    public bool GamepadConnected(int gamepad) => Native.GamepadConnected(Live, gamepad);
    /// <summary>Device name ("" when the slot is empty).</summary>
    public string GamepadName(int gamepad) => Marshal.PtrToStringUTF8(Native.GamepadName(Live, gamepad)) ?? "";
    /// <summary>The control of an action to put in a sentence, on the device that was used last: "E", "Space", "A", or
    /// "Cross" with a gamepad of PlayStation. UiActionGlyph is the picture of it.</summary>
    public string ActionLabel(string action) => Marshal.PtrToStringUTF8(Native.ActionLabel(Live, action)) ?? "";
    /// <summary>Between UiBegin and UiEnd: a picture of the control of an action, a key or a button as it is on the
    /// gamepad in use. height 0: that of the text around it.</summary>
    public void UiActionGlyph(string action, float height = 0f) => Native.UiActionGlyph(Live, action, height);
    /// <summary>The same around a point, without layout.</summary>
    public void UiDrawActionGlyph(string action, float x, float y, float height, float alpha = 1f) =>
        Native.UiDrawActionGlyph(Live, action, x, y, height, alpha);
    public bool GamepadButtonDown(int gamepad, string button) => Native.GamepadButtonDown(Live, gamepad, button);
    public bool GamepadButtonPressed(int gamepad, string button) => Native.GamepadButtonPressed(Live, gamepad, button);
    public bool GamepadButtonReleased(int gamepad, string button) => Native.GamepadButtonReleased(Live, gamepad, button);
    /// <summary>Axis value with deadzone: sticks -1..1 (y down), triggers 0..1.</summary>
    public float GamepadAxis(int gamepad, string axis) => Native.GamepadAxis(Live, gamepad, axis);
    /// <summary>Left or right stick with a radial deadzone.</summary>
    public (float X, float Y) GamepadStick(int gamepad, bool left)
    {
        float x = 0, y = 0;
        Native.GamepadStick(Live, gamepad, left, &x, &y);
        return (x, y);
    }
    /// <summary>Rumble with intensities in [0, 1]; false without a platform or when the slot is empty.</summary>
    public bool GamepadRumble(int gamepad, float low, float high, uint durationMs) => Native.GamepadRumble(Live, gamepad, low, high, durationMs);
    public InputDevice LastInputDevice => (InputDevice)Native.LastDevice(Live);
    public int LastGamepad => Native.LastGamepad(Live);
    /// <summary>Adds a gamepad button to an action (alongside its key).</summary>
    public void BindActionGamepad(string action, int gamepad, string button) => Check(Native.BindActionGamepad(Live, action, gamepad, button));
    /// <summary>Adds a gamepad axis (× scale) to an axis binding.</summary>
    public void BindAxisGamepad(string axis, int gamepad, string gamepadAxis, float scale = 1f) => Check(Native.BindAxisGamepad(Live, axis, gamepad, gamepadAxis, scale));
    /// <summary>Test helper: plugs or unplugs a virtual gamepad (headless tests, replays).</summary>
    public void InjectGamepad(int gamepad, bool connected, string? name = null) => Native.InjectGamepad(Live, gamepad, connected, name);
    /// <summary>Test helper: sets a virtual gamepad button.</summary>
    public void InjectGamepadButton(int gamepad, string button, bool down) => Native.InjectGamepadButton(Live, gamepad, button, down);
    /// <summary>Test helper: sets a virtual gamepad axis (raw value, before the deadzone).</summary>
    public void InjectGamepadAxis(int gamepad, string axis, float value) => Native.InjectGamepadAxis(Live, gamepad, axis, value);

    // ---- Entities and components ----
    public Entity CreateEntity() => new(Native.EntityCreate(Live));
    public void DestroyEntity(Entity e) => Native.EntityDestroy(Live, e.Value);
    public bool IsValid(Entity e) => Native.EntityIsValid(Live, e.Value);

    public void SetTransform(Entity e, Transform t)
    {
        NativeTransform n;
        n.Position[0] = t.Position.X; n.Position[1] = t.Position.Y; n.Position[2] = t.Position.Z;
        n.Rotation[0] = t.Rotation.X; n.Rotation[1] = t.Rotation.Y; n.Rotation[2] = t.Rotation.Z; n.Rotation[3] = t.Rotation.W;
        n.Scale[0] = t.Scale.X; n.Scale[1] = t.Scale.Y; n.Scale[2] = t.Scale.Z;
        Check(Native.TransformSet(Live, e.Value, &n));
    }

    public Transform? GetTransform(Entity e)
    {
        NativeTransform n;
        return Native.TransformGet(Live, e.Value, &n) == 0 ? From(n) : null;
    }

    internal static Transform From(in NativeTransform n) => new()
    {
        Position = (n.Position[0], n.Position[1], n.Position[2]),
        Rotation = (n.Rotation[0], n.Rotation[1], n.Rotation[2], n.Rotation[3]),
        Scale = (n.Scale[0], n.Scale[1], n.Scale[2]),
    };

    public ComponentId<T> RegisterComponent<T>(string name) where T : unmanaged
    {
        uint id = Native.ComponentRegister(Live, name, (nuint)sizeof(T), (nuint)AlignOf<T>());
        if (id == Native.InvalidComponentId) throw LastError(-1);
        return new ComponentId<T>(id);
    }

    public void AddComponent<T>(Entity e, ComponentId<T> id, T value) where T : unmanaged
    {
        var p = Native.ComponentAdd(Live, e.Value, id.Id);
        if (p == null) throw LastError(-1);
        *(T*)p = value;
    }

    public T? GetComponent<T>(Entity e, ComponentId<T> id) where T : unmanaged
    {
        var p = Native.ComponentGet(Live, e.Value, id.Id);
        return p == null ? null : *(T*)p;
    }

    /// <summary>Calls f for every entity with the component (entities added meanwhile are not visited).</summary>
    public void Each<T>(ComponentId<T> id, EachAction<T> f) where T : unmanaged =>
        EachRaw([id.Id], (e, c) => f(e, ref *(T*)c[0]));

    /// <summary>Calls f for every entity with both components (which must differ).</summary>
    public void Each<TA, TB>(ComponentId<TA> a, ComponentId<TB> b, EachAction<TA, TB> f) where TA : unmanaged where TB : unmanaged
    {
        if (a.Id == b.Id) throw new ArgumentException("Each needs two different components");
        EachRaw([a.Id, b.Id], (e, c) => f(e, ref *(TA*)c[0], ref *(TB*)c[1]));
    }

    /// <summary>Keeps the entities with both components together in memory, for a faster Each over them (in either order).
    /// Call it once, at the start. A component can be in one group only.</summary>
    public void Group<TA, TB>(ComponentId<TA> a, ComponentId<TB> b) where TA : unmanaged where TB : unmanaged
    {
        var ids = stackalloc uint[] { a.Id, b.Id };
        Check(Native.ComponentGroup(Live, ids, 2));
    }

    private delegate void RawVisit(Entity e, void** components);

    private void EachRaw(uint[] ids, RawVisit visit)
    {
        Exception? error = null;
        var state = GCHandle.Alloc(new EachState(visit));
        try
        {
            fixed (uint* p = ids) Native.ComponentEach(Live, p, (nuint)ids.Length, &OnEach, GCHandle.ToIntPtr(state));
            error = ((EachState)state.Target!).Error;
        }
        finally
        {
            state.Free();
        }
        if (error != null) throw new InvalidOperationException("an Each callback threw", error);
    }

    private sealed class EachState(RawVisit visit)
    {
        public readonly RawVisit Visit = visit;
        public Exception? Error;
    }

    [UnmanagedCallersOnly]
    private static void OnEach(ulong entity, void** components, nint user)
    {
        var state = (EachState)GCHandle.FromIntPtr(user).Target!;
        if (state.Error != null) return; // Skip the rest after a failure
        try
        {
            state.Visit(new Entity(entity), components);
        }
        catch (Exception e)
        {
            state.Error = e;
        }
    }

    /// <summary>Describes a field of a runtime component so scenes and saves include it; the offset comes from
    /// Marshal.OffsetOf, so pass the C# field name.</summary>
    public void AddComponentField<T>(ComponentId<T> id, string field, FieldType type, string? name = null) where T : unmanaged
    {
        nuint offset = (nuint)(nint)Marshal.OffsetOf<T>(field);
        if (!Native.ComponentAddField(Live, id.Id, name ?? field, (int)type, offset)) throw LastError(-2);
    }

    /// <summary>Runs system(app, dt) in a phase every frame (Fixed: every fixed step) until the app ends.</summary>
    public void AddSystem(SystemPhase phase, string name, Action<App, float> system)
    {
        int key = AppCallbacksStore.Add(system);
        int result = Native.SystemAdd(Live, (int)phase, name, &OnSystem, key);
        if (result != 0)
        {
            AppCallbacksStore.Remove(key);
            throw LastError(result);
        }
    }

    [UnmanagedCallersOnly]
    private static void OnSystem(nint raw, float dt, nint user)
    {
        if (AppCallbacksStore.Get((int)user) is Action<App, float> f) With(raw, a => AppCallbacksStore.Guard(() => f(a, dt)));
    }

    /// <summary>Changes the component in place (false if the entity doesn't have it).</summary>
    public bool UpdateComponent<T>(Entity e, ComponentId<T> id, RefAction<T> change) where T : unmanaged
    {
        var p = Native.ComponentGet(Live, e.Value, id.Id);
        if (p == null) return false;
        change(ref *(T*)p);
        return true;
    }

    public bool HasComponent<T>(Entity e, ComponentId<T> id) where T : unmanaged => Native.ComponentHas(Live, e.Value, id.Id);
    public void RemoveComponent<T>(Entity e, ComponentId<T> id) where T : unmanaged => Native.ComponentRemove(Live, e.Value, id.Id);

    public delegate void RefAction<T>(ref T value);
    public delegate void EachAction<T>(Entity entity, ref T value);
    public delegate void EachAction<TA, TB>(Entity entity, ref TA a, ref TB b);

    // ---- Scenes ----
    public void SaveScene(string path) => Check(Native.SceneSave(Live, path));
    public int LoadScene(string path)
    {
        int n = Native.SceneLoad(Live, path);
        return n >= 0 ? n : throw LastError(-1);
    }

    // ---- Rendering (in Game.Render) ----
    public void SetCamera(ReadOnlySpan<float> view, ReadOnlySpan<float> proj)
    {
        if (view.Length != 16 || proj.Length != 16) throw new ArgumentException("4×4 matrices expected");
        fixed (float* v = view)
        fixed (float* p = proj)
            Native.SetCamera(Live, v, p);
    }

    public void DrawMesh(Mesh mesh, ReadOnlySpan<float> model, (float R, float G, float B, float A) color)
    {
        if (model.Length != 16) throw new ArgumentException("4×4 matrix expected");
        float* c = stackalloc float[4] { color.R, color.G, color.B, color.A };
        fixed (float* m = model)
            Native.DrawMesh(Live, mesh.Handle, m, c);
    }

    public void Text(float x, float y, string text, float scale, (float R, float G, float B, float A) color)
    {
        float* c = stackalloc float[4] { color.R, color.G, color.B, color.A };
        Native.UiText(Live, x, y, text, scale, c);
    }

    public void Rect(float x, float y, float w, float h, (float R, float G, float B, float A) color)
    {
        float* c = stackalloc float[4] { color.R, color.G, color.B, color.A };
        Native.UiRect(Live, x, y, w, h, c);
    }

    public void RectOutline(float x, float y, float w, float h, (float R, float G, float B, float A) color, float thickness = 1f)
    {
        float* c = stackalloc float[4] { color.R, color.G, color.B, color.A };
        Native.UiRectOutline(Live, x, y, w, h, c, thickness);
    }

    public void Line(float x0, float y0, float x1, float y1, (float R, float G, float B, float A) color, float thickness = 1f)
    {
        float* c = stackalloc float[4] { color.R, color.G, color.B, color.A };
        Native.UiLine(Live, x0, y0, x1, y1, c, thickness);
    }

    public void SetLighting(Lighting l)
    {
        NativeLighting n;
        n.SunDir[0] = l.SunDirection.X; n.SunDir[1] = l.SunDirection.Y; n.SunDir[2] = l.SunDirection.Z;
        n.SunColor[0] = l.SunColor.R; n.SunColor[1] = l.SunColor.G; n.SunColor[2] = l.SunColor.B;
        n.SunIntensity = l.SunIntensity;
        n.SkyAmbient[0] = l.SkyAmbient.R; n.SkyAmbient[1] = l.SkyAmbient.G; n.SkyAmbient[2] = l.SkyAmbient.B;
        n.GroundAmbient[0] = l.GroundAmbient.R; n.GroundAmbient[1] = l.GroundAmbient.G; n.GroundAmbient[2] = l.GroundAmbient.B;
        n.FogColor[0] = l.FogColor.R; n.FogColor[1] = l.FogColor.G; n.FogColor[2] = l.FogColor.B;
        n.FogDensity = l.FogDensity;
        Native.SetLighting(Live, &n);
    }

    /// <summary>Sky time of day in hours (0..24).</summary>
    public void SetTimeOfDay(float hour) => Native.SkySetTimeOfDay(Live, hour);
    public void AdvanceSky(float hours) => Native.SkyAdvanceTime(Live, hours);

    // ---- Rendering setup (#381) ----
    /// <summary>Like DrawMesh, sampling a texture (null = white) with the mesh's UVs.</summary>
    public void DrawTextured(Mesh mesh, ReadOnlySpan<float> model, Texture? texture)
    {
        if (model.Length != 16) throw new ArgumentException("4×4 matrix expected");
        fixed (float* m = model)
            Native.DrawTextured(Live, mesh.Handle, m, texture?.Handle ?? 0);
    }

    /// <summary>A textured 2D quad in the UI layer (logical pixels, y down).</summary>
    public void Image(Texture texture, float x, float y, float w, float h, (float R, float G, float B, float A) color)
    {
        float* c = stackalloc float[4] { color.R, color.G, color.B, color.A };
        Native.UiImage(Live, texture.Handle, x, y, w, h, c);
    }

    /// <summary>In Render, like Image.</summary>
    public void Sprite(Texture texture, Sprite sprite)
    {
        NativeSprite n = sprite.ToNative();
        Check(Native.UiSprite(Live, texture.Handle, &n));
        GC.KeepAlive(sprite.NormalMap);
    }
    /// <summary>In Render, in the same batches as Sprite. texture: the one of Rig.Texture.</summary>
    public void Rig(Texture texture, RigPlayer player, RigPlace place)
    {
        NativeRigPlace n = place.ToNative();
        Check(Native.UiRig(Live, texture.Handle, player.Raw, &n));
        GC.KeepAlive(place.NormalMap);
        GC.KeepAlive(player);
    }
    /// <summary>In Render, for what is drawn in 2D in this frame. camera: the one it is drawn through; null: the world is
    /// the logical pixels of the window.</summary>
    public void SetLighting2D(Lighting2D lighting, Camera2D? camera = null) =>
        Check(Native.UiSetLighting2D(Live, lighting.Raw, camera?.Raw ?? 0));
    /// <summary>false: what is drawn in 2D from here on isn't lit, like a HUD. Each frame begins with true.</summary>
    public void SetLit(bool lit) => Native.UiSetLit(Live, lit);

    /// <summary>Turns post-processing on with these settings, or every effect off with null.</summary>
    public void SetPost(PostSettings? settings)
    {
        if (settings is { } s)
        {
            NativePostSettings n = s.ToNative();
            Check(Native.SetPost(Live, &n));
        }
        else Check(Native.SetPost(Live, null));
    }

    /// <summary>For a cut to another camera or place, before the next frame is drawn: TAA forgets the frames before
    /// it and the jump isn't blurred as motion. A camera that turns more than 30 degrees at once does it by itself.</summary>
    public void ResetHistory() => Check(Native.ResetHistory(Live));

    /// <summary>In Game.Render, like DrawMesh, but after everything opaque. The mesh is flat, with vertices every metre or
    /// so if the waves should be seen (Mesh.Grid). Time: in seconds, such as Elapsed. What is under it is bent and dimmed
    /// only with SetPost, also with every effect off.</summary>
    public void DrawWater(Mesh mesh, ReadOnlySpan<float> model, Water water, double time)
    {
        if (model.Length != 16) throw new ArgumentException("4×4 matrix expected");
        NativeWater n = water.ToNative();
        fixed (float* m = model)
            Check(Native.DrawWater(Live, mesh.Handle, m, &n, time));
    }
    public void SetReflectionProbe(Entity e, ReflectionProbe probe)
    {
        NativeReflectionProbe n = probe.ToNative();
        Check(Native.ReflectionProbeSet(Live, e.Value, &n));
    }
    public ReflectionProbe? GetReflectionProbe(Entity e)
    {
        NativeReflectionProbe n;
        return Native.ReflectionProbeGet(Live, e.Value, &n) == 0 ? ReflectionProbe.FromNative(n) : null;
    }
    public bool HasReflectionProbe(Entity e) => Native.ReflectionProbeHas(Live, e.Value);
    public void RemoveReflectionProbe(Entity e) => Native.ReflectionProbeRemove(Live, e.Value);
    /// <summary>Takes the pictures of all probes again, after the light or the scene changed.</summary>
    public void RefreshProbes() => Native.RefreshProbes(Live);
    /// <summary>Reflections of what the camera sees, on smooth glTF models and terrain with pbr. null: off, as at
    /// first. They need SetPost, also with every effect off.</summary>
    public void SetScreenReflections(ScreenReflections? settings)
    {
        NativeScreenReflections n = settings?.ToNative() ?? default;
        Check(Native.SetScreenReflections(Live, settings is null ? null : &n));
    }
    /// <summary>Fog with shafts of light. null: off, as it is at first.</summary>
    public void SetVolumetricFog(VolumetricFog? settings)
    {
        NativeVolumetricFog n = settings?.ToNative() ?? default;
        Check(Native.SetVolumetricFog(Live, settings is null ? null : &n));
    }

    /// <summary>Sun shadows for the recorded 3D draws.</summary>
    public void SetShadows(ShadowSettings settings)
    {
        NativeShadowSettings n = settings.ToNative();
        Check(Native.SetShadows(Live, &n));
    }

    /// <summary>Lets the GPU decide which meshes and models each camera sees, without those behind others, and draw them
    /// with few commands (off by default). Same image, for thousands of draws per frame, best with the same draws in the
    /// same order each frame.</summary>
    public void SetGpuDriven(bool enabled) => Check(Native.SetGpuDriven(Live, enabled));

    /// <summary>In Game.Render, for this frame. Views with a target are drawn first, in their order.</summary>
    public void AddView(View view)
    {
        fixed (NativeView* r = &view.Raw) Check(Native.AddView(Live, r));
    }
    /// <summary>Bits of the 3D draws after it in this frame, for View.Layers (1 without it, like models and particles,
    /// which are always in 1).</summary>
    public void SetDrawLayers(uint layers) => Native.SetDrawLayers(Live, layers);

    /// <summary>The lighting used this frame (the set one, or the day/night one with auto lighting).</summary>
    public Lighting GetLighting()
    {
        NativeLighting n;
        Native.GetLighting(Live, &n);
        return new Lighting
        {
            SunDirection = (n.SunDir[0], n.SunDir[1], n.SunDir[2]),
            SunColor = (n.SunColor[0], n.SunColor[1], n.SunColor[2]),
            SunIntensity = n.SunIntensity,
            SkyAmbient = (n.SkyAmbient[0], n.SkyAmbient[1], n.SkyAmbient[2]),
            GroundAmbient = (n.GroundAmbient[0], n.GroundAmbient[1], n.GroundAmbient[2]),
            FogColor = (n.FogColor[0], n.FogColor[1], n.FogColor[2]),
            FogDensity = n.FogDensity,
        };
    }

    public void SetSkyEnabled(bool enabled) => Native.SkySetEnabled(Live, enabled);
    public float TimeOfDay => Native.SkyGetTimeOfDay(Live);
    /// <summary>Seconds per 24 hours; &gt; 0 advances the sky every frame.</summary>
    public void SetDayLength(float seconds) => Native.SkySetDayLength(Live, seconds);
    /// <summary>With auto lighting the sun, ambient and fog follow the time of day.</summary>
    public void SetSkyAutoLighting(bool enabled) => Native.SkySetAutoLighting(Live, enabled);

    /// <summary>Adds a material for the decals that name it, or changes it. The textures are copied.</summary>
    public void SetDecalMaterial(string name, DecalMaterial material)
    {
        NativeDecalMaterial n = material.ToNative();
        Check(Native.DecalMaterialSet(Live, name, &n));
        GC.KeepAlive(material);
    }
    public void SetDecal(Entity e, Decal decal)
    {
        fixed (byte* material = System.Text.Encoding.UTF8.GetBytes(decal.Material + "\0"))
        {
            NativeDecal n = decal.ToNative((nint)material);
            Check(Native.DecalSet(Live, e.Value, &n));
        }
    }
    public Decal? GetDecal(Entity e)
    {
        NativeDecal n;
        return Native.DecalGet(Live, e.Value, &n) == 0 ? Decal.FromNative(n) : null;
    }
    public bool HasDecal(Entity e) => Native.DecalHas(Live, e.Value);
    public void RemoveDecal(Entity e) => Native.DecalRemove(Live, e.Value);
    /// <summary>A new entity with the decal on a surface, such as where a ray hit: upright on a wall, and turned
    /// counter-clockwise by angle degrees.</summary>
    public Entity PlaceDecal(Decal decal, (float X, float Y, float Z) point, (float X, float Y, float Z) normal,
        float angle = 0)
    {
        float* p = stackalloc float[3] { point.X, point.Y, point.Z };
        float* up = stackalloc float[3] { normal.X, normal.Y, normal.Z };
        fixed (byte* material = System.Text.Encoding.UTF8.GetBytes(decal.Material + "\0"))
        {
            NativeDecal n = decal.ToNative((nint)material);
            return new Entity(Native.DecalPlace(Live, &n, p, up, angle));
        }
    }

    public void SetPointLight(Entity e, PointLight light)
    {
        NativePointLight n = light.ToNative();
        Check(Native.PointLightSet(Live, e.Value, &n));
    }
    public PointLight? GetPointLight(Entity e)
    {
        NativePointLight n;
        return Native.PointLightGet(Live, e.Value, &n) == 0 ? PointLight.FromNative(n) : null;
    }
    public bool HasPointLight(Entity e) => Native.PointLightHas(Live, e.Value);
    public void RemovePointLight(Entity e) => Native.PointLightRemove(Live, e.Value);

    public void SetSpotLight(Entity e, SpotLight light)
    {
        NativeSpotLight n = light.ToNative();
        Check(Native.SpotLightSet(Live, e.Value, &n));
    }
    public SpotLight? GetSpotLight(Entity e)
    {
        NativeSpotLight n;
        return Native.SpotLightGet(Live, e.Value, &n) == 0 ? SpotLight.FromNative(n) : null;
    }
    public bool HasSpotLight(Entity e) => Native.SpotLightHas(Live, e.Value);
    public void RemoveSpotLight(Entity e) => Native.SpotLightRemove(Live, e.Value);

    /// <summary>Asynchronous loads since the last ResetAssetProgress.</summary>
    public AssetProgress AssetProgress
    {
        get
        {
            NativeAssetProgress p = Native.AssetsProgress(Live);
            return new AssetProgress(p.Requested, p.Completed, p.Failed, p.Fraction);
        }
    }
    public void ResetAssetProgress() => Native.AssetsResetProgress(Live);
    /// <summary>Blocks until every pending load is uploaded.</summary>
    public void FinishAssets() => Native.AssetsFinishAll(Live);

    /// <summary>Mounts an asset pack (mge pack); every loader reads mounted packs first. The last mounted wins.</summary>
    public static void MountAssetPack(string path) => Check(Native.AssetPackMount(path));
    public static void UnmountAssetPacks() => Native.AssetPacksUnmountAll();
    /// <summary>In a mounted pack or under the asset root.</summary>
    public static bool AssetExists(string path) => Native.AssetExists(path);

    // ---- Immediate-mode UI toolkit (#378) ----
    /// <summary>Starts the UI for this frame (in Render); sizes &lt;= 0 use the window's logical size.</summary>
    public void UiBegin(float width = 0, float height = 0) => Native.UiBegin(Live, width, height);
    /// <summary>Ends and draws the UI.</summary>
    public void UiEnd() => Native.UiEnd(Live);
    public void UiSetScale(float scale) => Native.UiSetScale(Live, scale);
    /// <summary>A panel with a background; children stack vertically. 0 width/height fits the content.</summary>
    public void UiBeginPanel(string id, float x, float y, float width = 0, float height = 0) =>
        Native.UiBeginPanel(Live, id, x, y, width, height);
    public void UiBeginPanelAnchored(string id, UiAnchor anchor, float width = 0, float height = 0) =>
        Native.UiBeginPanelAnchored(Live, id, (int)anchor, width, height);
    public void UiEndPanel() => Native.UiEndPanel(Live);
    public void UiBeginRow() => Native.UiBeginRow(Live);
    public void UiBeginColumn() => Native.UiBeginColumn(Live);
    public void UiEndLayout() => Native.UiEndLayout(Live);
    public void UiSpacer(float pixels) => Native.UiSpacer(Live, pixels);
    public void UiLabel(string text) => Native.UiLabel(Live, text);
    /// <summary>True on the frame it is clicked or confirmed. "Play##menu" shows "Play" with its own id.</summary>
    public bool UiButton(string label) => Native.UiButton(Live, label);
    /// <summary>True when it changed value.</summary>
    public bool UiToggle(string label, ref bool value)
    {
        byte b = (byte)(value ? 1 : 0);
        bool changed = Native.UiToggle(Live, label, &b);
        value = b != 0;
        return changed;
    }
    /// <summary>True when it changed value.</summary>
    public bool UiSlider(string label, ref float value, float min, float max, float step = 0)
    {
        float v = value;
        bool changed = Native.UiSlider(Live, label, &v, min, max, step);
        value = v;
        return changed;
    }
    /// <summary>Single-line input of at most maxBytes UTF-8 bytes; true when it changed text.</summary>
    public bool UiTextField(string label, ref string text, int maxBytes = 255)
    {
        if (maxBytes <= 0) throw new ArgumentOutOfRangeException(nameof(maxBytes));
        var buffer = new byte[maxBytes + 1];
        var bytes = System.Text.Encoding.UTF8.GetBytes(text);
        int n = Math.Min(bytes.Length, maxBytes);
        while (n > 0 && n < bytes.Length && (bytes[n] & 0xC0) == 0x80) --n; // Keep whole characters
        Array.Copy(bytes, buffer, n);
        bool changed;
        fixed (byte* p = buffer) changed = Native.UiTextField(Live, label, p, (nuint)buffer.Length);
        if (changed)
        {
            int end = Array.IndexOf(buffer, (byte)0);
            text = System.Text.Encoding.UTF8.GetString(buffer, 0, end < 0 ? buffer.Length : end);
        }
        return changed;
    }
    public void UiProgressBar(float fraction, string? overlay = null) => Native.UiProgressBar(Live, fraction, overlay);
    /// <summary>Escape / gamepad East this frame.</summary>
    public bool UiBackPressed() => Native.UiBackPressed(Live);
    /// <summary>The mouse is over a panel (ignore the click in the game).</summary>
    public bool UiWantsMouse => Native.UiWantsMouse(Live);
    /// <summary>A text field has the focus.</summary>
    public bool UiWantsTextInput => Native.UiWantsTextInput(Live);
    /// <summary>Draw commands of the last UI frame (for tests).</summary>
    public int UiCommandCount => (int)Native.UiCommandCount(Live);

    // ---- Camera component (#383) ----
    public void SetCameraComponent(Entity e, Camera camera)
    {
        var n = new NativeCamera
        {
            FovY = camera.FovY, NearPlane = camera.NearPlane, FarPlane = camera.FarPlane,
            IsOrthographic = (byte)(camera.Orthographic ? 1 : 0), OrthoSize = camera.OrthoSize,
        };
        Check(Native.CameraSet(Live, e.Value, &n));
    }
    public Camera? GetCameraComponent(Entity e)
    {
        NativeCamera n;
        if (Native.CameraGet(Live, e.Value, &n) != 0) return null;
        return new Camera { FovY = n.FovY, NearPlane = n.NearPlane, FarPlane = n.FarPlane, Orthographic = n.IsOrthographic != 0, OrthoSize = n.OrthoSize };
    }
    public bool HasCameraComponent(Entity e) => Native.CameraHas(Live, e.Value);
    public void RemoveCameraComponent(Entity e) => Native.CameraRemove(Live, e.Value);

    // ---- More components (#383) ----
    public bool HasTransform(Entity e) => Native.TransformHas(Live, e.Value);
    public void RemoveTransform(Entity e) => Native.TransformRemove(Live, e.Value);

    public void SetCharacterController(Entity e, CharacterController c)
    {
        var n = new NativeCharacterController
        {
            Mode = (int)c.Mode, Speed = c.Speed, JumpSpeed = c.JumpSpeed, Gravity = c.Gravity, IsGrounded = (byte)(c.Grounded ? 1 : 0),
        };
        Check(Native.CharacterSet(Live, e.Value, &n));
    }
    public CharacterController? GetCharacterController(Entity e)
    {
        NativeCharacterController n;
        if (Native.CharacterGet(Live, e.Value, &n) != 0) return null;
        return new CharacterController { Mode = (MoveMode)n.Mode, Speed = n.Speed, JumpSpeed = n.JumpSpeed, Gravity = n.Gravity, Grounded = n.IsGrounded != 0 };
    }
    public bool HasCharacterController(Entity e) => Native.CharacterHas(Live, e.Value);
    public void RemoveCharacterController(Entity e) => Native.CharacterRemove(Live, e.Value);

    public void SetRigidBody(Entity e, RigidBody b)
    {
        NativeRigidBody n = default;
        n.Velocity[0] = b.Velocity.X; n.Velocity[1] = b.Velocity.Y; n.Velocity[2] = b.Velocity.Z;
        n.Mass = b.Mass; n.Restitution = b.Restitution; n.GravityScale = b.GravityScale;
        n.UseGravity = (byte)(b.UseGravity ? 1 : 0); n.IsKinematic = (byte)(b.Kinematic ? 1 : 0);
        Check(Native.RigidBodySet(Live, e.Value, &n));
    }
    public RigidBody? GetRigidBody(Entity e)
    {
        NativeRigidBody n;
        if (Native.RigidBodyGet(Live, e.Value, &n) != 0) return null;
        return new RigidBody
        {
            Velocity = (n.Velocity[0], n.Velocity[1], n.Velocity[2]), Mass = n.Mass, Restitution = n.Restitution,
            GravityScale = n.GravityScale, UseGravity = n.UseGravity != 0, Kinematic = n.IsKinematic != 0,
        };
    }
    public bool HasRigidBody(Entity e) => Native.RigidBodyHas(Live, e.Value);
    public void RemoveRigidBody(Entity e) => Native.RigidBodyRemove(Live, e.Value);

    // ---- Tweens and events (#379) ----
    /// <summary>Starts a tween on the app clock: onUpdate gets the eased value every frame, onComplete runs once at the
    /// end (never for endless tweens). Null when it can't start.</summary>
    public TweenId? Tween(Tween tween, Action<float> onUpdate, Action? onComplete = null)
    {
        int key = AppCallbacksStore.Add(new TweenCallbacks(onUpdate, onComplete));
        var desc = new NativeTweenDesc
        {
            StructSize = (nuint)sizeof(NativeTweenDesc), From = tween.From, To = tween.To, Duration = tween.Duration,
            Delay = tween.Delay, Ease = (int)tween.Ease, Plays = tween.Plays, Yoyo = (byte)(tween.Yoyo ? 1 : 0),
            Unscaled = (byte)(tween.Unscaled ? 1 : 0), OnUpdate = &AppCallbacksStore.TweenUpdate,
            OnComplete = &AppCallbacksStore.TweenComplete, UserData = key,
        };
        uint id = Native.TweenPlay(Live, &desc);
        if (id == 0)
        {
            AppCallbacksStore.Remove(key);
            return null;
        }
        AppCallbacksStore.TrackTween(id, key);
        return new TweenId(id);
    }
    /// <summary>Stops a tween without completing it; false when it already ended.</summary>
    public bool CancelTween(TweenId tween)
    {
        bool cancelled = Native.TweenCancel(Live, tween.Value);
        AppCallbacksStore.UntrackTween(tween.Value);
        return cancelled;
    }
    public bool TweenActive(TweenId tween) => Native.TweenIsActive(Live, tween.Value);
    public int TweenCount => (int)Native.TweenCount(Live);

    /// <summary>Calls handler(type, payload) for events of eventType until Unsubscribe or the app ends.</summary>
    public Subscription? Subscribe(uint eventType, EventListener handler)
    {
        int key = AppCallbacksStore.Add(new EventCallback(handler));
        ulong sub = Native.EventSubscribe(Live, eventType, &AppCallbacksStore.Event, key);
        if (sub == 0)
        {
            AppCallbacksStore.Remove(key);
            return null;
        }
        AppCallbacksStore.TrackSubscription(sub, key);
        return new Subscription(sub);
    }
    public bool Unsubscribe(Subscription subscription)
    {
        bool removed = Native.EventUnsubscribe(Live, subscription.Value);
        AppCallbacksStore.UntrackSubscription(subscription.Value);
        return removed;
    }
    /// <summary>Queues an event (payload copied); delivered after Update.</summary>
    public void Emit(uint eventType, ReadOnlySpan<byte> payload = default)
    {
        fixed (byte* p = payload) Native.EventEmit(Live, eventType, p, (nuint)payload.Length);
    }
    /// <summary>Delivers an event at once.</summary>
    public void Publish(uint eventType, ReadOnlySpan<byte> payload = default)
    {
        fixed (byte* p = payload) Native.EventPublish(Live, eventType, p, (nuint)payload.Length);
    }

    // ---- glTF models and animation (#377) ----
    /// <summary>The entity of a named node in the model instance rooted at <paramref name="root"/>, or null.</summary>
    public Entity? FindNode(Entity root, string name)
    {
        ulong e = Native.ModelFindNode(Live, root.Value, name);
        return e == Native.NullEntity ? null : new Entity(e);
    }
    /// <summary>Plays a clip on every skinned or morphed node of an instance (its root) or on one node.</summary>
    public void PlayAnimation(Entity entity, int clip, bool loop = true, float speed = 1f) =>
        Check(Native.AnimationPlay(Live, entity.Value, clip, loop, speed));
    /// <summary>Stops the clip and keeps the current pose.</summary>
    public void StopAnimation(Entity entity) => Native.AnimationStop(Live, entity.Value);
    public float AnimationTime(Entity entity) => Native.AnimationTime(Live, entity.Value);
    /// <summary>Attaches a copy of the controller to an instance (root) or node.</summary>
    public void AttachAnimator(Entity entity, AnimatorController controller) =>
        Check(Native.AnimatorAttach(Live, entity.Value, controller.Handle));
    public void SetAnimatorFloat(Entity entity, string name, float value) => Native.AnimatorSetFloat(Live, entity.Value, name, value);
    public void SetAnimatorBool(Entity entity, string name, bool value) => Native.AnimatorSetBool(Live, entity.Value, name, value);
    public void SetAnimatorTrigger(Entity entity, string name) => Native.AnimatorSetTrigger(Live, entity.Value, name);
    /// <summary>The animator's current state index, or null without an animator.</summary>
    public int? AnimatorState(Entity entity)
    {
        int s = Native.AnimatorCurrentState(Live, entity.Value);
        return s < 0 ? null : s;
    }
    public string? AnimatorStateName(Entity entity) => Marshal.PtrToStringUTF8(Native.AnimatorCurrentStateName(Live, entity.Value));
    public float AnimatorNormalizedTime(Entity entity) => Native.AnimatorNormalizedTime(Live, entity.Value);
    /// <summary>Events crossed during the last animator step.</summary>
    public IReadOnlyList<string> AnimatorEvents(Entity entity)
    {
        var events = new List<string>();
        nuint count = Native.AnimatorEventCount(Live, entity.Value);
        for (nuint i = 0; i < count; i++)
            if (Marshal.PtrToStringUTF8(Native.AnimatorEventName(Live, entity.Value, i)) is { } name) events.Add(name);
        return events;
    }

    // ---- Audio ----
    public void Play(Sound sound, float gain = 1f, float pan = 0f) => Native.AudioPlay(Live, sound.Handle, gain, pan);
    /// <summary>Plays a built-in song: "platformer", "night" or anything else for the sandbox ambient theme (no-op without audio).</summary>
    public void PlaySong(string name, float fadeSeconds = 0f) => Native.SongPlay(Live, name, fadeSeconds);
    public void StopSong(float fadeSeconds = 0f) => Native.SongStop(Live, fadeSeconds);
    public void SetMasterVolume(float volume) => Native.SetMasterVolume(Live, volume);
    public void SetSfxVolume(float volume) => Native.SetSfxVolume(Live, volume);
    public void SetMusicVolume(float volume) => Native.SetMusicVolume(Live, volume);
    public void SetMuted(bool muted) => Native.SetMute(Live, muted);

    private static int AlignOf<T>() where T : unmanaged => sizeof(AlignHelper<T>) - sizeof(T);
    [StructLayout(LayoutKind.Sequential)] private struct AlignHelper<T> where T : unmanaged { public byte Pad; public T Value; }
}

/// <summary>A GPU mesh, released by Dispose (or the finalizer). Null from the factories without a GPU.</summary>
public sealed class Mesh : SafeHandle
{
    private Mesh(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.MeshDestroy(handle);
        return true;
    }

    /// <summary>An empty mesh whose shape changes every frame: see SoftBody.UpdateMesh.</summary>
    public static Mesh? Dynamic(App app) => Wrap(Native.MeshCreateDynamic(app.Raw));
    public static Mesh? Cube(App app, float size) => Wrap(Native.MeshCreateCube(app.Raw, size));
    public static Mesh? Sphere(App app, float radius, int rings = 16, int sectors = 24) =>
        Wrap(Native.MeshCreateSphere(app.Raw, radius, rings, sectors));
    public static Mesh? Plane(App app, float width, float depth) => Wrap(Native.MeshCreatePlane(app.Raw, width, depth));
    /// <summary>A plane with this many squares, such as for water with waves (App.DrawWater).</summary>
    public static Mesh? Grid(App app, float width, float depth, int columns, int rows) =>
        Wrap(Native.MeshCreateGrid(app.Raw, width, depth, columns, rows));
    public static Mesh? Cylinder(App app, float radius, float height, int sectors = 24) =>
        Wrap(Native.MeshCreateCylinder(app.Raw, radius, height, sectors));
    /// <summary>A mesh from positions (xyz per vertex) and triangle indices.</summary>
    public static unsafe Mesh? Upload(App app, ReadOnlySpan<float> positions, ReadOnlySpan<uint> indices)
    {
        if (positions.Length % 3 != 0) throw new ArgumentException("xyz per vertex expected", nameof(positions));
        fixed (float* v = positions)
        fixed (uint* i = indices)
            return Wrap(Native.MeshUpload(app.Raw, v, (nuint)(positions.Length / 3), i, (nuint)indices.Length));
    }
    private static Mesh? Wrap(nint raw) => raw == 0 ? null : new Mesh(raw);
}

/// <summary>An audio sample, released by Dispose (or the finalizer).</summary>
public sealed class Sound : SafeHandle
{
    private Sound(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.SampleDestroy(handle);
        return true;
    }

    public static Sound? Preset(App app, SfxPreset preset, uint seed = 0)
    {
        nint raw = Native.SfxCreatePreset(app.Raw, (int)preset, seed);
        return raw == 0 ? null : new Sound(raw);
    }
    /// <summary>Synthesizes a sound from sfxr-style parameters.</summary>
    public static unsafe Sound? Custom(App app, SfxParams p)
    {
        NativeSfxParams n = p.ToNative();
        nint raw = Native.SfxCreateCustom(app.Raw, &n);
        return raw == 0 ? null : new Sound(raw);
    }
    /// <summary>A WAV file relative to the asset root (or absolute).</summary>
    public static Sound? LoadWav(App app, string path)
    {
        nint raw = Native.SampleLoadWav(app.Raw, path);
        return raw == 0 ? null : new Sound(raw);
    }
    /// <summary>Root mean square level of the samples (0 = silence).</summary>
    public float Rms => Native.SampleRms(handle);
    /// <summary>Length in frames (48 kHz stereo).</summary>
    public long FrameCount => (long)Native.SampleFrameCount(handle);
}

/// <summary>A glTF model (.gltf / .glb), destroyed with its instances by Dispose (or the finalizer). Headless apps
/// get the node tree, skins and clips without GPU data.</summary>
public sealed class Model : SafeHandle
{
    private Model(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.ModelDestroy(handle);
        return true;
    }

    /// <summary>Loads through the asset root and packs (absolute paths as they are); null on failure.</summary>
    public static Model? Load(App app, string path) => Wrap(Native.ModelLoad(app.Raw, path));
    public static unsafe Model? LoadMemory(App app, ReadOnlySpan<byte> data)
    {
        fixed (byte* p = data) return Wrap(Native.ModelLoadMemory(app.Raw, p, (nuint)data.Length));
    }
    private static Model? Wrap(nint raw) => raw == 0 ? null : new Model(raw);

    public int NodeCount => (int)Native.ModelNodeCount(handle);
    public int MeshCount => (int)Native.ModelMeshCount(handle);
    /// <summary>Clips = the file's animations, in file order.</summary>
    public int ClipCount => Native.ModelClipCount(handle);
    public string? ClipName(int clip) => Marshal.PtrToStringUTF8(Native.ModelClipName(handle, clip));
    public float ClipDuration(int clip) => Native.ModelClipDuration(handle, clip);
    public int? FindClip(string name)
    {
        int clip = Native.ModelFindClip(handle, name);
        return clip < 0 ? null : clip;
    }
    /// <summary>Creates the model's entities under a new root entity (move it with SetTransform).</summary>
    public Entity? Instantiate(App app)
    {
        ulong e = Native.ModelInstantiate(app.Raw, handle);
        return e == Native.NullEntity ? null : new Entity(e);
    }
}

public enum AnimatorParameter { Float = 0, Bool = 1, Trigger = 2 }
public enum AnimatorCondition { Greater = 0, Less = 1, IsTrue = 2, IsFalse = 3 }

/// <summary>A state machine of clips (one layer), built once and attached with App.AttachAnimator.</summary>
public sealed class AnimatorController : SafeHandle
{
    public AnimatorController() : base(0, true) => SetHandle(Native.AnimatorControllerCreate());
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.AnimatorControllerDestroy(handle);
        return true;
    }

    private static void Check(int result)
    {
        if (result != 0) throw new MgeException(result, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
    }

    public void AddParameter(string name, AnimatorParameter type) => Check(Native.AnimatorAddParameter(handle, name, (int)type));
    /// <summary>Returns the state index (the first state is the default), or null. duration = the clip's length.</summary>
    public int? AddState(string name, int clip, float duration, float speed = 1f, bool loop = true)
    {
        int s = Native.AnimatorAddState(handle, name, clip, duration, speed, loop);
        return s < 0 ? null : s;
    }
    /// <summary>A named event <paramref name="time"/> seconds into the state, reported once per crossing.</summary>
    public void AddEvent(int state, float time, string name) => Check(Native.AnimatorAddEvent(handle, state, time, name));
    public void SetDefaultState(int state) => Check(Native.AnimatorSetDefaultState(handle, state));
    /// <summary>from null = any state; duration = crossfade seconds; exitTime = normalized time to wait for.</summary>
    public int? AddTransition(int? from, int to, float duration = 0f, float? exitTime = null)
    {
        int t = Native.AnimatorAddTransition(handle, from ?? -1, to, duration, exitTime ?? -1f);
        return t < 0 ? null : t;
    }
    public void AddCondition(int transition, string parameter, AnimatorCondition op, float threshold = 0f) =>
        Check(Native.AnimatorAddCondition(handle, transition, parameter, (int)op, threshold));
}

/// <summary>Column-major 4×4 matrices (the layout the C API expects).</summary>
public static class MathF4
{
    public static float[] Identity() => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];

    public static float[] Multiply(float[] a, float[] b)
    {
        var r = new float[16];
        for (int c = 0; c < 4; c++)
            for (int row = 0; row < 4; row++)
                for (int k = 0; k < 4; k++)
                    r[c * 4 + row] += a[k * 4 + row] * b[c * 4 + k];
        return r;
    }

    public static float[] RotationY(float a)
    {
        var m = Identity();
        (m[0], m[2], m[8], m[10]) = (MathF.Cos(a), -MathF.Sin(a), MathF.Sin(a), MathF.Cos(a));
        return m;
    }

    public static float[] RotationX(float a)
    {
        var m = Identity();
        (m[5], m[6], m[9], m[10]) = (MathF.Cos(a), MathF.Sin(a), -MathF.Sin(a), MathF.Cos(a));
        return m;
    }

    /// <summary>Right-handed, depth in [0, 1] (SDL GPU)</summary>
    public static float[] Perspective(float fovY, float aspect, float near, float far)
    {
        float f = 1f / MathF.Tan(fovY / 2f);
        var m = new float[16];
        (m[0], m[5], m[10], m[11], m[14]) = (f / aspect, f, far / (near - far), -1f, near * far / (near - far));
        return m;
    }

    public static float[] LookAt((float X, float Y, float Z) eye, (float X, float Y, float Z) target)
    {
        var f = Normalize((target.X - eye.X, target.Y - eye.Y, target.Z - eye.Z));
        var s = Normalize(Cross(f, (0, 1, 0)));
        var u = Cross(s, f);
        return [s.X, u.X, -f.X, 0, s.Y, u.Y, -f.Y, 0, s.Z, u.Z, -f.Z, 0,
                -Dot(s, eye), -Dot(u, eye), Dot(f, eye), 1];
    }

    private static (float X, float Y, float Z) Cross((float X, float Y, float Z) a, (float X, float Y, float Z) b) =>
        (a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X);
    private static float Dot((float X, float Y, float Z) a, (float X, float Y, float Z) b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z;
    private static (float X, float Y, float Z) Normalize((float X, float Y, float Z) a)
    {
        float l = MathF.Sqrt(Dot(a, a));
        return (a.X / l, a.Y / l, a.Z / l);
    }
}

public enum AssetState { Loading = 0, Ready = 1, Failed = 2 }

/// <summary>Progress of the asynchronous loads (App.AssetProgress); Completed counts ready and failed loads.</summary>
public readonly record struct AssetProgress(uint Requested, uint Completed, uint Failed, float Fraction);

/// <summary>A GPU texture, released by Dispose (or the finalizer). Factories return null when it can't be created.</summary>
public sealed class Texture : SafeHandle
{
    private Texture(nint raw, bool owned = true) : base(0, owned) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.TextureDestroy(handle);
        return true;
    }
    private static Texture? Wrap(nint raw) => raw == 0 ? null : new Texture(raw);
    internal static Texture Borrow(nint raw) => new(raw, false);

    /// <summary>A PNG / JPG / … file relative to the asset root (or absolute).</summary>
    public static Texture? Load(App app, string path) => Wrap(Native.TextureLoad(app.Raw, path));
    /// <summary>Returns at once; decoded on a worker and uploaded later (see State).</summary>
    public static Texture? LoadAsync(App app, string path) => Wrap(Native.TextureLoadAsync(app.Raw, path));
    /// <summary>From RGBA8 pixels, rows top to bottom (width * height * 4 bytes).</summary>
    public static unsafe Texture? FromRgba(App app, int width, int height, ReadOnlySpan<byte> pixels)
    {
        if (width <= 0 || height <= 0 || pixels.Length != (long)width * height * 4) return null;
        fixed (byte* p = pixels) return Wrap(Native.TextureCreateRgba(app.Raw, width, height, p));
    }

    /// <summary>The normal map of a picture (RGBA) whose bright parts stand out, strength pixels from black to white.</summary>
    public static unsafe Texture? NormalMap(App app, int width, int height, ReadOnlySpan<byte> pixels, float strength = 2)
    {
        if (width <= 0 || height <= 0 || pixels.Length != (long)width * height * 4) return null;
        fixed (byte* p = pixels) return Wrap(Native.TextureCreateNormalMap(app.Raw, width, height, p, strength));
    }

    /// <summary>One that views draw into (View.Target), for meshes and App.Image. It is black until the first frame that
    /// draws it, and what is drawn into it shows its image of the frame before. mipmaps: for one that is seen from far
    /// away.</summary>
    public static Texture? Render(App app, int width, int height, bool mipmaps = false) =>
        Wrap(Native.RenderTextureCreate(app.Raw, width, height, mipmaps));

    public AssetState State => (AssetState)Native.TextureState(handle);
    public unsafe (int Width, int Height) Size
    {
        get
        {
            int w = 0, h = 0;
            Native.TextureSize(handle, &w, &h);
            return (w, h);
        }
    }
}

public enum Tonemap { None = 0, Aces = 1, AgX = 2 }
/// <summary>Taa averages the last frames: it also quiets what flickers (FXAA with several window views).</summary>
public enum Antialiasing { None = 0, Fxaa = 1, Smaa = 2, Taa = 3 }

/// <summary>Post-processing settings (App.SetPost). Default = every effect off; Modern = bloom, ACES, FXAA, vignette.</summary>
public record struct PostSettings
{
    public bool Bloom;
    public float BloomThreshold, BloomIntensity;
    public Tonemap Tonemap;
    public float Exposure;
    public Antialiasing Antialiasing;
    /// <summary>0 = off … 1 = black corners.</summary>
    public float Vignette;
    public float Saturation, Contrast;
    /// <summary>&lt; 1 renders smaller and upscales (pixelated look).</summary>
    public float RenderScale;
    /// <summary>0 = off, 0.5 = the shutter is open half of the frame, as in films.</summary>
    public float MotionBlur;

    public static unsafe PostSettings Default
    {
        get
        {
            NativePostSettings n;
            Native.PostSettingsDefault(&n);
            return FromNative(n);
        }
    }
    public static unsafe PostSettings Modern
    {
        get
        {
            NativePostSettings n;
            Native.PostSettingsModern(&n);
            return FromNative(n);
        }
    }
    private static PostSettings FromNative(NativePostSettings n) => new()
    {
        Bloom = n.Bloom != 0, BloomThreshold = n.BloomThreshold, BloomIntensity = n.BloomIntensity,
        Tonemap = (Tonemap)n.Tonemap, Exposure = n.Exposure, Antialiasing = (Antialiasing)n.Antialiasing,
        Vignette = n.Vignette, Saturation = n.Saturation, Contrast = n.Contrast, RenderScale = n.RenderScale,
        MotionBlur = n.MotionBlur,
    };
    internal readonly unsafe NativePostSettings ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativePostSettings), Bloom = (byte)(Bloom ? 1 : 0),
        BloomThreshold = BloomThreshold, BloomIntensity = BloomIntensity, Tonemap = (int)Tonemap, Exposure = Exposure,
        Antialiasing = (int)Antialiasing, Vignette = Vignette, Saturation = Saturation, Contrast = Contrast,
        RenderScale = RenderScale, MotionBlur = MotionBlur,
    };
}

/// <summary>A point light component, lit at its entity's Transform.</summary>
public record struct PointLight
{
    public (float R, float G, float B) Color;
    public float Intensity;
    /// <summary>Light reaches 0 here.</summary>
    public float Range;
    public bool Enabled, CastShadow;

    public static unsafe PointLight Default
    {
        get
        {
            NativePointLight n;
            Native.PointLightDefault(&n);
            return FromNative(n);
        }
    }
    internal static unsafe PointLight FromNative(NativePointLight n) => new()
    {
        Color = (n.Color[0], n.Color[1], n.Color[2]), Intensity = n.Intensity, Range = n.Range,
        Enabled = n.Enabled != 0, CastShadow = n.CastShadow != 0,
    };
    internal readonly unsafe NativePointLight ToNative()
    {
        NativePointLight n = default;
        n.Color[0] = Color.R; n.Color[1] = Color.G; n.Color[2] = Color.B;
        n.Intensity = Intensity; n.Range = Range;
        n.Enabled = (byte)(Enabled ? 1 : 0); n.CastShadow = (byte)(CastShadow ? 1 : 0);
        return n;
    }
}

/// <summary>What a decal looks like, for App.SetDecalMaterial.</summary>
public record struct DecalMaterial
{
    /// <summary>Its alpha says where there is something.</summary>
    public Texture? Albedo;
    public Texture? Normal;
    /// <summary>g: roughness, b: metallic; times the next two.</summary>
    public Texture? MetallicRoughness;
    public float Roughness, Metallic, NormalScale;
    /// <summary>0: changes only the normal and the roughness.</summary>
    public float AlbedoStrength;
    /// <summary>How much of the colour shines by itself.</summary>
    public float Emissive;

    public static unsafe DecalMaterial Default
    {
        get
        {
            NativeDecalMaterial n;
            Native.DecalMaterialDefault(&n);
            return new()
            {
                Roughness = n.Roughness, Metallic = n.Metallic, NormalScale = n.NormalScale,
                AlbedoStrength = n.AlbedoStrength, Emissive = n.Emissive,
            };
        }
    }
    internal readonly unsafe NativeDecalMaterial ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeDecalMaterial), Albedo = Albedo?.Handle ?? 0, Normal = Normal?.Handle ?? 0,
        MetallicRoughness = MetallicRoughness?.Handle ?? 0, Roughness = Roughness, Metallic = Metallic,
        NormalScale = NormalScale, AlbedoStrength = AlbedoStrength, Emissive = Emissive,
    };
}

/// <summary>A component: a picture projected onto the surfaces in a box around its entity's Transform, looking along
/// its +Z.</summary>
public record struct Decal
{
    /// <summary>Of App.SetDecalMaterial.</summary>
    public string Material;
    /// <summary>Width, height, and depth of what it covers.</summary>
    public (float X, float Y, float Z) Size;
    /// <summary>Times that of the material; A is the opacity.</summary>
    public (float R, float G, float B, float A) Color;
    /// <summary>Surfaces turned away by more degrees than this don't get it. 180: all do.</summary>
    public float MaxAngle;
    /// <summary>Higher ones cover lower ones; at the same order, newer ones.</summary>
    public int Order;
    /// <summary>Seconds until the entity is destroyed; 0 = never. Fade: how many of them it takes to disappear.</summary>
    public float Lifetime, Fade;
    /// <summary>Grows by itself.</summary>
    public float Age;
    public bool Enabled;

    public static unsafe Decal Default
    {
        get
        {
            NativeDecal n;
            Native.DecalDefault(&n);
            return FromNative(n);
        }
    }
    internal static unsafe Decal FromNative(NativeDecal n) => new()
    {
        Material = Marshal.PtrToStringUTF8(n.Material) ?? "", Size = (n.Size[0], n.Size[1], n.Size[2]),
        Color = (n.Color[0], n.Color[1], n.Color[2], n.Color[3]), MaxAngle = n.MaxAngle, Order = n.Order,
        Lifetime = n.Lifetime, Fade = n.Fade, Age = n.Age, Enabled = n.Enabled != 0,
    };
    internal readonly unsafe NativeDecal ToNative(nint material)
    {
        NativeDecal n = default;
        n.Material = material;
        n.Size[0] = Size.X; n.Size[1] = Size.Y; n.Size[2] = Size.Z;
        n.Color[0] = Color.R; n.Color[1] = Color.G; n.Color[2] = Color.B; n.Color[3] = Color.A;
        n.MaxAngle = MaxAngle; n.Order = Order; n.Lifetime = Lifetime; n.Fade = Fade; n.Age = Age;
        n.Enabled = (byte)(Enabled ? 1 : 0);
        return n;
    }
}

/// <summary>A spot light component; shines along its entity's rotated -Z.</summary>
public record struct SpotLight
{
    public (float R, float G, float B) Color;
    public float Intensity, Range;
    /// <summary>Degrees from the axis: full intensity inside.</summary>
    public float InnerAngle;
    /// <summary>Fades to 0 here.</summary>
    public float OuterAngle;
    public bool Enabled, CastShadow;

    public static unsafe SpotLight Default
    {
        get
        {
            NativeSpotLight n;
            Native.SpotLightDefault(&n);
            return FromNative(n);
        }
    }
    internal static unsafe SpotLight FromNative(NativeSpotLight n) => new()
    {
        Color = (n.Color[0], n.Color[1], n.Color[2]), Intensity = n.Intensity, Range = n.Range,
        InnerAngle = n.InnerAngle, OuterAngle = n.OuterAngle, Enabled = n.Enabled != 0, CastShadow = n.CastShadow != 0,
    };
    internal readonly unsafe NativeSpotLight ToNative()
    {
        NativeSpotLight n = default;
        n.Color[0] = Color.R; n.Color[1] = Color.G; n.Color[2] = Color.B;
        n.Intensity = Intensity; n.Range = Range; n.InnerAngle = InnerAngle; n.OuterAngle = OuterAngle;
        n.Enabled = (byte)(Enabled ? 1 : 0); n.CastShadow = (byte)(CastShadow ? 1 : 0);
        return n;
    }
}

/// <summary>Cascaded sun shadows (App.SetShadows). Default = enabled with the engine defaults.</summary>
public record struct ShadowSettings
{
    public bool Enabled;
    /// <summary>Per cascade.</summary>
    public uint Resolution;
    /// <summary>1–4.</summary>
    public int CascadeCount;
    public float MaxDistance, DepthBias;
    /// <summary>In shadow texels.</summary>
    public float NormalOffset;
    /// <summary>Shadow-casting point/spot lights that get atlas tiles.</summary>
    public int LocalLights;

    public static unsafe ShadowSettings Default
    {
        get
        {
            NativeShadowSettings n;
            Native.ShadowSettingsDefault(&n);
            return new()
            {
                Enabled = n.Enabled != 0, Resolution = n.Resolution, CascadeCount = n.CascadeCount,
                MaxDistance = n.MaxDistance, DepthBias = n.DepthBias, NormalOffset = n.NormalOffset, LocalLights = n.LocalLights,
            };
        }
    }
    internal readonly unsafe NativeShadowSettings ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeShadowSettings), Enabled = (byte)(Enabled ? 1 : 0), Resolution = Resolution,
        CascadeCount = CascadeCount, MaxDistance = MaxDistance, DepthBias = DepthBias, NormalOffset = NormalOffset,
        LocalLights = LocalLights,
    };
}

/// <summary>Localized string tables from CSV ("key,en,es,…"); headless, no app needed.</summary>
public sealed class Localization : SafeHandle
{
    public Localization() : base(0, true) => SetHandle(Native.LocalizationCreate());
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.LocalizationDestroy(handle);
        return true;
    }
    private static MgeException Error() => new(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");

    /// <summary>Adds the CSV's languages and keys (later loads override); throws on malformed CSV.</summary>
    public void LoadCsv(string csv)
    {
        if (!Native.LocalizationLoadCsv(handle, csv)) throw Error();
    }
    /// <summary>Path relative to the asset root (or absolute); asset packs first.</summary>
    public void LoadCsvFile(string path)
    {
        if (!Native.LocalizationLoadCsvFile(handle, path)) throw Error();
    }
    public string Language
    {
        get => Marshal.PtrToStringUTF8(Native.LocalizationLanguage(handle)) ?? "";
        set => Native.LocalizationSetLanguage(handle, value);
    }
    /// <summary>Text in the current language, else the fallback language ("en"), else the key itself.</summary>
    public string Tr(string key) => Marshal.PtrToStringUTF8(Native.Tr(handle, key)) ?? "";
    /// <summary>key.one / key.few / key.other… for count; {n} is replaced by it.</summary>
    public string TrPlural(string key, long count) => Marshal.PtrToStringUTF8(Native.TrPlural(handle, key, count)) ?? "";
}

public enum DialogueStep { Line = 0, Options = 1, Command = 2, End = 3 }

/// <summary>A Yarn Spinner subset dialogue (ADR 0009); headless. Keeps its Localization alive while set.</summary>
public sealed class Dialogue : SafeHandle
{
    private Localization? _localization;
    private Dialogue(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.DialogueDestroy(handle);
        return true;
    }
    private static Dialogue Wrap(nint raw) =>
        raw != 0 ? new Dialogue(raw) : throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
    private static string Str(nint p) => Marshal.PtrToStringUTF8(p) ?? "";

    /// <summary>Parses a script; throws with "line N: …" on a syntax error.</summary>
    public static Dialogue Parse(string script) => Wrap(Native.DialogueCreate(script));
    /// <summary>The same from a file under the asset root (asset packs first).</summary>
    public static Dialogue Load(string path) => Wrap(Native.DialogueLoad(path));

    public bool HasNode(string node) => Native.DialogueHasNode(handle, node);
    /// <summary>Starts at a node (variables are kept); false if it does not exist.</summary>
    public bool Start(string node) => Native.DialogueStart(handle, node);
    public DialogueStep Advance() => (DialogueStep)Native.DialogueAdvance(handle);
    public DialogueStep CurrentStep => (DialogueStep)Native.DialogueCurrentStep(handle);
    public string LineText => Str(Native.DialogueLineText(handle));
    /// <summary>"" for narration.</summary>
    public string LineSpeaker => Str(Native.DialogueLineSpeaker(handle));
    /// <summary>From #line:id, or "".</summary>
    public string LineId => Str(Native.DialogueLineId(handle));
    public int OptionCount => (int)Native.DialogueOptionCount(handle);
    public string OptionText(int index) => Str(Native.DialogueOptionText(handle, (nuint)index));
    /// <summary>False when the option's &lt;&lt;if&gt;&gt; failed.</summary>
    public bool OptionAvailable(int index) => Native.DialogueOptionAvailable(handle, (nuint)index);
    public void Choose(int index)
    {
        if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
        int r = Native.DialogueChoose(handle, (nuint)index);
        if (r != 0) throw new MgeException(r, Str(Native.LastError()));
    }
    /// <summary>A &lt;&lt;command args&gt;&gt; for the game.</summary>
    public string CommandName => Str(Native.DialogueCommandName(handle));
    /// <summary>The command's arguments (split on spaces, quotes kept together).</summary>
    public string[] CommandArgs
    {
        get
        {
            var args = new string[(int)Native.DialogueCommandArgCount(handle)];
            for (int i = 0; i < args.Length; ++i) args[i] = Str(Native.DialogueCommandArg(handle, (nuint)i));
            return args;
        }
    }
    /// <summary>Variables are named without the '$'.</summary>
    public void SetNumber(string variable, double value) => Native.DialogueSetNumber(handle, variable, value);
    public void SetBool(string variable, bool value) => Native.DialogueSetBool(handle, variable, value);
    public void SetString(string variable, string value) => Native.DialogueSetString(handle, variable, value);
    public double GetNumber(string variable) => Native.DialogueGetNumber(handle, variable);
    public bool GetBool(string variable) => Native.DialogueGetBool(handle, variable);
    public string GetString(string variable) => Str(Native.DialogueGetString(handle, variable));
    public int VisitCount(string node) => Native.DialogueVisitCount(handle, node);
    /// <summary>Lines and options with a #line:id are looked up in it (null turns it off).</summary>
    public Localization? Localization
    {
        get => _localization;
        set
        {
            Native.DialogueSetLocalization(handle, value?.Handle ?? 0);
            _localization = value;
        }
    }
    /// <summary>Mid-conversation state as JSON (node, position, variables, visits).</summary>
    public string Save() => Str(Native.DialogueSave(handle));
    /// <summary>Re-presents the saved line or options; false (state unchanged) when it doesn't match the script.</summary>
    public bool Restore(string json) => Native.DialogueRestore(handle, json);
}

/// <summary>Where an anchored UI panel sits on the screen.</summary>
public enum UiAnchor { TopLeft = 0, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight }

/// <summary>A camera component (projection only; the view comes from the entity's Transform).</summary>
public record struct Camera
{
    /// <summary>Radians.</summary>
    public float FovY;
    public float NearPlane, FarPlane;
    public bool Orthographic;
    /// <summary>Half the view height in orthographic mode.</summary>
    public float OrthoSize;
    public static Camera Default => new() { FovY = MathF.PI / 3, NearPlane = 0.1f, FarPlane = 1000f, OrthoSize = 10f };
}

public enum ParticlePreset { Sparks = 0, Fire = 1, Smoke = 2, Explosion = 3, Rain = 4 }
public enum ParticleShape { Point = 0, Sphere = 1, Cone = 2, Box = 3 }

/// <summary>Emitter settings; start from ParticleParams.Preset and tweak.</summary>
public record struct ParticleParams
{
    public uint Capacity;
    public float Rate;
    public int BurstCount;
    /// <summary>0 = burst once.</summary>
    public float BurstInterval;
    /// <summary>&lt;= 0 = forever.</summary>
    public float Duration;
    public bool Loop;
    public ParticleShape Shape;
    public (float X, float Y, float Z) Direction;
    /// <summary>Degrees.</summary>
    public float ConeAngle, Radius;
    public (float X, float Y, float Z) BoxHalfExtents;
    public float LifeMin, LifeMax, SpeedMin, SpeedMax, SizeMin, SizeMax;
    public (float X, float Y, float Z) Gravity;
    public float Drag;
    public (float R, float G, float B, float A) ColorStart, ColorEnd;
    public float SizeEnd;
    public bool Additive;
    public ulong Seed;
    /// <summary>Simulated on the GPU, for tens or hundreds of thousands (without one: on the CPU as usual).</summary>
    public bool Gpu;
    /// <summary>On the GPU: with what the camera sees. What it doesn't see isn't there.</summary>
    public bool Collide;
    /// <summary>A particle ends where it hits, like a drop of rain.</summary>
    public bool CollideDies;
    /// <summary>How much of the speed towards the surface comes back, and how much of that along it is lost.</summary>
    public float CollideBounce, CollideFriction;
    /// <summary>World units: a surface that moves takes along particles this far behind it.</summary>
    public float CollideThickness;

    public static unsafe ParticleParams Preset(ParticlePreset preset)
    {
        NativeParticleParams n;
        Native.ParticleParamsPreset(&n, (int)preset);
        return new()
        {
            Capacity = n.Capacity, Rate = n.Rate, BurstCount = n.BurstCount, BurstInterval = n.BurstInterval,
            Duration = n.Duration, Loop = n.Loop != 0, Shape = (ParticleShape)n.Shape,
            Direction = (n.Direction[0], n.Direction[1], n.Direction[2]), ConeAngle = n.ConeAngle, Radius = n.Radius,
            BoxHalfExtents = (n.BoxHalfExtents[0], n.BoxHalfExtents[1], n.BoxHalfExtents[2]),
            LifeMin = n.LifeMin, LifeMax = n.LifeMax, SpeedMin = n.SpeedMin, SpeedMax = n.SpeedMax,
            SizeMin = n.SizeMin, SizeMax = n.SizeMax, Gravity = (n.Gravity[0], n.Gravity[1], n.Gravity[2]), Drag = n.Drag,
            ColorStart = (n.ColorStart[0], n.ColorStart[1], n.ColorStart[2], n.ColorStart[3]),
            ColorEnd = (n.ColorEnd[0], n.ColorEnd[1], n.ColorEnd[2], n.ColorEnd[3]),
            SizeEnd = n.SizeEnd, Additive = n.Additive != 0, Seed = n.Seed,
            Gpu = n.Gpu != 0, Collide = n.Collide != 0, CollideDies = n.CollideDies != 0,
            CollideBounce = n.CollideBounce, CollideFriction = n.CollideFriction, CollideThickness = n.CollideThickness,
        };
    }

    internal readonly unsafe NativeParticleParams ToNative()
    {
        NativeParticleParams n = default;
        n.StructSize = (nuint)sizeof(NativeParticleParams);
        n.Capacity = Capacity; n.Rate = Rate; n.BurstCount = BurstCount; n.BurstInterval = BurstInterval;
        n.Duration = Duration; n.Loop = (byte)(Loop ? 1 : 0); n.Shape = (int)Shape;
        n.Direction[0] = Direction.X; n.Direction[1] = Direction.Y; n.Direction[2] = Direction.Z;
        n.ConeAngle = ConeAngle; n.Radius = Radius;
        n.BoxHalfExtents[0] = BoxHalfExtents.X; n.BoxHalfExtents[1] = BoxHalfExtents.Y; n.BoxHalfExtents[2] = BoxHalfExtents.Z;
        n.LifeMin = LifeMin; n.LifeMax = LifeMax; n.SpeedMin = SpeedMin; n.SpeedMax = SpeedMax;
        n.SizeMin = SizeMin; n.SizeMax = SizeMax;
        n.Gravity[0] = Gravity.X; n.Gravity[1] = Gravity.Y; n.Gravity[2] = Gravity.Z; n.Drag = Drag;
        n.ColorStart[0] = ColorStart.R; n.ColorStart[1] = ColorStart.G; n.ColorStart[2] = ColorStart.B; n.ColorStart[3] = ColorStart.A;
        n.ColorEnd[0] = ColorEnd.R; n.ColorEnd[1] = ColorEnd.G; n.ColorEnd[2] = ColorEnd.B; n.ColorEnd[3] = ColorEnd.A;
        n.SizeEnd = SizeEnd; n.Additive = (byte)(Additive ? 1 : 0); n.Seed = Seed;
        n.Gpu = (byte)(Gpu ? 1 : 0); n.Collide = (byte)(Collide ? 1 : 0); n.CollideDies = (byte)(CollideDies ? 1 : 0);
        n.CollideBounce = CollideBounce; n.CollideFriction = CollideFriction; n.CollideThickness = CollideThickness;
        return n;
    }
}

/// <summary>A particle emitter stepped and drawn by the app; inert after the app shuts down, freed by Dispose.</summary>
public sealed class ParticleEmitter : SafeHandle
{
    private ParticleEmitter(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.ParticlesDestroy(handle);
        return true;
    }
    public static unsafe ParticleEmitter? Create(App app, ParticleParams p)
    {
        NativeParticleParams n = p.ToNative();
        nint raw = Native.ParticlesCreate(app.Raw, &n);
        return raw == 0 ? null : new ParticleEmitter(raw);
    }
    public static ParticleEmitter? Create(App app, ParticlePreset preset)
    {
        nint raw = Native.ParticlesCreatePreset(app.Raw, (int)preset);
        return raw == 0 ? null : new ParticleEmitter(raw);
    }
    /// <summary>Emits from a fixed position (detaches from an entity).</summary>
    public unsafe void SetPosition(float x, float y, float z)
    {
        float* p = stackalloc float[3] { x, y, z };
        Native.ParticlesSetPosition(handle, p);
    }
    /// <summary>Follows an entity's Transform (null detaches).</summary>
    public void Attach(Entity? entity) => Native.ParticlesAttach(handle, entity?.Value ?? Native.NullEntity);
    public void Burst(int count) => Native.ParticlesBurst(handle, count);
    public void Play() => Native.ParticlesPlay(handle);
    /// <summary>Stops emitting; living particles finish.</summary>
    public void Stop() => Native.ParticlesStop(handle);
    /// <summary>On the GPU: at most.</summary>
    public int Alive => (int)Native.ParticlesAlive(handle);
    /// <summary>Emission over and every particle dead.</summary>
    public bool Finished => Native.ParticlesFinished(handle);
}

/// <summary>Orbit/follow camera settings; Default = the engine defaults.</summary>
public record struct ThirdPersonConfig
{
    public (float X, float Y, float Z) PivotOffset;
    public float Distance, MinDistance, MaxDistance;
    /// <summary>Degrees.</summary>
    public float MinPitch, MaxPitch;
    /// <summary>Degrees per look unit.</summary>
    public float Sensitivity;
    /// <summary>1/s; &lt;= 0 snaps.</summary>
    public float FollowSmoothing, RotationSmoothing;
    public bool InvertY;

    public static unsafe ThirdPersonConfig Default
    {
        get
        {
            NativeThirdPersonConfig n;
            Native.ThirdPersonConfigDefault(&n);
            return new()
            {
                PivotOffset = (n.PivotOffset[0], n.PivotOffset[1], n.PivotOffset[2]), Distance = n.Distance,
                MinDistance = n.MinDistance, MaxDistance = n.MaxDistance, MinPitch = n.MinPitch, MaxPitch = n.MaxPitch,
                Sensitivity = n.Sensitivity, FollowSmoothing = n.FollowSmoothing, RotationSmoothing = n.RotationSmoothing,
                InvertY = n.InvertY != 0,
            };
        }
    }
}

/// <summary>A third-person camera rig (headless math); drive the app camera with Apply.</summary>
public sealed unsafe class ThirdPersonCamera : SafeHandle
{
    /// <summary>yaw -90 looks towards -Z.</summary>
    public ThirdPersonCamera(ThirdPersonConfig c, float yawDegrees, float pitchDegrees) : base(0, true)
    {
        NativeThirdPersonConfig n = default;
        n.StructSize = (nuint)sizeof(NativeThirdPersonConfig);
        n.PivotOffset[0] = c.PivotOffset.X; n.PivotOffset[1] = c.PivotOffset.Y; n.PivotOffset[2] = c.PivotOffset.Z;
        n.Distance = c.Distance; n.MinDistance = c.MinDistance; n.MaxDistance = c.MaxDistance;
        n.MinPitch = c.MinPitch; n.MaxPitch = c.MaxPitch; n.Sensitivity = c.Sensitivity;
        n.FollowSmoothing = c.FollowSmoothing; n.RotationSmoothing = c.RotationSmoothing; n.InvertY = (byte)(c.InvertY ? 1 : 0);
        SetHandle(Native.ThirdPersonCreate(&n, yawDegrees, pitchDegrees));
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.ThirdPersonDestroy(handle);
        return true;
    }
    /// <summary>Follows target with look deltas (e.g. mouse pixels) and zoom (+ in). dt &lt;= 0 freezes it.</summary>
    public void Update(float dt, (float X, float Y, float Z) target, float lookX, float lookY, float zoom = 0)
    {
        float* t = stackalloc float[3] { target.X, target.Y, target.Z };
        Native.ThirdPersonUpdate(handle, dt, t, lookX, lookY, zoom);
    }
    public void Snap((float X, float Y, float Z) target)
    {
        float* t = stackalloc float[3] { target.X, target.Y, target.Z };
        Native.ThirdPersonSnap(handle, t);
    }
    private (float X, float Y, float Z) Vec(delegate*<nint, float*, void> f)
    {
        float* o = stackalloc float[3];
        f(handle, o);
        return (o[0], o[1], o[2]);
    }
    public (float X, float Y, float Z) Position => Vec(&Native.ThirdPersonPosition);
    /// <summary>Horizontal forward on XZ (move the character relative to the view).</summary>
    public (float X, float Y, float Z) FlatForward => Vec(&Native.ThirdPersonFlatForward);
    public (float X, float Y, float Z) Right => Vec(&Native.ThirdPersonRight);
    /// <summary>Column-major view matrix.</summary>
    public float[] View
    {
        get
        {
            var m = new float[16];
            fixed (float* p = m) Native.ThirdPersonView(handle, p);
            return m;
        }
    }
    /// <summary>Sets the app's view matrix and optionally an entity's Transform.</summary>
    public void Apply(App app, Entity? entity = null) => Native.ThirdPersonApply(handle, app.Raw, entity?.Value ?? Native.NullEntity);
}

/// <summary>A 2D camera in world units: position at the view centre, zoom = screen pixels per unit, y down.</summary>
public sealed unsafe class Camera2D : SafeHandle
{
    public Camera2D(float viewportWidth, float viewportHeight) : base(0, true) =>
        SetHandle(Native.Camera2DCreate(viewportWidth, viewportHeight));
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.Camera2DDestroy(handle);
        return true;
    }
    internal nint Raw => handle;
    public void SetViewport(float width, float height) => Native.Camera2DSetViewport(handle, width, height);
    public (float X, float Y) Position
    {
        get
        {
            float x, y;
            Native.Camera2DGetPosition(handle, &x, &y);
            return (x, y);
        }
        set => Native.Camera2DSetPosition(handle, value.X, value.Y);
    }
    public void SetZoom(float zoom) => Native.Camera2DSetZoom(handle, zoom);
    /// <summary>Follow moves only when the target leaves the deadzone, then catches up (half-life seconds, 0 = snap).</summary>
    public void SetFollow(float deadzoneHalfWidth, float deadzoneHalfHeight, float halfLife) =>
        Native.Camera2DSetFollow(handle, deadzoneHalfWidth, deadzoneHalfHeight, halfLife);
    public void SetBounds(float minX, float minY, float maxX, float maxY) => Native.Camera2DSetBounds(handle, true, minX, minY, maxX, maxY);
    public void ClearBounds() => Native.Camera2DSetBounds(handle, false, 0, 0, 0, 0);
    public void Follow(float targetX, float targetY, float dt) => Native.Camera2DFollow(handle, targetX, targetY, dt);
    public void Shake(float intensity, float duration, uint seed = 0) => Native.Camera2DShake(handle, intensity, duration, seed);
    /// <summary>Advances the shake.</summary>
    public void Update(float dt) => Native.Camera2DUpdate(handle, dt);
    public (float X, float Y) WorldToScreen(float x, float y)
    {
        float sx, sy;
        Native.Camera2DWorldToScreen(handle, x, y, &sx, &sy);
        return (sx, sy);
    }
    public (float X, float Y) ScreenToWorld(float x, float y)
    {
        float wx, wy;
        Native.Camera2DScreenToWorld(handle, x, y, &wx, &wy);
        return (wx, wy);
    }
}

public enum MoveMode { Walk = 0, Fly = 1 }

/// <summary>A character controller component (movement settings; Grounded is read back).</summary>
public record struct CharacterController
{
    public MoveMode Mode;
    public float Speed, JumpSpeed, Gravity;
    public bool Grounded;
    public static CharacterController Default => new() { Speed = 4.3f, JumpSpeed = 8f, Gravity = 28f };
}

/// <summary>A rigid body component (Mass 0 = static).</summary>
public record struct RigidBody
{
    public (float X, float Y, float Z) Velocity;
    public float Mass, Restitution, GravityScale;
    public bool UseGravity, Kinematic;
    public static RigidBody Default => new() { Mass = 1f, Restitution = 0.2f, GravityScale = 1f, UseGravity = true };
}

public enum Ease
{
    Linear = 0, InQuad, OutQuad, InOutQuad, InCubic, OutCubic, InOutCubic, InSine, OutSine, InOutSine, InExpo, OutExpo,
    InOutExpo, InBack, OutBack, InOutBack, InElastic, OutElastic, InBounce, OutBounce, InOutBounce,
}

public static class Easing
{
    /// <summary>The curve at t (clamped to [0, 1]), as the engine's tweens use it.</summary>
    public static float Apply(this Ease ease, float t) => Native.EaseApply((int)ease, t);
}

/// <summary>sfxr-style synthesis parameters for Sound.Custom.</summary>
public record struct SfxParams
{
    /// <summary>0 square, 1 saw, 2 sine, 3 noise, 4 triangle.</summary>
    public int WaveType;
    public float AttackTime, SustainTime, SustainPunch, DecayTime, StartFrequency, MinFrequency, Slide, DeltaSlide,
        SquareDuty, DutySweep, VibratoDepth, VibratoSpeed, ChangeAmount, ChangeSpeed, LpFilterCutoff, LpFilterSweep,
        LpFilterResonance, HpFilterCutoff, HpFilterSweep, PhaserOffset, PhaserSweep, RepeatSpeed;

    internal readonly NativeSfxParams ToNative() => new()
    {
        WaveType = WaveType, AttackTime = AttackTime, SustainTime = SustainTime, SustainPunch = SustainPunch,
        DecayTime = DecayTime, StartFrequency = StartFrequency, MinFrequency = MinFrequency, Slide = Slide,
        DeltaSlide = DeltaSlide, SquareDuty = SquareDuty, DutySweep = DutySweep, VibratoDepth = VibratoDepth,
        VibratoSpeed = VibratoSpeed, ChangeAmount = ChangeAmount, ChangeSpeed = ChangeSpeed, LpFilterCutoff = LpFilterCutoff,
        LpFilterSweep = LpFilterSweep, LpFilterResonance = LpFilterResonance, HpFilterCutoff = HpFilterCutoff,
        HpFilterSweep = HpFilterSweep, PhaserOffset = PhaserOffset, PhaserSweep = PhaserSweep, RepeatSpeed = RepeatSpeed,
    };
}

/// <summary>A voxel block type.</summary>
public record struct BlockDesc(string Name, bool Solid, bool Opaque, (float R, float G, float B, float A) Color);

/// <summary>Block types for a VoxelWorld; headless.</summary>
public sealed class BlockRegistry : SafeHandle
{
    public BlockRegistry() : base(0, true) => SetHandle(Native.BlockRegistryCreate(0));
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.BlockRegistryDestroy(handle);
        return true;
    }
    /// <summary>Returns the new block's id (1, 2, …; 0 = air).</summary>
    public unsafe ushort Register(BlockDesc desc)
    {
        nint name = Marshal.StringToCoTaskMemUTF8(desc.Name);
        try
        {
            NativeBlockDesc n = default;
            n.Name = name;
            n.IsSolid = (byte)(desc.Solid ? 1 : 0);
            n.IsOpaque = (byte)(desc.Opaque ? 1 : 0);
            n.Color[0] = desc.Color.R; n.Color[1] = desc.Color.G; n.Color[2] = desc.Color.B; n.Color[3] = desc.Color.A;
            return Native.BlockRegister(handle, &n);
        }
        finally
        {
            Marshal.FreeCoTaskMem(name);
        }
    }
}

/// <summary>What VoxelWorld.Raycast hit.</summary>
public readonly record struct VoxelHit((int X, int Y, int Z) Block, (int X, int Y, int Z) Normal, float Distance, ushort BlockId,
                                       (float X, float Y, float Z) Point);

/// <summary>A chunked voxel world generated on demand by a stateless function. Keeps its registry alive.</summary>
public sealed unsafe class VoxelWorld : SafeHandle
{
    private readonly BlockRegistry _registry;
    private GCHandle _generator;

    /// <summary>generator(x, y, z) returns the block at each position (called when chunks load); null = empty.</summary>
    public VoxelWorld(BlockRegistry registry, Func<int, int, int, ushort>? generator) : base(0, true)
    {
        _registry = registry;
        if (generator != null)
        {
            _generator = GCHandle.Alloc(generator);
            SetHandle(Native.VoxelWorldCreate(0, registry.Handle, &Generate, GCHandle.ToIntPtr(_generator)));
        }
        else SetHandle(Native.VoxelWorldCreate(0, registry.Handle, null, 0));
    }

    [UnmanagedCallersOnly]
    private static ushort Generate(int x, int y, int z, nint userData)
    {
        try
        {
            return ((Func<int, int, int, ushort>)GCHandle.FromIntPtr(userData).Target!)(x, y, z);
        }
        catch
        {
            return 0; // Exceptions can't cross into native code
        }
    }

    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.VoxelWorldDestroy(handle);
        if (_generator.IsAllocated) _generator.Free();
        GC.KeepAlive(_registry);
        return true;
    }

    public ushort GetBlock(int x, int y, int z) => Native.VoxelWorldGetBlock(handle, x, y, z);
    public bool SetBlock(int x, int y, int z, ushort block) => Native.VoxelWorldSetBlock(handle, x, y, z, block);
    public VoxelHit? Raycast((float X, float Y, float Z) origin, (float X, float Y, float Z) dir, float maxDistance)
    {
        float* o = stackalloc float[3] { origin.X, origin.Y, origin.Z };
        float* d = stackalloc float[3] { dir.X, dir.Y, dir.Z };
        NativeVoxelHit h;
        if (!Native.VoxelWorldRaycast(handle, o, d, maxDistance, &h)) return null;
        return new VoxelHit((h.Block[0], h.Block[1], h.Block[2]), (h.Normal[0], h.Normal[1], h.Normal[2]), h.Distance, h.BlockId,
                            (h.Point[0], h.Point[1], h.Point[2]));
    }
}

/// <summary>Navmesh query settings; Default = the engine defaults.</summary>
public record struct NavQueryOptions
{
    /// <summary>Start/end farther than this from the mesh → no path.</summary>
    public float MaxSnapDistance;
    /// <summary>A* gives up after this many triangles.</summary>
    public int MaxExpanded;
    /// <summary>Drop corners that can be skipped in a straight line.</summary>
    public bool Shortcut;

    public static unsafe NavQueryOptions Default
    {
        get
        {
            NativeNavQueryOptions n;
            Native.NavQueryOptionsDefault(&n);
            return new() { MaxSnapDistance = n.MaxSnapDistance, MaxExpanded = n.MaxExpanded, Shortcut = n.Shortcut != 0 };
        }
    }
    internal readonly unsafe NativeNavQueryOptions ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeNavQueryOptions), MaxSnapDistance = MaxSnapDistance, MaxExpanded = MaxExpanded,
        Shortcut = (byte)(Shortcut ? 1 : 0),
    };
}

/// <summary>Grid path / flow field settings; Default = the engine defaults.</summary>
public record struct GridPathOptions
{
    public bool AllowDiagonal;
    /// <summary>Diagonals need one free orthogonal neighbour instead of two.</summary>
    public bool CutCorners;
    public int MaxExpanded;
    /// <summary>GridPath.Find: free cells all cost 1, whatever their cost. Much faster around large obstacles (Jump Point
    /// Search).</summary>
    public bool UniformCost;

    public static unsafe GridPathOptions Default
    {
        get
        {
            NativeGridPathOptions n;
            Native.GridPathOptionsDefault(&n);
            return new()
            {
                AllowDiagonal = n.AllowDiagonal != 0, CutCorners = n.CutCorners != 0, MaxExpanded = n.MaxExpanded,
                UniformCost = n.UniformCost != 0,
            };
        }
    }
    internal readonly unsafe NativeGridPathOptions ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeGridPathOptions), AllowDiagonal = (byte)(AllowDiagonal ? 1 : 0),
        CutCorners = (byte)(CutCorners ? 1 : 0), MaxExpanded = MaxExpanded, UniformCost = (byte)(UniformCost ? 1 : 0),
    };
}

/// <summary>A navmesh path: points from start to end, and the off-mesh link taken to reach each (null = none).</summary>
public sealed record NavPath((float X, float Y, float Z)[] Points, int?[] Links)
{
    public bool IsEmpty => Points.Length == 0;
}

/// <summary>A navigation mesh built from walkable triangles (Y up); headless.</summary>
public sealed unsafe class NavMesh : SafeHandle
{
    private NavMesh(nint raw) : base(0, true) => SetHandle(raw);
    internal nint Raw => handle;
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.NavMeshDestroy(handle);
        return true;
    }

    /// <summary>positions = xyz per vertex; triangles steeper than maxSlopeDegrees (&lt;= 0 → 45) are not walkable. Null on invalid input.</summary>
    public static NavMesh? Build(ReadOnlySpan<float> positions, ReadOnlySpan<uint> indices, float maxSlopeDegrees = 0)
    {
        if (positions.Length % 3 != 0) throw new ArgumentException("xyz per vertex expected", nameof(positions));
        fixed (float* p = positions)
        fixed (uint* i = indices)
        {
            nint raw = Native.NavMeshBuild(p, (nuint)(positions.Length / 3), i, (nuint)indices.Length, maxSlopeDegrees);
            return raw == 0 ? null : new NavMesh(raw);
        }
    }
    public int TriangleCount => Native.NavMeshTriangleCount(handle);
    /// <summary>Connected walkable areas.</summary>
    public int RegionCount => Native.NavMeshRegionCount(handle);

    /// <summary>Off-mesh link (jump, ladder, teleport); cost null = straight-line distance. Returns its index, or null
    /// when an end is farther than maxSnapDistance from the mesh.</summary>
    public int? AddLink((float X, float Y, float Z) start, (float X, float Y, float Z) end, bool bidirectional, float? cost,
                        uint userId, float maxSnapDistance)
    {
        float* a = stackalloc float[3] { start.X, start.Y, start.Z };
        float* b = stackalloc float[3] { end.X, end.Y, end.Z };
        int i = Native.NavMeshAddLink(handle, a, b, bidirectional, cost ?? -1f, userId, maxSnapDistance);
        return i < 0 ? null : i;
    }

    /// <summary>Path start → end (empty when there is none).</summary>
    public NavPath FindPath((float X, float Y, float Z) start, (float X, float Y, float Z) end, NavQueryOptions? options = null)
    {
        float* a = stackalloc float[3] { start.X, start.Y, start.Z };
        float* b = stackalloc float[3] { end.X, end.Y, end.Z };
        NativeNavQueryOptions o = (options ?? NavQueryOptions.Default).ToNative();
        int capacity = 64;
        while (true)
        {
            var points = new float[capacity * 3];
            var links = new int[capacity];
            int n;
            fixed (float* p = points)
            fixed (int* l = links)
                n = Native.NavMeshFindPath(handle, a, b, &o, p, l, (nuint)capacity);
            if (n < 0) throw new MgeException(n, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
            if (n <= capacity)
            {
                var pts = new (float, float, float)[n];
                var lks = new int?[n];
                for (int i = 0; i < n; ++i)
                {
                    pts[i] = (points[i * 3], points[i * 3 + 1], points[i * 3 + 2]);
                    lks[i] = links[i] < 0 ? null : links[i];
                }
                return new NavPath(pts, lks);
            }
            capacity = n;
        }
    }

    /// <summary>Straight line over the surface: the fraction and position where it leaves the mesh, or null when clear.</summary>
    public (float Fraction, (float X, float Y, float Z) Position)? Raycast((float X, float Y, float Z) start, (float X, float Y, float Z) end,
                                                                          float maxSnapDistance)
    {
        float* a = stackalloc float[3] { start.X, start.Y, start.Z };
        float* b = stackalloc float[3] { end.X, end.Y, end.Z };
        float* pos = stackalloc float[3];
        float fraction;
        if (!Native.NavMeshRaycast(handle, a, b, maxSnapDistance, &fraction, pos)) return null;
        return (fraction, (pos[0], pos[1], pos[2]));
    }

    /// <summary>Closest walkable point within maxDistance.</summary>
    public (float X, float Y, float Z)? FindNearest((float X, float Y, float Z) point, float maxDistance)
    {
        float* p = stackalloc float[3] { point.X, point.Y, point.Z };
        float* o = stackalloc float[3];
        return Native.NavMeshFindNearest(handle, p, maxDistance, o) ? (o[0], o[1], o[2]) : null;
    }
}

public static class GridPath
{
    /// <summary>A* on a grid of costs (row-major costs[y * width + x]; &lt;= 0 blocked, else the cost of entering the cell).
    /// Returns the cells from start to goal, both included (empty when there is no path).</summary>
    public static unsafe (int X, int Y)[] Find(int width, int height, ReadOnlySpan<float> costs, (int X, int Y) start, (int X, int Y) goal,
                                               GridPathOptions? options = null)
    {
        if (width <= 0 || height <= 0 || costs.Length != (long)width * height)
            throw new ArgumentException("costs must hold width * height values", nameof(costs));
        NativeGridPathOptions o = (options ?? GridPathOptions.Default).ToNative();
        int capacity = 256;
        while (true)
        {
            var cells = new int[capacity * 2];
            int n;
            fixed (float* c = costs)
            fixed (int* p = cells)
                n = Native.GridFindPath(width, height, c, start.X, start.Y, goal.X, goal.Y, &o, p, (nuint)capacity);
            if (n < 0) throw new MgeException(n, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
            if (n <= capacity)
            {
                var result = new (int, int)[n];
                for (int i = 0; i < n; ++i) result[i] = (cells[i * 2], cells[i * 2 + 1]);
                return result;
            }
            capacity = n;
        }
    }
}

/// <summary>A flow field towards the nearest goal on a cost grid (same rules as GridPath.Find); headless.</summary>
public sealed unsafe class FlowField : SafeHandle
{
    private FlowField(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.FlowFieldDestroy(handle);
        return true;
    }

    /// <summary>Throws MgeException when no goal is usable.</summary>
    public static FlowField Build(int width, int height, ReadOnlySpan<float> costs, ReadOnlySpan<(int X, int Y)> goals,
                                  GridPathOptions? options = null)
    {
        if (width <= 0 || height <= 0 || costs.Length != (long)width * height)
            throw new ArgumentException("costs must hold width * height values", nameof(costs));
        var flat = new int[goals.Length * 2];
        for (int i = 0; i < goals.Length; ++i) (flat[i * 2], flat[i * 2 + 1]) = goals[i];
        NativeGridPathOptions o = (options ?? GridPathOptions.Default).ToNative();
        nint raw;
        fixed (float* c = costs)
        fixed (int* g = flat)
            raw = Native.FlowFieldBuild(width, height, c, g, (nuint)goals.Length, &o);
        return raw != 0 ? new FlowField(raw) : throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
    }

    /// <summary>Path cost to the nearest goal; infinity when blocked, outside or cut off.</summary>
    public float Distance(int x, int y) => Native.FlowFieldDistance(handle, x, y);
    /// <summary>The next cell towards the goal; null at a goal or when unreachable.</summary>
    public (int X, int Y)? Next(int x, int y)
    {
        int nx, ny;
        return Native.FlowFieldNext(handle, x, y, &nx, &ny) ? (nx, ny) : null;
    }
    /// <summary>Unit direction towards the goal at a cell; (0, 0) when unreachable.</summary>
    public (float X, float Y) Direction(int x, int y)
    {
        float dx, dy;
        Native.FlowFieldDirection(handle, x, y, &dx, &dy);
        return (dx, dy);
    }
    /// <summary>Smooth direction at a position in cell units.</summary>
    public (float X, float Y) Sample(float x, float y)
    {
        float dx, dy;
        Native.FlowFieldSample(handle, x, y, &dx, &dy);
        return (dx, dy);
    }
}

/// <summary>Receives an event's type and payload (valid only during the call).</summary>
public delegate void EventListener(uint type, ReadOnlySpan<byte> payload);

public readonly record struct TweenId(uint Value);
public readonly record struct Subscription(ulong Value);

/// <summary>A value animated from From to To (App.Tween).</summary>
public record struct Tween(float From, float To, float Duration)
{
    public float Delay;
    public Ease Ease;
    /// <summary>1 = once, -1 = forever.</summary>
    public int Plays = 1;
    /// <summary>Every other play runs backwards.</summary>
    public bool Yoyo;
    /// <summary>Keeps running with a time scale of 0 (menus).</summary>
    public bool Unscaled;
}

internal sealed record TweenCallbacks(Action<float> OnUpdate, Action? OnComplete);
internal sealed record EventCallback(EventListener Handler);

/// <summary>Delegates handed to the C API by key, kept on the main thread until they end or the app shuts down.</summary>
internal static unsafe class AppCallbacksStore
{
    private static int s_next;
    private static readonly Dictionary<int, object> s_callbacks = new();
    private static readonly Dictionary<uint, int> s_tweens = new();
    private static readonly Dictionary<ulong, int> s_subscriptions = new();
    private static Exception? s_error;

    public static int Add(object callback)
    {
        int key = ++s_next;
        s_callbacks[key] = callback;
        return key;
    }
    public static void Remove(int key) => s_callbacks.Remove(key);
    public static object? Get(int key) => s_callbacks.GetValueOrDefault(key);
    public static void TrackTween(uint id, int key) => s_tweens[id] = key;
    public static void UntrackTween(uint id)
    {
        if (s_tweens.Remove(id, out int key)) Remove(key);
    }
    public static void TrackSubscription(ulong sub, int key) => s_subscriptions[sub] = key;
    public static void UntrackSubscription(ulong sub)
    {
        if (s_subscriptions.Remove(sub, out int key)) Remove(key);
    }
    /// <summary>Drops every delegate; returns the first exception one threw.</summary>
    public static Exception? Reset()
    {
        s_callbacks.Clear();
        s_tweens.Clear();
        s_subscriptions.Clear();
        var error = s_error;
        s_error = null;
        return error;
    }

    internal static void Guard(Action action)
    {
        try
        {
            action();
        }
        catch (Exception e)
        {
            s_error ??= e; // Exceptions can't cross into native code
        }
    }

    [UnmanagedCallersOnly]
    public static void TweenUpdate(float value, nint user)
    {
        if (s_callbacks.TryGetValue((int)user, out var c) && c is TweenCallbacks t) Guard(() => t.OnUpdate(value));
    }

    [UnmanagedCallersOnly]
    public static void TweenComplete(nint user)
    {
        int key = (int)user;
        if (s_callbacks.TryGetValue(key, out var c) && c is TweenCallbacks { OnComplete: { } done }) Guard(done);
        // The tween is over: release its delegates
        foreach (var (id, k) in s_tweens)
            if (k == key)
            {
                s_tweens.Remove(id);
                break;
            }
        Remove(key);
    }

    [UnmanagedCallersOnly]
    public static void Event(uint type, void* payload, nuint size, nint user)
    {
        if (!s_callbacks.TryGetValue((int)user, out var c) || c is not EventCallback e) return;
        try
        {
            e.Handler(type, payload == null ? ReadOnlySpan<byte>.Empty : new ReadOnlySpan<byte>(payload, (int)size));
        }
        catch (Exception ex)
        {
            s_error ??= ex;
        }
    }

    // Sequence steps: user = a GCHandle owned by the live Sequence
    [UnmanagedCallersOnly]
    public static void SequenceCall(nint user) => Guard((Action)GCHandle.FromIntPtr(user).Target!);

    [UnmanagedCallersOnly]
    public static void SequenceDuring(float t, nint user)
    {
        var f = (Action<float>)GCHandle.FromIntPtr(user).Target!;
        Guard(() => f(t));
    }

    [UnmanagedCallersOnly]
    public static byte SequenceUntil(nint user)
    {
        var f = (Func<bool>)GCHandle.FromIntPtr(user).Target!;
        try
        {
            return (byte)(f() ? 1 : 0);
        }
        catch (Exception e)
        {
            s_error ??= e;
            return 1;
        }
    }
}

/// <summary>Steps run one after another on the app clock once played; owns its delegates. Inert after the app shuts down.</summary>
public sealed unsafe class Sequence : SafeHandle
{
    private readonly List<GCHandle> _steps = new();

    public Sequence(App app) : base(0, true) => SetHandle(Native.SequenceCreate(app.Raw));
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.SequenceDestroy(handle); // Stops the calls before the delegates are freed
        foreach (var h in _steps) h.Free();
        _steps.Clear();
        return true;
    }
    private nint Keep(object f)
    {
        var h = GCHandle.Alloc(f);
        _steps.Add(h);
        return GCHandle.ToIntPtr(h);
    }

    public Sequence Wait(float seconds)
    {
        Native.SequenceWait(handle, seconds);
        return this;
    }
    public Sequence Call(Action f)
    {
        Native.SequenceCall(handle, &AppCallbacksStore.SequenceCall, Keep(f));
        return this;
    }
    /// <summary>f(t) every frame for seconds, t from 0 to 1 (exactly 1 on the last call).</summary>
    public Sequence During(float seconds, Action<float> f)
    {
        Native.SequenceDuring(handle, seconds, &AppCallbacksStore.SequenceDuring, Keep(f));
        return this;
    }
    /// <summary>Waits until condition() returns true.</summary>
    public Sequence WaitUntil(Func<bool> condition)
    {
        Native.SequenceWaitUntil(handle, &AppCallbacksStore.SequenceUntil, Keep(condition));
        return this;
    }
    public Sequence SetLoop(bool loop)
    {
        Native.SequenceSetLoop(handle, loop);
        return this;
    }
    /// <summary>Starts (or restarts) from the first step.</summary>
    public void Play() => Native.SequencePlay(handle);
    public void Stop() => Native.SequenceStop(handle);
    public bool Finished => Native.SequenceFinished(handle);
}

/// <summary>Field types for App.AddComponentField. Entity fields are remapped when a scene loads.</summary>
public enum FieldType { Bool = 0, I32, U32, I64, F32, F64, Vec2, Vec3, Vec4, Quat, Entity }

/// <summary>When a system runs: every fixed step, every frame before rendering, or while rendering.</summary>
public enum SystemPhase { Fixed = 0, Update = 1, Render = 2 }
