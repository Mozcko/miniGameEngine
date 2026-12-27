// Characters that act (#541-#544): overlays, gestures, faces and mouths, over the animation of a glTF model.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>How a clip goes over what is below. Replace: instead of it, as much as the weight says. Additive: on top, what it
/// changes from its first frame; AdditiveFromRest: from the rest pose of the skeleton.</summary>
public enum LayerBlend { Replace = 0, Additive = 1, AdditiveFromRest = 2 }

/// <summary>A moment of a VisemeTrack. Viseme: "sil", "PP", "aa"...</summary>
public readonly record struct VisemeKey(float Time, string Viseme, float Weight);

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
public readonly record struct Actor(App App, Entity Entity)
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
