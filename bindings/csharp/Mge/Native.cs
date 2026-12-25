// Raw P/Invoke declarations for mge_c.h (ADR 0006). Use the safe API in Mge.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct AppConfig
{
    public nuint StructSize;
    public nint Title; // const char* (UTF-8)
    public int Width, Height;
    public byte Headless; // C bool
    public byte Vsync;
    public int TickRate, MaxFrames;
    public uint Modules;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct AppCallbacks
{
    public nuint StructSize;
    public delegate* unmanaged<nint, nint, byte> OnInit;          // bool (*)(mge_app*, void*)
    public delegate* unmanaged<nint, float, nint, void> OnFixedUpdate;
    public delegate* unmanaged<nint, float, nint, void> OnUpdate;
    public delegate* unmanaged<nint, nint, void> OnRender;
    public delegate* unmanaged<nint, nint, void> OnShutdown;
    public nint UserData;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeTransform
{
    public fixed float Position[3];
    public fixed float Rotation[4];
    public fixed float Scale[3];
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeLighting
{
    public fixed float SunDir[3];
    public fixed float SunColor[3];
    public float SunIntensity;
    public fixed float SkyAmbient[3];
    public fixed float GroundAmbient[3];
    public fixed float FogColor[3];
    public float FogDensity;
}

public static unsafe partial class Native
{
    public const string Library = "mge_c";
    public const uint ModuleNone = 0, ModuleDefault = 1 | 2 | 4 | 8;
    public const ulong NullEntity = ulong.MaxValue;
    public const uint InvalidComponentId = uint.MaxValue;

    [LibraryImport(Library, EntryPoint = "mge_last_error")] public static partial nint LastError();
    [LibraryImport(Library, EntryPoint = "mge_app_run")] public static partial int AppRun(AppConfig* config, AppCallbacks* callbacks);
    [LibraryImport(Library, EntryPoint = "mge_app_request_stop")] public static partial void RequestStop(nint app);
    [LibraryImport(Library, EntryPoint = "mge_time_delta")] public static partial float TimeDelta(nint app);

    [LibraryImport(Library, EntryPoint = "mge_input_bind_action", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int BindAction(nint app, string action, string key);
    [LibraryImport(Library, EntryPoint = "mge_input_bind_axis", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int BindAxis(nint app, string axis, string negative, string positive);
    [LibraryImport(Library, EntryPoint = "mge_input_is_action_pressed", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool ActionPressed(nint app, string action);
    [LibraryImport(Library, EntryPoint = "mge_input_is_action_down", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool ActionDown(nint app, string action);
    [LibraryImport(Library, EntryPoint = "mge_input_get_axis", StringMarshalling = StringMarshalling.Utf8)]
    public static partial float Axis(nint app, string axis);

    [LibraryImport(Library, EntryPoint = "mge_input_mouse_delta")] public static partial void MouseDelta(nint app, float* dx, float* dy);
    [LibraryImport(Library, EntryPoint = "mge_input_set_cursor_lock")] public static partial void SetCursorLock(nint app, [MarshalAs(UnmanagedType.U1)] bool locked);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_count")] public static partial int GamepadCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_connected")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool GamepadConnected(nint app, int gamepad);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_name")] public static partial nint GamepadName(nint app, int gamepad);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_button_down", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool GamepadButtonDown(nint app, int gamepad, string button);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_button_pressed", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool GamepadButtonPressed(nint app, int gamepad, string button);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_button_released", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool GamepadButtonReleased(nint app, int gamepad, string button);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_axis", StringMarshalling = StringMarshalling.Utf8)]
    public static partial float GamepadAxis(nint app, int gamepad, string axis);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_stick")]
    public static partial void GamepadStick(nint app, int gamepad, [MarshalAs(UnmanagedType.U1)] bool left, float* x, float* y);
    [LibraryImport(Library, EntryPoint = "mge_input_gamepad_rumble")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool GamepadRumble(nint app, int gamepad, float low, float high, uint durationMs);
    [LibraryImport(Library, EntryPoint = "mge_input_last_device")] public static partial int LastDevice(nint app);
    [LibraryImport(Library, EntryPoint = "mge_input_last_gamepad")] public static partial int LastGamepad(nint app);
    [LibraryImport(Library, EntryPoint = "mge_input_bind_action_gamepad", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int BindActionGamepad(nint app, string action, int gamepad, string button);
    [LibraryImport(Library, EntryPoint = "mge_input_bind_axis_gamepad", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int BindAxisGamepad(nint app, string axis, int gamepad, string gamepadAxis, float scale);
    [LibraryImport(Library, EntryPoint = "mge_test_inject_gamepad", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void InjectGamepad(nint app, int gamepad, [MarshalAs(UnmanagedType.U1)] bool connected, string? name);
    [LibraryImport(Library, EntryPoint = "mge_test_inject_gamepad_button", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void InjectGamepadButton(nint app, int gamepad, string button, [MarshalAs(UnmanagedType.U1)] bool down);
    [LibraryImport(Library, EntryPoint = "mge_test_inject_gamepad_axis", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void InjectGamepadAxis(nint app, int gamepad, string axis, float value);

    [LibraryImport(Library, EntryPoint = "mge_entity_create")] public static partial ulong EntityCreate(nint app);
    [LibraryImport(Library, EntryPoint = "mge_entity_destroy")] public static partial void EntityDestroy(nint app, ulong e);
    [LibraryImport(Library, EntryPoint = "mge_entity_is_valid")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool EntityIsValid(nint app, ulong e);
    [LibraryImport(Library, EntryPoint = "mge_transform_set")] public static partial int TransformSet(nint app, ulong e, NativeTransform* t);
    [LibraryImport(Library, EntryPoint = "mge_transform_get")] public static partial int TransformGet(nint app, ulong e, NativeTransform* t);

    [LibraryImport(Library, EntryPoint = "mge_component_register", StringMarshalling = StringMarshalling.Utf8)]
    public static partial uint ComponentRegister(nint app, string name, nuint size, nuint align);
    [LibraryImport(Library, EntryPoint = "mge_component_add")] public static partial void* ComponentAdd(nint app, ulong e, uint id);
    [LibraryImport(Library, EntryPoint = "mge_component_get")] public static partial void* ComponentGet(nint app, ulong e, uint id);
    [LibraryImport(Library, EntryPoint = "mge_component_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool ComponentHas(nint app, ulong e, uint id);
    [LibraryImport(Library, EntryPoint = "mge_component_remove")] public static partial void ComponentRemove(nint app, ulong e, uint id);

    [LibraryImport(Library, EntryPoint = "mge_scene_save", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int SceneSave(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_scene_load", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int SceneLoad(nint app, string path);

    [LibraryImport(Library, EntryPoint = "mge_mesh_create_cube")] public static partial nint MeshCreateCube(nint app, float size);
    [LibraryImport(Library, EntryPoint = "mge_mesh_create_sphere")] public static partial nint MeshCreateSphere(nint app, float radius, int rings, int sectors);
    [LibraryImport(Library, EntryPoint = "mge_mesh_create_plane")] public static partial nint MeshCreatePlane(nint app, float width, float depth);
    [LibraryImport(Library, EntryPoint = "mge_mesh_create_cylinder")] public static partial nint MeshCreateCylinder(nint app, float radius, float height, int sectors);
    [LibraryImport(Library, EntryPoint = "mge_mesh_destroy")] public static partial void MeshDestroy(nint mesh);
    [LibraryImport(Library, EntryPoint = "mge_renderer_draw_mesh")] public static partial void DrawMesh(nint app, nint mesh, float* model, float* color);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_camera")] public static partial void SetCamera(nint app, float* view, float* proj);
    [LibraryImport(Library, EntryPoint = "mge_ui_text", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void UiText(nint app, float x, float y, string text, float scale, float* color);
    [LibraryImport(Library, EntryPoint = "mge_ui_rect")] public static partial void UiRect(nint app, float x, float y, float w, float h, float* color);
    [LibraryImport(Library, EntryPoint = "mge_ui_rect_outline")] public static partial void UiRectOutline(nint app, float x, float y, float w, float h, float* color, float thickness);
    [LibraryImport(Library, EntryPoint = "mge_ui_line")] public static partial void UiLine(nint app, float x0, float y0, float x1, float y1, float* color, float thickness);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_lighting")] public static partial void SetLighting(nint app, NativeLighting* lighting);
    [LibraryImport(Library, EntryPoint = "mge_sky_set_time_of_day")] public static partial void SkySetTimeOfDay(nint app, float hour);
    [LibraryImport(Library, EntryPoint = "mge_sky_advance_time")] public static partial void SkyAdvanceTime(nint app, float hours);

    [LibraryImport(Library, EntryPoint = "mge_audio_sfx_create_preset")] public static partial nint SfxCreatePreset(nint app, int preset, uint seed);
    [LibraryImport(Library, EntryPoint = "mge_audio_sample_destroy")] public static partial void SampleDestroy(nint sample);
    [LibraryImport(Library, EntryPoint = "mge_audio_play")] public static partial ulong AudioPlay(nint app, nint sample, float gain, float pan);
    [LibraryImport(Library, EntryPoint = "mge_audio_song_play", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void SongPlay(nint app, string name, float fadeSeconds);
    [LibraryImport(Library, EntryPoint = "mge_audio_song_stop")] public static partial void SongStop(nint app, float fadeSeconds);
    [LibraryImport(Library, EntryPoint = "mge_audio_set_master_volume")] public static partial void SetMasterVolume(nint app, float volume);
    [LibraryImport(Library, EntryPoint = "mge_audio_set_sfx_volume")] public static partial void SetSfxVolume(nint app, float volume);
    [LibraryImport(Library, EntryPoint = "mge_audio_set_music_volume")] public static partial void SetMusicVolume(nint app, float volume);
    [LibraryImport(Library, EntryPoint = "mge_audio_set_mute")] public static partial void SetMute(nint app, [MarshalAs(UnmanagedType.U1)] bool mute);

    // glTF models and animation (#377)
    [LibraryImport(Library, EntryPoint = "mge_model_load", StringMarshalling = StringMarshalling.Utf8)]
    public static partial nint ModelLoad(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_model_load_memory")] public static partial nint ModelLoadMemory(nint app, byte* data, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_model_destroy")] public static partial void ModelDestroy(nint model);
    [LibraryImport(Library, EntryPoint = "mge_model_node_count")] public static partial nuint ModelNodeCount(nint model);
    [LibraryImport(Library, EntryPoint = "mge_model_mesh_count")] public static partial nuint ModelMeshCount(nint model);
    [LibraryImport(Library, EntryPoint = "mge_model_clip_count")] public static partial int ModelClipCount(nint model);
    [LibraryImport(Library, EntryPoint = "mge_model_clip_name")] public static partial nint ModelClipName(nint model, int clip);
    [LibraryImport(Library, EntryPoint = "mge_model_clip_duration")] public static partial float ModelClipDuration(nint model, int clip);
    [LibraryImport(Library, EntryPoint = "mge_model_find_clip", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int ModelFindClip(nint model, string name);
    [LibraryImport(Library, EntryPoint = "mge_model_instantiate")] public static partial ulong ModelInstantiate(nint app, nint model);
    [LibraryImport(Library, EntryPoint = "mge_model_find_node", StringMarshalling = StringMarshalling.Utf8)]
    public static partial ulong ModelFindNode(nint app, ulong root, string name);
    [LibraryImport(Library, EntryPoint = "mge_animation_play")]
    public static partial int AnimationPlay(nint app, ulong entity, int clip, [MarshalAs(UnmanagedType.U1)] bool loop, float speed);
    [LibraryImport(Library, EntryPoint = "mge_animation_stop")] public static partial void AnimationStop(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_animation_time")] public static partial float AnimationTime(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_animator_controller_create")] public static partial nint AnimatorControllerCreate();
    [LibraryImport(Library, EntryPoint = "mge_animator_controller_destroy")] public static partial void AnimatorControllerDestroy(nint controller);
    [LibraryImport(Library, EntryPoint = "mge_animator_add_parameter", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int AnimatorAddParameter(nint controller, string name, int type);
    [LibraryImport(Library, EntryPoint = "mge_animator_add_state", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int AnimatorAddState(nint controller, string name, int clip, float duration, float speed, [MarshalAs(UnmanagedType.U1)] bool loop);
    [LibraryImport(Library, EntryPoint = "mge_animator_add_event", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int AnimatorAddEvent(nint controller, int state, float time, string name);
    [LibraryImport(Library, EntryPoint = "mge_animator_set_default_state")] public static partial int AnimatorSetDefaultState(nint controller, int state);
    [LibraryImport(Library, EntryPoint = "mge_animator_add_transition")]
    public static partial int AnimatorAddTransition(nint controller, int from, int to, float duration, float exitTime);
    [LibraryImport(Library, EntryPoint = "mge_animator_add_condition", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int AnimatorAddCondition(nint controller, int transition, string parameter, int op, float threshold);
    [LibraryImport(Library, EntryPoint = "mge_animator_attach")] public static partial int AnimatorAttach(nint app, ulong entity, nint controller);
    [LibraryImport(Library, EntryPoint = "mge_animator_set_float", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void AnimatorSetFloat(nint app, ulong entity, string name, float value);
    [LibraryImport(Library, EntryPoint = "mge_animator_set_bool", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void AnimatorSetBool(nint app, ulong entity, string name, [MarshalAs(UnmanagedType.U1)] bool value);
    [LibraryImport(Library, EntryPoint = "mge_animator_set_trigger", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void AnimatorSetTrigger(nint app, ulong entity, string name);
    [LibraryImport(Library, EntryPoint = "mge_animator_current_state")] public static partial int AnimatorCurrentState(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_animator_current_state_name")] public static partial nint AnimatorCurrentStateName(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_animator_normalized_time")] public static partial float AnimatorNormalizedTime(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_animator_event_count")] public static partial nuint AnimatorEventCount(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_animator_event_name")] public static partial nint AnimatorEventName(nint app, ulong entity, nuint index);
}
