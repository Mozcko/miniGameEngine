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

/// <summary>The running application (valid inside the game callbacks only).</summary>
public sealed unsafe class App
{
    private nint _raw;
    private App(nint raw) => _raw = raw;
    public nint Raw => _raw;

    static App()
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

    private static MgeException LastError(int code) =>
        new(code, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");

    private static void Check(int result)
    {
        if (result != 0) throw LastError(result);
    }

    public void RequestStop() => Native.RequestStop(Live);
    public float Delta => Native.TimeDelta(Live);

    // ---- Input ----
    public void BindAction(string action, string key) => Check(Native.BindAction(Live, action, key));
    public void BindAxis(string axis, string negativeKey, string positiveKey) => Check(Native.BindAxis(Live, axis, negativeKey, positiveKey));
    public bool ActionPressed(string action) => Native.ActionPressed(Live, action);
    public bool ActionDown(string action) => Native.ActionDown(Live, action);
    public float Axis(string axis) => Native.Axis(Live, axis);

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
        if (Native.TransformGet(Live, e.Value, &n) != 0) return null;
        return new Transform
        {
            Position = (n.Position[0], n.Position[1], n.Position[2]),
            Rotation = (n.Rotation[0], n.Rotation[1], n.Rotation[2], n.Rotation[3]),
            Scale = (n.Scale[0], n.Scale[1], n.Scale[2]),
        };
    }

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

    // ---- Audio ----
    public void Play(Sound sound, float gain = 1f, float pan = 0f) => Native.AudioPlay(Live, sound.Handle, gain, pan);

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

    public static Mesh? Cube(App app, float size) => Wrap(Native.MeshCreateCube(app.Raw, size));
    public static Mesh? Sphere(App app, float radius, int rings = 16, int sectors = 24) =>
        Wrap(Native.MeshCreateSphere(app.Raw, radius, rings, sectors));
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
