// Characters that act (#541-#545): overlays, gestures, faces and mouths, over the animation of a glTF model.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>How a clip goes over what is below. Replace: instead of it, as much as the weight says. Additive: on top, what it
/// changes from its first frame; AdditiveFromRest: from the rest pose of the skeleton.</summary>
public enum LayerBlend { Replace = 0, Additive = 1, AdditiveFromRest = 2 }

/// <summary>A moment of a VisemeTrack. Viseme: "sil", "PP", "aa"...</summary>
public readonly record struct VisemeKey(float Time, string Viseme, float Weight);

/// <summary>Where the head and the eyes of a character want to be, in degrees to its left and up. Weight: how much of the head's;
/// 0: it does what the animation says.</summary>
public readonly record struct AttentionGaze((float Left, float Up) Head, (float Left, float Up) Eyes, float Weight);

/// <summary>How a character looks at things. Angles in degrees: to the sides, and up or down.</summary>
public record struct AttentionSettings
{
    /// <summary>From the origin of the character; where others look at, too.</summary>
    public (float X, float Y, float Z) Eyes;
    /// <summary>Beyond, it doesn't look.</summary>
    public (float Sides, float Up) Reach;
    public (float Sides, float Up) EyesLimit;
    /// <summary>To get there, more or less.</summary>
    public float HeadSeconds, EyesSeconds;
    /// <summary>Of all of it: 0 to 1.</summary>
    public float Strength;
}

/// <summary>How hair or cloth moves; see Actor.AddSpring.</summary>
public record struct SpringChain
{
    /// <summary>Swings per second: less is softer, and comes later.</summary>
    public float Stiffness;
    /// <summary>0: it goes on swinging; 1: it goes back without that.</summary>
    public float Damping;
    /// <summary>Of 9.81. The pose in the file of the model is how it hangs.</summary>
    public float Gravity;
    /// <summary>How much it is held back when the character runs, and moved by the wind.</summary>
    public float Air;
    /// <summary>Against the colliders, in units of the model.</summary>
    public float Radius;
    /// <summary>Of each joint, from where the animation has it.</summary>
    public float MaxDegrees;

    public SpringChain()
    {
        Native.SpringChainDefault(out var c);
        (Stiffness, Damping, Gravity, Air, Radius, MaxDegrees) = (c.Stiffness, c.Damping, c.Gravity, c.Air, c.Radius, c.MaxDegrees);
    }
    internal readonly unsafe Native.SpringChainData Data => new()
    {
        StructSize = (nuint)sizeof(Native.SpringChainData),
        Stiffness = Stiffness,
        Damping = Damping,
        Gravity = Gravity,
        Air = Air,
        Radius = Radius,
        MaxDegrees = MaxDegrees,
    };
}

/// <summary>What a mouth does during a voice, released by Dispose (or the finalizer); the mouths that say it go on.</summary>
public sealed class VisemeTrack : SafeHandle
{
    private VisemeTrack(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.VisemeTrackDestroy(handle);
        return true;
    }
    private static VisemeTrack Wrap(nint raw) => raw == 0 ? throw App.LastError(-1) : new VisemeTrack(raw);

    /// <summary>Made with `mge lipsync voice.ogg`, Rhubarb or Amazon Polly. Relative to the asset root, also in packs.</summary>
    public static VisemeTrack Load(string path) => Wrap(Native.VisemeTrackLoad(path));
    /// <summary>The same from its text.</summary>
    public static VisemeTrack Parse(string text) => Wrap(Native.VisemeTrackParse(text));
    /// <summary>Guessed from what is said, in English ("en") or Spanish ("es"). seconds 0: as long as it takes to say it.</summary>
    public static VisemeTrack FromText(string text, float seconds = 0, string language = "en") =>
        Wrap(Native.VisemeTrackFromText(text, seconds, language));

    public float Duration => Native.VisemeTrackDuration(handle);
    public VisemeKey[] Keys
    {
        get
        {
            var keys = new VisemeKey[Native.VisemeTrackKeyCount(handle)];
            for (var i = 0; i < keys.Length; i++)
            {
                var name = Marshal.PtrToStringUTF8(Native.VisemeTrackKey(handle, i, out var time, out var weight)) ?? "";
                keys[i] = new VisemeKey(time, name, weight);
            }
            return keys;
        }
    }
}

/// <summary>A character: the root of a model instance, or any entity above its skinned and morphed nodes. It holds nothing, so
/// make it whenever it is needed. What fails throws MgeException.</summary>
public readonly partial record struct Actor(App App, Entity Entity)
{
    private nint Raw => App.Raw;
    private ulong Id => Entity.Value;

    /// <summary>The Overlay calls stay until this one: each frame, clear and say again where each clip is.</summary>
    public void ClearOverlay() => Native.OverlayClear(Raw, Id);
    /// <summary>A clip over the animation, now at `time` seconds. joint: only this one and those below; null: all.</summary>
    public void OverlayClip(string clip, float time, bool loop = true, float weight = 1, string? joint = null,
        LayerBlend blend = LayerBlend.Replace) =>
        App.Check(Native.OverlayPlay(Raw, Id, clip, time, loop, weight, joint, (int)blend));
    public void OverlayMorph(string target, float value, float weight = 1) =>
        App.Check(Native.OverlaySetMorph(Raw, Id, target, value, weight));
    /// <summary>Turns a joint a little more, in degrees around the axes of the character: X nods, Y turns, Z tilts.</summary>
    public unsafe void OverlayTurn(string joint, (float X, float Y, float Z) degrees)
    {
        var d = stackalloc float[] { degrees.X, degrees.Y, degrees.Z };
        App.Check(Native.OverlayTurnJoint(Raw, Id, joint, d));
    }

    /// <summary>Adds the gestures of a .gestures.json, relative to the asset root, also in packs.</summary>
    public void LoadGestures(string path) => App.Check(Native.GesturesLoad(Raw, Id, path));
    /// <summary>The same from its text.</summary>
    public void ParseGestures(string json) => App.Check(Native.GesturesParse(Raw, Id, json));
    /// <summary>For any skeleton: "nod", "shake" and "tilt" with the head, "shrug" with the shoulders.</summary>
    public void BasicGestures(string head, string? shoulderLeft = null, string? shoulderRight = null) =>
        App.Check(Native.GesturesBasic(Raw, Id, head, shoulderLeft, shoulderRight));
    /// <summary>A short movement over whatever it is doing. from: seconds of it that have passed.</summary>
    public void Gesture(string name, float weight = 1, float from = 0) =>
        App.Check(Native.GesturePlay(Raw, Id, name, weight, from));
    /// <summary>null: all of them.</summary>
    public void StopGesture(string? name = null) => Native.GestureStop(Raw, Id, name);
    /// <summary>null: any of them.</summary>
    public bool IsGesturing(string? name = null) => Native.GesturePlaying(Raw, Id, name);

    /// <summary>What its face has, and the shapes of its mouth: a .face.json, relative to the asset root, also in packs.</summary>
    public void LoadFace(string path) => App.Check(Native.FaceLoad(Raw, Id, path));
    /// <summary>The same from its text.</summary>
    public void ParseFace(string json) => App.Check(Native.FaceParse(Raw, Id, json));
    /// <summary>From its morph targets, with the names of ARKit or Oculus.</summary>
    public void FaceFromModel() => App.Check(Native.FaceFromModel(Raw, Id));
    /// <summary>Goes there from what it feels now. null: no emotion.</summary>
    public void Feel(string? emotion, float intensity = 1, float seconds = 0.35f) =>
        App.Check(Native.FaceFeel(Raw, Id, emotion, intensity, seconds));
    /// <summary>How much of it, now.</summary>
    public float Emotion(string name) => Native.FaceEmotion(Raw, Id, name);
    public void Blink() => Native.FaceBlink(Raw, Id);
    /// <summary>1: closed.</summary>
    public float Lids => Native.FaceLids(Raw, Id);
    /// <summary>The eyes, in degrees.</summary>
    public void Look(float left, float up) => Native.FaceLook(Raw, Id, left, up);
    /// <summary>Blinks and small jumps of the eyes: seconds between them, more or less; 0: none. seed: 0 = another one for each
    /// character. After giving it a face.</summary>
    public void SetIdleFace(float blinkEvery = 3.8f, float glanceEvery = 1.1f, float glanceDegrees = 2.5f, uint seed = 0) =>
        Native.FaceSetIdle(Raw, Id, blinkEvery, glanceEvery, glanceDegrees, seed);

    /// <summary>It can look at things: the eyes first, then the head, and the back a little. head: the joint; null: the one whose
    /// name ends in "head", and if there is none only the eyes look.</summary>
    public void SetAttention(string? head = null) => App.Check(Native.AttentionSetup(Raw, Id, head));
    /// <summary>It looks at the target with the highest priority that it can see without turning around. name: who wants it; each
    /// one has one target, so call it again to change it. In the eyes of the target, if it has an attention, too, or at `point` from
    /// it, in its axes. weight 0.5: only halfway there.</summary>
    public void LookAt(string name, Entity target, (float X, float Y, float Z)? point = null, float priority = 0, float weight = 1) =>
        LookAt(name, target.Value, point, priority, weight);
    /// <summary>The same, at a point in the world.</summary>
    public void LookAt(string name, (float X, float Y, float Z) point, float priority = 0, float weight = 1) =>
        LookAt(name, ulong.MaxValue, point, priority, weight);
    private unsafe void LookAt(string name, ulong target, (float X, float Y, float Z)? point, float priority, float weight)
    {
        var (x, y, z) = point ?? default;
        var p = stackalloc float[] { x, y, z };
        App.Check(Native.AttentionLook(Raw, Id, name, target, point is null ? null : p, priority, weight));
    }
    /// <summary>Forgets that target; null: all of them.</summary>
    public void LookAway(string? name = null) => Native.AttentionForget(Raw, Id, name);
    /// <summary>The name of the one that it looks at now, or null.</summary>
    public string? AttentionTarget => Marshal.PtrToStringUTF8(Native.AttentionTarget(Raw, Id));
    /// <summary>Where the head and the eyes want to be now.</summary>
    public unsafe AttentionGaze AttentionGaze
    {
        get
        {
            var head = stackalloc float[2];
            var eyes = stackalloc float[2];
            var weight = Native.AttentionGaze(Raw, Id, head, eyes);
            return new AttentionGaze((head[0], head[1]), (eyes[0], eyes[1]), weight);
        }
    }
    /// <summary>How much a joint turns: its share of what is left to turn, against those after it, and its limit in degrees to the
    /// sides, and up or down. share 0: it doesn't.</summary>
    public void SetAttentionJoint(string joint, float share, float sides, float up) =>
        App.Check(Native.AttentionSetJoint(Raw, Id, joint, share, sides, up));
    /// <summary>A copy: change it and give it to SetAttentionSettings. Throws before SetAttention or LookAt.</summary>
    public unsafe AttentionSettings AttentionSettings
    {
        get
        {
            var s = new Native.AttentionSettingsData { StructSize = (nuint)sizeof(Native.AttentionSettingsData) };
            App.Check(Native.AttentionGetSettings(Raw, Id, ref s));
            return new AttentionSettings
            {
                Eyes = (s.Eyes[0], s.Eyes[1], s.Eyes[2]),
                Reach = (s.Reach[0], s.Reach[1]),
                EyesLimit = (s.EyesLimit[0], s.EyesLimit[1]),
                HeadSeconds = s.HeadSeconds,
                EyesSeconds = s.EyesSeconds,
                Strength = s.Strength,
            };
        }
    }
    public unsafe void SetAttentionSettings(AttentionSettings settings)
    {
        var s = new Native.AttentionSettingsData
        {
            StructSize = (nuint)sizeof(Native.AttentionSettingsData),
            HeadSeconds = settings.HeadSeconds,
            EyesSeconds = settings.EyesSeconds,
            Strength = settings.Strength,
        };
        (s.Eyes[0], s.Eyes[1], s.Eyes[2]) = settings.Eyes;
        (s.Reach[0], s.Reach[1]) = settings.Reach;
        (s.EyesLimit[0], s.EyesLimit[1]) = settings.EyesLimit;
        App.Check(Native.AttentionSetSettings(Raw, Id, in s));
    }

    /// <summary>This joint and all those below it move by themselves: hair, tails, ears, skirts. Again: changes it. chain null: the
    /// default.</summary>
    public void AddSpring(string joint, SpringChain? chain = null) =>
        App.Check(Native.SpringsAddChain(Raw, Id, joint, (chain ?? new SpringChain()).Data));
    /// <summary>One for each of the highest joints whose names have this in them, such as "hair". Returns how many.</summary>
    public int AddSprings(string name, SpringChain? chain = null) =>
        Native.SpringsAddChains(Raw, Id, name, (chain ?? new SpringChain()).Data);
    /// <summary>A part of the body that they don't go through: a sphere at a, or a capsule from a to b, in the axes of the joint
    /// (null: of the model).</summary>
    public unsafe void AddSpringCollider((float X, float Y, float Z) a, float radius, (float X, float Y, float Z)? b = null, string? joint = null)
    {
        var (x, y, z) = b ?? a;
        var from = stackalloc float[] { a.X, a.Y, a.Z };
        var to = stackalloc float[] { x, y, z };
        App.Check(Native.SpringsAddCollider(Raw, Id, joint, from, to, radius));
    }
    /// <summary>The same from a joint to another, such as "neck" and "head".</summary>
    public void AddSpringCollider(string from, string to, float radius) =>
        App.Check(Native.SpringsAddBoneCollider(Raw, Id, from, to, radius));
    /// <summary>wind: metres per second, in the world. strength 0: what the animation says. Throws without springs.</summary>
    public unsafe void SetSprings((float X, float Y, float Z) wind = default, float strength = 1)
    {
        var w = stackalloc float[] { wind.X, wind.Y, wind.Z };
        App.Check(Native.SpringsSet(Raw, Id, w, strength));
    }
    /// <summary>Again from the animation: at a cut.</summary>
    public void ResetSprings() => Native.SpringsReset(Raw, Id);
    /// <summary>No springs anymore.</summary>
    public void ClearSprings() => Native.SpringsClear(Raw, Id);
    /// <summary>Where a joint is in the world, as it was last drawn: for what it holds. null: it has no such joint, or hasn't moved
    /// yet.</summary>
    public unsafe Transform? Joint(string name)
    {
        NativeTransform n;
        return Native.ModelJoint(Raw, Id, name, &n) ? App.From(n) : null;
    }

    /// <summary>Moves the mouth. offset: seconds of it that have passed.</summary>
    public void Speak(VisemeTrack track, float offset = 0)
    {
        App.Check(Native.LipSyncSpeak(Raw, Id, track.Raw, offset));
        GC.KeepAlive(track);
    }
    /// <summary>Each frame, with the time of the audio, so that they don't drift apart.</summary>
    public void FollowVoice(float seconds) => Native.LipSyncFollow(Raw, Id, seconds);
    /// <summary>Without a track: the mouth opens with the loudness of the voice, 0 to 1. Each frame.</summary>
    public void VoiceLevel(float level) => Native.LipSyncSetLevel(Raw, Id, level);
    public void StopSpeaking() => Native.LipSyncStop(Raw, Id);
    public bool IsSpeaking => Native.LipSyncSpeaking(Raw, Id);
    /// <summary>How much of a viseme ("PP", "aa"...), now.</summary>
    public float Viseme(string name) => Native.LipSyncViseme(Raw, Id, name);
}
