// C declarations of overlays, gestures, faces and mouths (#541-#545); see Acting.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_overlay_clear")] public static partial void OverlayClear(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_overlay_play", StringMarshalling = StringMarshalling.Utf8)] public static partial int OverlayPlay(nint app, ulong entity, string clip, float time, [MarshalAs(UnmanagedType.U1)] bool loop, float weight, string? joint, int blend);
    [LibraryImport(Library, EntryPoint = "mge_overlay_set_morph", StringMarshalling = StringMarshalling.Utf8)] public static partial int OverlaySetMorph(nint app, ulong entity, string target, float value, float weight);
    [LibraryImport(Library, EntryPoint = "mge_overlay_turn_joint", StringMarshalling = StringMarshalling.Utf8)] public static partial int OverlayTurnJoint(nint app, ulong entity, string joint, float* degrees);
    [LibraryImport(Library, EntryPoint = "mge_gestures_load", StringMarshalling = StringMarshalling.Utf8)] public static partial int GesturesLoad(nint app, ulong entity, string path);
    [LibraryImport(Library, EntryPoint = "mge_gestures_parse", StringMarshalling = StringMarshalling.Utf8)] public static partial int GesturesParse(nint app, ulong entity, string json);
    [LibraryImport(Library, EntryPoint = "mge_gestures_basic", StringMarshalling = StringMarshalling.Utf8)] public static partial int GesturesBasic(nint app, ulong entity, string head, string? shoulderLeft, string? shoulderRight);
    [LibraryImport(Library, EntryPoint = "mge_gesture_play", StringMarshalling = StringMarshalling.Utf8)] public static partial int GesturePlay(nint app, ulong entity, string name, float weight, float from);
    [LibraryImport(Library, EntryPoint = "mge_gesture_stop", StringMarshalling = StringMarshalling.Utf8)] public static partial void GestureStop(nint app, ulong entity, string? name);
    [LibraryImport(Library, EntryPoint = "mge_gesture_playing", StringMarshalling = StringMarshalling.Utf8)][return: MarshalAs(UnmanagedType.U1)] public static partial bool GesturePlaying(nint app, ulong entity, string? name);
    [LibraryImport(Library, EntryPoint = "mge_face_load", StringMarshalling = StringMarshalling.Utf8)] public static partial int FaceLoad(nint app, ulong entity, string path);
    [LibraryImport(Library, EntryPoint = "mge_face_parse", StringMarshalling = StringMarshalling.Utf8)] public static partial int FaceParse(nint app, ulong entity, string json);
    [LibraryImport(Library, EntryPoint = "mge_face_from_model")] public static partial int FaceFromModel(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_face_feel", StringMarshalling = StringMarshalling.Utf8)] public static partial int FaceFeel(nint app, ulong entity, string? emotion, float intensity, float seconds);
    [LibraryImport(Library, EntryPoint = "mge_face_emotion", StringMarshalling = StringMarshalling.Utf8)] public static partial float FaceEmotion(nint app, ulong entity, string emotion);
    [LibraryImport(Library, EntryPoint = "mge_face_blink")] public static partial void FaceBlink(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_face_lids")] public static partial float FaceLids(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_face_look")] public static partial void FaceLook(nint app, ulong entity, float left, float up);
    [LibraryImport(Library, EntryPoint = "mge_face_set_idle")] public static partial void FaceSetIdle(nint app, ulong entity, float blinkEvery, float glanceEvery, float glanceDegrees, uint seed);
    [StructLayout(LayoutKind.Sequential)]
    public struct AttentionSettingsData
    {
        public nuint StructSize;
        public fixed float Eyes[3];
        public fixed float Reach[2];
        public fixed float EyesLimit[2];
        public float HeadSeconds, EyesSeconds, Strength;
    }
    [LibraryImport(Library, EntryPoint = "mge_attention_setup", StringMarshalling = StringMarshalling.Utf8)] public static partial int AttentionSetup(nint app, ulong entity, string? head);
    [LibraryImport(Library, EntryPoint = "mge_attention_look", StringMarshalling = StringMarshalling.Utf8)] public static partial int AttentionLook(nint app, ulong entity, string name, ulong target, float* point, float priority, float weight);
    [LibraryImport(Library, EntryPoint = "mge_attention_forget", StringMarshalling = StringMarshalling.Utf8)] public static partial void AttentionForget(nint app, ulong entity, string? name);
    [LibraryImport(Library, EntryPoint = "mge_attention_target")] public static partial nint AttentionTarget(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_attention_gaze")] public static partial float AttentionGaze(nint app, ulong entity, float* head, float* eyes);
    [LibraryImport(Library, EntryPoint = "mge_attention_set_joint", StringMarshalling = StringMarshalling.Utf8)] public static partial int AttentionSetJoint(nint app, ulong entity, string joint, float share, float sides, float up);
    [LibraryImport(Library, EntryPoint = "mge_attention_get_settings")] public static partial int AttentionGetSettings(nint app, ulong entity, ref AttentionSettingsData settings);
    [LibraryImport(Library, EntryPoint = "mge_attention_set_settings")] public static partial int AttentionSetSettings(nint app, ulong entity, in AttentionSettingsData settings);
    [StructLayout(LayoutKind.Sequential)]
    public struct SpringChainData
    {
        public nuint StructSize;
        public float Stiffness, Damping, Gravity, Air, Radius, MaxDegrees;
    }
    [LibraryImport(Library, EntryPoint = "mge_spring_chain_default")] public static partial void SpringChainDefault(out SpringChainData chain);
    [LibraryImport(Library, EntryPoint = "mge_springs_add_chain", StringMarshalling = StringMarshalling.Utf8)] public static partial int SpringsAddChain(nint app, ulong entity, string joint, in SpringChainData chain);
    [LibraryImport(Library, EntryPoint = "mge_springs_add_chains", StringMarshalling = StringMarshalling.Utf8)] public static partial int SpringsAddChains(nint app, ulong entity, string name, in SpringChainData chain);
    [LibraryImport(Library, EntryPoint = "mge_springs_add_collider", StringMarshalling = StringMarshalling.Utf8)] public static partial int SpringsAddCollider(nint app, ulong entity, string? joint, float* a, float* b, float radius);
    [LibraryImport(Library, EntryPoint = "mge_springs_add_bone_collider", StringMarshalling = StringMarshalling.Utf8)] public static partial int SpringsAddBoneCollider(nint app, ulong entity, string from, string to, float radius);
    [LibraryImport(Library, EntryPoint = "mge_springs_set")] public static partial int SpringsSet(nint app, ulong entity, float* wind, float strength);
    [LibraryImport(Library, EntryPoint = "mge_springs_reset")] public static partial void SpringsReset(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_springs_clear")] public static partial void SpringsClear(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_model_joint", StringMarshalling = StringMarshalling.Utf8)][return: MarshalAs(UnmanagedType.U1)] public static partial bool ModelJoint(nint app, ulong entity, string joint, NativeTransform* place);
    [LibraryImport(Library, EntryPoint = "mge_viseme_track_load", StringMarshalling = StringMarshalling.Utf8)] public static partial nint VisemeTrackLoad(string path);
    [LibraryImport(Library, EntryPoint = "mge_viseme_track_parse", StringMarshalling = StringMarshalling.Utf8)] public static partial nint VisemeTrackParse(string text);
    [LibraryImport(Library, EntryPoint = "mge_viseme_track_from_text", StringMarshalling = StringMarshalling.Utf8)] public static partial nint VisemeTrackFromText(string text, float seconds, string? language);
    [LibraryImport(Library, EntryPoint = "mge_viseme_track_destroy")] public static partial void VisemeTrackDestroy(nint track);
    [LibraryImport(Library, EntryPoint = "mge_viseme_track_duration")] public static partial float VisemeTrackDuration(nint track);
    [LibraryImport(Library, EntryPoint = "mge_viseme_track_key_count")] public static partial int VisemeTrackKeyCount(nint track);
    [LibraryImport(Library, EntryPoint = "mge_viseme_track_key")] public static partial nint VisemeTrackKey(nint track, int index, out float time, out float weight);
    [LibraryImport(Library, EntryPoint = "mge_lip_sync_speak")] public static partial int LipSyncSpeak(nint app, ulong entity, nint track, float offset);
    [LibraryImport(Library, EntryPoint = "mge_lip_sync_follow")] public static partial void LipSyncFollow(nint app, ulong entity, float seconds);
    [LibraryImport(Library, EntryPoint = "mge_lip_sync_set_level")] public static partial void LipSyncSetLevel(nint app, ulong entity, float level);
    [LibraryImport(Library, EntryPoint = "mge_lip_sync_stop")] public static partial void LipSyncStop(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_lip_sync_speaking")][return: MarshalAs(UnmanagedType.U1)] public static partial bool LipSyncSpeaking(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_lip_sync_viseme", StringMarshalling = StringMarshalling.Utf8)] public static partial float LipSyncViseme(nint app, ulong entity, string viseme);
}
