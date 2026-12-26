// 2D characters on skeletons, made in DragonBones (#534). Pixels with y down, angles in radians, clockwise.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>The file: bones, pictures, meshes, skins and clips. One for all who look like it; each of them is a
/// RigPlayer.</summary>
public sealed class Rig : SafeHandle
{
    private Rig(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.RigDestroy(handle);
        return true;
    }

    /// <summary>hero_ske.json, with hero_tex.json next to it. Relative to the asset root, also in packs. armature: which
    /// one of the file; null: the first. Throws if it can't be read.</summary>
    public static Rig Load(string path, string? armature = null) => Wrap(Native.RigLoad(path, armature));
    /// <summary>The two files as text; atlas can be inside the first one.</summary>
    public static Rig Parse(string skeleton, string? atlas = null, string? armature = null) =>
        Wrap(Native.RigParse(skeleton, atlas, armature));
    private static Rig Wrap(nint raw) => raw == 0 ? throw App.LastError(-1) : new Rig(raw);

    /// <summary>The path of its picture; empty without one.</summary>
    public string Texture => Marshal.PtrToStringUTF8(Native.RigTexture(handle)) ?? "";
    /// <summary>Names and seconds.</summary>
    public (string Name, float Duration)[] Clips
    {
        get
        {
            var clips = new (string, float)[Native.RigClipCount(handle)];
            for (var i = 0; i < clips.Length; i++)
                clips[i] = (Marshal.PtrToStringUTF8(Native.RigClipName(handle, i)) ?? "", Native.RigClipDuration(handle, i));
            return clips;
        }
    }
    public string[] Skins
    {
        get
        {
            var skins = new string[Native.RigSkinCount(handle)];
            for (var i = 0; i < skins.Length; i++) skins[i] = Marshal.PtrToStringUTF8(Native.RigSkinName(handle, i)) ?? "";
            return skins;
        }
    }
}

/// <summary>For RigPlayer.SetGoal: a head that looks, an arm that reaches. Start from Default.</summary>
public record struct RigGoal
{
    /// <summary>In the rig's space: RigPlace.ToLocal.</summary>
    public (float X, float Y) Target;
    /// <summary>The parent turns too, so that the tip gets there: an arm, a leg.</summary>
    public bool TwoBones;
    /// <summary>Which way that elbow or knee goes.</summary>
    public bool BendPositive;
    /// <summary>0..1.</summary>
    public float Weight;
    /// <summary>Without TwoBones: what looks there, as an angle from the bone.</summary>
    public float Facing;
    /// <summary>...and how far it may turn from where the clips have it.</summary>
    public float MaxTurn;

    public static unsafe RigGoal Default
    {
        get
        {
            NativeRigGoal n;
            Native.RigGoalDefault(&n);
            return new RigGoal { BendPositive = n.BendPositive != 0, Weight = n.Weight, Facing = n.Facing, MaxTurn = n.MaxTurn };
        }
    }
    internal readonly unsafe NativeRigGoal ToNative()
    {
        NativeRigGoal n;
        Native.RigGoalDefault(&n);
        n.Target[0] = Target.X; n.Target[1] = Target.Y;
        n.TwoBones = TwoBones ? (byte)1 : (byte)0;
        n.BendPositive = BendPositive ? (byte)1 : (byte)0;
        n.Weight = Weight;
        n.Facing = Facing;
        n.MaxTurn = MaxTurn;
        return n;
    }
}

/// <summary>Where a rig is drawn, and how. Start from Default.</summary>
public record struct RigPlace
{
    /// <summary>Of the rig's origin, in logical pixels.</summary>
    public (float X, float Y) Position;
    public float Rotation;
    /// <summary>-1, 1 looks the other way.</summary>
    public (float X, float Y) Scale;
    public (float R, float G, float B, float A) Tint;
    /// <summary>Pixel art.</summary>
    public bool Nearest;
    /// <summary>As in Sprite.</summary>
    public Texture? NormalMap;

    public static RigPlace Default => new() { Scale = (1, 1), Tint = (1, 1, 1, 1) };
    internal readonly unsafe NativeRigPlace ToNative()
    {
        NativeRigPlace n;
        Native.RigPlaceDefault(&n);
        n.Position[0] = Position.X; n.Position[1] = Position.Y;
        n.Rotation = Rotation;
        n.Scale[0] = Scale.X; n.Scale[1] = Scale.Y;
        n.Tint[0] = Tint.R; n.Tint[1] = Tint.G; n.Tint[2] = Tint.B; n.Tint[3] = Tint.A;
        n.Nearest = Nearest ? (byte)1 : (byte)0;
        n.NormalMap = NormalMap?.Handle ?? 0;
        return n;
    }
    /// <summary>From logical pixels to the rig's space.</summary>
    public readonly unsafe (float X, float Y) ToLocal(float x, float y)
    {
        var n = ToNative();
        Native.RigToLocal(&n, x, y, out var outX, out var outY);
        return (outX, outY);
    }
}

/// <summary>One character: its clips play in layers, each blending into the next. It keeps what it needs of the
/// rig.</summary>
public sealed unsafe class RigPlayer : SafeHandle
{
    /// <summary>Playing the default clip of the file, if any.</summary>
    public RigPlayer(Rig rig) : base(0, true) => SetHandle(Native.RigPlayerCreate(rig.Raw));
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.RigPlayerDestroy(handle);
        return true;
    }

    /// <summary>Each frame, with the time since the last one.</summary>
    public void Update(float dt) => Native.RigPlayerUpdate(handle, dt);
    /// <summary>One that is already playing goes on. layer: above 0, over what the lower ones do, only what the clip moves,
    /// until it ends. fade: seconds to blend in; below 0, what the clip says or 0.15. loop: null, what the clip says. joint:
    /// only it and those after it. Throws if the rig has no such clip or joint.</summary>
    public void Play(string clip, int layer = 0, float fade = -1, float speed = 1, bool? loop = null, string? joint = null,
        bool restart = false)
    {
        NativeRigPlay n;
        Native.RigPlayParamsDefault(&n);
        n.Layer = layer;
        n.Fade = fade;
        n.Speed = speed;
        n.Loop = loop is null ? -1 : loop.Value ? 1 : 0;
        n.Restart = restart ? (byte)1 : (byte)0;
        n.Joint = Marshal.StringToCoTaskMemUTF8(joint);
        try
        {
            App.Check(Native.RigPlayerPlay(handle, clip, &n));
        }
        finally
        {
            Marshal.FreeCoTaskMem(n.Joint);
        }
    }
    public void Stop(int layer = 0, float fade = 0.15f) => Native.RigPlayerStop(handle, layer, fade);
    public void SetSpeed(float speed, int layer = 0) => Native.RigPlayerSetSpeed(handle, speed, layer);
    public void SetTime(float seconds, int layer = 0) => Native.RigPlayerSetTime(handle, seconds, layer);
    /// <summary>The one that is playing, or null.</summary>
    public string? Clip(int layer = 0) => Marshal.PtrToStringUTF8(Native.RigPlayerClip(handle, layer));
    public float Time(int layer = 0) => Native.RigPlayerTime(handle, layer);
    /// <summary>A one-shot clip at its end, or no clip.</summary>
    public bool Finished(int layer = 0) => Native.RigPlayerFinished(handle, layer);
    /// <summary>Seen from the next Update on.</summary>
    public void SetSkin(string skin) => App.Check(Native.RigPlayerSetSkin(handle, skin));
    /// <summary>Any piece of the rig instead of what the clips show there; "": nothing, null: what the clips show
    /// again.</summary>
    public void SetPiece(string slot, string? piece) => App.Check(Native.RigPlayerSetPiece(handle, slot, piece));
    /// <summary>On top of the clips' colour (multiplied).</summary>
    public void SetColor(string slot, (float R, float G, float B, float A) color)
    {
        float* c = stackalloc float[4] { color.R, color.G, color.B, color.A };
        App.Check(Native.RigPlayerSetColor(handle, slot, c));
    }
    /// <summary>The joint turns to a point in every Update, after the clips. null: no more.</summary>
    public void SetGoal(string joint, RigGoal? goal)
    {
        if (goal is null)
        {
            App.Check(Native.RigPlayerSetGoal(handle, joint, null));
            return;
        }
        var n = goal.Value.ToNative();
        App.Check(Native.RigPlayerSetGoal(handle, joint, &n));
    }
    /// <summary>Markers that the clips passed in the last Update.</summary>
    public string[] Events
    {
        get
        {
            var events = new string[Native.RigPlayerEventCount(handle)];
            for (var i = 0; i < events.Length; i++) events[i] = Marshal.PtrToStringUTF8(Native.RigPlayerEvent(handle, i)) ?? "";
            return events;
        }
    }
    public bool Fired(string name) => Native.RigPlayerFired(handle, name);
    /// <summary>Where a joint and the far end of its bone are, for what it holds; without place, in the rig's space. null:
    /// there is no such joint.</summary>
    public ((float X, float Y) Position, (float X, float Y) Tip)? Joint(string joint, RigPlace? place = null)
    {
        var n = (place ?? RigPlace.Default).ToNative();
        float* at = stackalloc float[2];
        float* tip = stackalloc float[2];
        if (!Native.RigPlayerJoint(handle, joint, &n, at, tip)) return null;
        return ((at[0], at[1]), (tip[0], tip[1]));
    }
}
