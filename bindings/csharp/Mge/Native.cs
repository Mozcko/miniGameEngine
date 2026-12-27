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

[StructLayout(LayoutKind.Sequential)]
public struct NativeAssetProgress
{
    public uint Requested, Completed, Failed;
    public float Fraction;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativePostSettings
{
    public nuint StructSize;
    public byte Bloom;
    public float BloomThreshold, BloomIntensity;
    public int Tonemap;
    public float Exposure;
    public int Antialiasing;
    public float Vignette, Saturation, Contrast, RenderScale, MotionBlur;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativePointLight
{
    public fixed float Color[3];
    public float Intensity, Range;
    public byte Enabled, CastShadow;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeDecalMaterial
{
    public nuint StructSize;
    public nint Albedo, Normal, MetallicRoughness;
    public float Roughness, Metallic, NormalScale, AlbedoStrength, Emissive;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeDecal
{
    public nint Material; // const char* (UTF-8)
    public fixed float Size[3];
    public fixed float Color[4];
    public float MaxAngle;
    public int Order;
    public float Lifetime, Fade, Age;
    public byte Enabled;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeSpotLight
{
    public fixed float Color[3];
    public float Intensity, Range, InnerAngle, OuterAngle;
    public byte Enabled, CastShadow;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeShadowSettings
{
    public nuint StructSize;
    public byte Enabled;
    public uint Resolution;
    public int CascadeCount;
    public float MaxDistance, DepthBias, NormalOffset;
    public int LocalLights;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeCamera
{
    public float FovY, NearPlane, FarPlane;
    public byte IsOrthographic;
    public float OrthoSize;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeParticleParams
{
    public nuint StructSize;
    public uint Capacity;
    public float Rate;
    public int BurstCount;
    public float BurstInterval, Duration;
    public byte Loop;
    public int Shape;
    public fixed float Direction[3];
    public float ConeAngle, Radius;
    public fixed float BoxHalfExtents[3];
    public float LifeMin, LifeMax, SpeedMin, SpeedMax, SizeMin, SizeMax;
    public fixed float Gravity[3];
    public float Drag;
    public fixed float ColorStart[4];
    public fixed float ColorEnd[4];
    public float SizeEnd;
    public byte Additive;
    public ulong Seed;
    public byte Gpu, Collide, CollideDies;
    public float CollideBounce, CollideFriction, CollideThickness;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeThirdPersonConfig
{
    public nuint StructSize;
    public fixed float PivotOffset[3];
    public float Distance, MinDistance, MaxDistance, MinPitch, MaxPitch, Sensitivity, FollowSmoothing, RotationSmoothing;
    public byte InvertY;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeCharacterController
{
    public int Mode;
    public float Speed, JumpSpeed, Gravity;
    public byte IsGrounded;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeRigidBody
{
    public fixed float Velocity[3];
    public float Mass, Restitution, GravityScale;
    public byte UseGravity, IsKinematic;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeSfxParams
{
    public int WaveType;
    public float AttackTime, SustainTime, SustainPunch, DecayTime, StartFrequency, MinFrequency, Slide, DeltaSlide,
        SquareDuty, DutySweep, VibratoDepth, VibratoSpeed, ChangeAmount, ChangeSpeed, LpFilterCutoff, LpFilterSweep,
        LpFilterResonance, HpFilterCutoff, HpFilterSweep, PhaserOffset, PhaserSweep, RepeatSpeed;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeBlockDesc
{
    public nint Name;
    public byte IsSolid, IsOpaque;
    public fixed float Color[4];
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeVoxelHit
{
    public fixed int Block[3];
    public fixed int Normal[3];
    public float Distance;
    public ushort BlockId;
    public fixed float Point[3];
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeNavQueryOptions
{
    public nuint StructSize;
    public float MaxSnapDistance;
    public int MaxExpanded;
    public byte Shortcut;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeGridPathOptions
{
    public nuint StructSize;
    public byte AllowDiagonal, CutCorners;
    public int MaxExpanded;
    public byte UniformCost;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeTweenDesc
{
    public nuint StructSize;
    public float From, To, Duration, Delay;
    public int Ease;
    public int Plays;
    public byte Yoyo, Unscaled;
    public delegate* unmanaged<float, nint, void> OnUpdate;
    public delegate* unmanaged<nint, void> OnComplete;
    public nint UserData;
}

public static unsafe partial class Native
{
    public const string Library = "mge_c";
    public const uint ModuleNone = 0, ModuleDefault = 1 | 2 | 4 | 8;
    public const ulong NullEntity = ulong.MaxValue;
    public const uint InvalidComponentId = uint.MaxValue;

    static Native() => NativeLoader.Init();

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
    [LibraryImport(Library, EntryPoint = "mge_input_action_label", StringMarshalling = StringMarshalling.Utf8)]
    public static partial nint ActionLabel(nint app, string action);
    [LibraryImport(Library, EntryPoint = "mge_ui_action_glyph", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void UiActionGlyph(nint app, string action, float height);
    [LibraryImport(Library, EntryPoint = "mge_ui_draw_action_glyph", StringMarshalling = StringMarshalling.Utf8)]
    public static partial void UiDrawActionGlyph(nint app, string action, float x, float y, float height, float alpha);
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
    [LibraryImport(Library, EntryPoint = "mge_mesh_create_grid")] public static partial nint MeshCreateGrid(nint app, float width, float depth, int columns, int rows);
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

    // Rendering setup (#381)
    [LibraryImport(Library, EntryPoint = "mge_asset_pack_mount", StringMarshalling = StringMarshalling.Utf8)] public static partial int AssetPackMount(string path);
    [LibraryImport(Library, EntryPoint = "mge_asset_packs_unmount_all")] public static partial void AssetPacksUnmountAll();
    [LibraryImport(Library, EntryPoint = "mge_asset_exists", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool AssetExists(string path);
    [LibraryImport(Library, EntryPoint = "mge_texture_load", StringMarshalling = StringMarshalling.Utf8)] public static partial nint TextureLoad(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_texture_load_async", StringMarshalling = StringMarshalling.Utf8)] public static partial nint TextureLoadAsync(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_texture_state")] public static partial int TextureState(nint texture);
    [LibraryImport(Library, EntryPoint = "mge_texture_size")] public static partial void TextureSize(nint texture, int* width, int* height);
    [LibraryImport(Library, EntryPoint = "mge_texture_create_rgba")] public static partial nint TextureCreateRgba(nint app, int width, int height, byte* pixels);
    [LibraryImport(Library, EntryPoint = "mge_texture_destroy")] public static partial void TextureDestroy(nint texture);
    [LibraryImport(Library, EntryPoint = "mge_assets_progress")] public static partial NativeAssetProgress AssetsProgress(nint app);
    [LibraryImport(Library, EntryPoint = "mge_assets_reset_progress")] public static partial void AssetsResetProgress(nint app);
    [LibraryImport(Library, EntryPoint = "mge_assets_finish_all")] public static partial void AssetsFinishAll(nint app);
    [LibraryImport(Library, EntryPoint = "mge_renderer_draw_textured")] public static partial void DrawTextured(nint app, nint mesh, float* model, nint texture);
    [LibraryImport(Library, EntryPoint = "mge_ui_image")] public static partial void UiImage(nint app, nint texture, float x, float y, float w, float h, float* color);
    [LibraryImport(Library, EntryPoint = "mge_post_settings_default")] public static partial void PostSettingsDefault(NativePostSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_post_settings_modern")] public static partial void PostSettingsModern(NativePostSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_post")] public static partial int SetPost(nint app, NativePostSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_renderer_reset_history")] public static partial int ResetHistory(nint app);
    [LibraryImport(Library, EntryPoint = "mge_decal_material_default")] public static partial void DecalMaterialDefault(NativeDecalMaterial* material);
    [LibraryImport(Library, EntryPoint = "mge_decal_material_set", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int DecalMaterialSet(nint app, string name, NativeDecalMaterial* material);
    [LibraryImport(Library, EntryPoint = "mge_decal_default")] public static partial void DecalDefault(NativeDecal* decal);
    [LibraryImport(Library, EntryPoint = "mge_decal_set")] public static partial int DecalSet(nint app, ulong entity, NativeDecal* decal);
    [LibraryImport(Library, EntryPoint = "mge_decal_get")] public static partial int DecalGet(nint app, ulong entity, NativeDecal* decal);
    [LibraryImport(Library, EntryPoint = "mge_decal_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool DecalHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_decal_remove")] public static partial void DecalRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_decal_place")]
    public static partial ulong DecalPlace(nint app, NativeDecal* decal, float* point, float* normal, float angle);
    [LibraryImport(Library, EntryPoint = "mge_point_light_default")] public static partial void PointLightDefault(NativePointLight* light);
    [LibraryImport(Library, EntryPoint = "mge_spot_light_default")] public static partial void SpotLightDefault(NativeSpotLight* light);
    [LibraryImport(Library, EntryPoint = "mge_point_light_set")] public static partial int PointLightSet(nint app, ulong entity, NativePointLight* light);
    [LibraryImport(Library, EntryPoint = "mge_point_light_get")] public static partial int PointLightGet(nint app, ulong entity, NativePointLight* light);
    [LibraryImport(Library, EntryPoint = "mge_point_light_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool PointLightHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_point_light_remove")] public static partial void PointLightRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_spot_light_set")] public static partial int SpotLightSet(nint app, ulong entity, NativeSpotLight* light);
    [LibraryImport(Library, EntryPoint = "mge_spot_light_get")] public static partial int SpotLightGet(nint app, ulong entity, NativeSpotLight* light);
    [LibraryImport(Library, EntryPoint = "mge_spot_light_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool SpotLightHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_spot_light_remove")] public static partial void SpotLightRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_shadow_settings_default")] public static partial void ShadowSettingsDefault(NativeShadowSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_shadows")] public static partial int SetShadows(nint app, NativeShadowSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_gpu_driven")] public static partial int SetGpuDriven(nint app, [MarshalAs(UnmanagedType.U1)] bool enabled);
    [LibraryImport(Library, EntryPoint = "mge_sky_set_enabled")] public static partial void SkySetEnabled(nint app, [MarshalAs(UnmanagedType.U1)] bool enabled);
    [LibraryImport(Library, EntryPoint = "mge_sky_get_time_of_day")] public static partial float SkyGetTimeOfDay(nint app);
    [LibraryImport(Library, EntryPoint = "mge_sky_set_day_length")] public static partial void SkySetDayLength(nint app, float seconds);
    [LibraryImport(Library, EntryPoint = "mge_sky_set_auto_lighting")] public static partial void SkySetAutoLighting(nint app, [MarshalAs(UnmanagedType.U1)] bool enabled);
    [LibraryImport(Library, EntryPoint = "mge_renderer_get_lighting")] public static partial void GetLighting(nint app, NativeLighting* lighting);

    // Localization and dialogue (#378)
    [LibraryImport(Library, EntryPoint = "mge_localization_create")] public static partial nint LocalizationCreate();
    [LibraryImport(Library, EntryPoint = "mge_localization_destroy")] public static partial void LocalizationDestroy(nint loc);
    [LibraryImport(Library, EntryPoint = "mge_localization_load_csv", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool LocalizationLoadCsv(nint loc, string csv);
    [LibraryImport(Library, EntryPoint = "mge_localization_load_csv_file", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool LocalizationLoadCsvFile(nint loc, string path);
    [LibraryImport(Library, EntryPoint = "mge_localization_set_language", StringMarshalling = StringMarshalling.Utf8)] public static partial void LocalizationSetLanguage(nint loc, string language);
    [LibraryImport(Library, EntryPoint = "mge_localization_language")] public static partial nint LocalizationLanguage(nint loc);
    [LibraryImport(Library, EntryPoint = "mge_tr", StringMarshalling = StringMarshalling.Utf8)] public static partial nint Tr(nint loc, string key);
    [LibraryImport(Library, EntryPoint = "mge_tr_plural", StringMarshalling = StringMarshalling.Utf8)] public static partial nint TrPlural(nint loc, string key, long count);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_create", StringMarshalling = StringMarshalling.Utf8)] public static partial nint DialogueCreate(string script);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_load", StringMarshalling = StringMarshalling.Utf8)] public static partial nint DialogueLoad(string path);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_destroy")] public static partial void DialogueDestroy(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_has_node", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool DialogueHasNode(nint d, string node);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_start", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool DialogueStart(nint d, string node);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_advance")] public static partial int DialogueAdvance(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_current_step")] public static partial int DialogueCurrentStep(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_line_text")] public static partial nint DialogueLineText(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_line_speaker")] public static partial nint DialogueLineSpeaker(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_line_id")] public static partial nint DialogueLineId(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_option_count")] public static partial nuint DialogueOptionCount(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_option_text")] public static partial nint DialogueOptionText(nint d, nuint index);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_option_available")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool DialogueOptionAvailable(nint d, nuint index);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_choose")] public static partial int DialogueChoose(nint d, nuint index);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_command_name")] public static partial nint DialogueCommandName(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_command_arg_count")] public static partial nuint DialogueCommandArgCount(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_command_arg")] public static partial nint DialogueCommandArg(nint d, nuint index);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_set_number", StringMarshalling = StringMarshalling.Utf8)] public static partial void DialogueSetNumber(nint d, string variable, double value);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_set_bool", StringMarshalling = StringMarshalling.Utf8)] public static partial void DialogueSetBool(nint d, string variable, [MarshalAs(UnmanagedType.U1)] bool value);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_set_string", StringMarshalling = StringMarshalling.Utf8)] public static partial void DialogueSetString(nint d, string variable, string value);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_get_number", StringMarshalling = StringMarshalling.Utf8)] public static partial double DialogueGetNumber(nint d, string variable);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_get_bool", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool DialogueGetBool(nint d, string variable);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_get_string", StringMarshalling = StringMarshalling.Utf8)] public static partial nint DialogueGetString(nint d, string variable);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_visit_count", StringMarshalling = StringMarshalling.Utf8)] public static partial int DialogueVisitCount(nint d, string node);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_set_localization")] public static partial void DialogueSetLocalization(nint d, nint loc);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_save")] public static partial nint DialogueSave(nint d);
    [LibraryImport(Library, EntryPoint = "mge_dialogue_restore", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool DialogueRestore(nint d, string json);

    // Immediate-mode UI toolkit (#378)
    [LibraryImport(Library, EntryPoint = "mge_ui_begin")] public static partial void UiBegin(nint app, float width, float height);
    [LibraryImport(Library, EntryPoint = "mge_ui_end")] public static partial void UiEnd(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_set_scale")] public static partial void UiSetScale(nint app, float scale);
    [LibraryImport(Library, EntryPoint = "mge_ui_begin_panel", StringMarshalling = StringMarshalling.Utf8)] public static partial void UiBeginPanel(nint app, string id, float x, float y, float width, float height);
    [LibraryImport(Library, EntryPoint = "mge_ui_begin_panel_anchored", StringMarshalling = StringMarshalling.Utf8)] public static partial void UiBeginPanelAnchored(nint app, string id, int anchor, float width, float height);
    [LibraryImport(Library, EntryPoint = "mge_ui_end_panel")] public static partial void UiEndPanel(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_begin_row")] public static partial void UiBeginRow(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_begin_column")] public static partial void UiBeginColumn(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_end_layout")] public static partial void UiEndLayout(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_spacer")] public static partial void UiSpacer(nint app, float pixels);
    [LibraryImport(Library, EntryPoint = "mge_ui_label", StringMarshalling = StringMarshalling.Utf8)] public static partial void UiLabel(nint app, string text);
    [LibraryImport(Library, EntryPoint = "mge_ui_button", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiButton(nint app, string label);
    [LibraryImport(Library, EntryPoint = "mge_ui_toggle", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiToggle(nint app, string label, byte* value);
    [LibraryImport(Library, EntryPoint = "mge_ui_slider", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiSlider(nint app, string label, float* value, float min, float max, float step);
    [LibraryImport(Library, EntryPoint = "mge_ui_text_field", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiTextField(nint app, string label, byte* buffer, nuint capacity);
    [LibraryImport(Library, EntryPoint = "mge_ui_progress_bar", StringMarshalling = StringMarshalling.Utf8)] public static partial void UiProgressBar(nint app, float fraction, string? overlay);
    [LibraryImport(Library, EntryPoint = "mge_ui_back_pressed")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiBackPressed(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_wants_mouse")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiWantsMouse(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_wants_text_input")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiWantsTextInput(nint app);
    [LibraryImport(Library, EntryPoint = "mge_ui_command_count")] public static partial nuint UiCommandCount(nint app);

    // Camera component, particles, camera rigs (#379)
    [LibraryImport(Library, EntryPoint = "mge_camera_set")] public static partial int CameraSet(nint app, ulong entity, NativeCamera* camera);
    [LibraryImport(Library, EntryPoint = "mge_camera_get")] public static partial int CameraGet(nint app, ulong entity, NativeCamera* camera);
    [LibraryImport(Library, EntryPoint = "mge_camera_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool CameraHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_camera_remove")] public static partial void CameraRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_particle_params_preset")] public static partial void ParticleParamsPreset(NativeParticleParams* p, int preset);
    [LibraryImport(Library, EntryPoint = "mge_particles_create")] public static partial nint ParticlesCreate(nint app, NativeParticleParams* p);
    [LibraryImport(Library, EntryPoint = "mge_particles_create_preset")] public static partial nint ParticlesCreatePreset(nint app, int preset);
    [LibraryImport(Library, EntryPoint = "mge_particles_destroy")] public static partial void ParticlesDestroy(nint e);
    [LibraryImport(Library, EntryPoint = "mge_particles_set_position")] public static partial void ParticlesSetPosition(nint e, float* position);
    [LibraryImport(Library, EntryPoint = "mge_particles_attach")] public static partial void ParticlesAttach(nint e, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_particles_burst")] public static partial void ParticlesBurst(nint e, int count);
    [LibraryImport(Library, EntryPoint = "mge_particles_play")] public static partial void ParticlesPlay(nint e);
    [LibraryImport(Library, EntryPoint = "mge_particles_stop")] public static partial void ParticlesStop(nint e);
    [LibraryImport(Library, EntryPoint = "mge_particles_alive")] public static partial nuint ParticlesAlive(nint e);
    [LibraryImport(Library, EntryPoint = "mge_particles_finished")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool ParticlesFinished(nint e);
    [LibraryImport(Library, EntryPoint = "mge_third_person_config_default")] public static partial void ThirdPersonConfigDefault(NativeThirdPersonConfig* c);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_create")] public static partial nint ThirdPersonCreate(NativeThirdPersonConfig* c, float yaw, float pitch);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_destroy")] public static partial void ThirdPersonDestroy(nint c);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_update")] public static partial void ThirdPersonUpdate(nint c, float dt, float* target, float lookX, float lookY, float zoom);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_snap")] public static partial void ThirdPersonSnap(nint c, float* target);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_position")] public static partial void ThirdPersonPosition(nint c, float* o);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_flat_forward")] public static partial void ThirdPersonFlatForward(nint c, float* o);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_right")] public static partial void ThirdPersonRight(nint c, float* o);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_view")] public static partial void ThirdPersonView(nint c, float* o);
    [LibraryImport(Library, EntryPoint = "mge_third_person_camera_apply")] public static partial void ThirdPersonApply(nint c, nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_create")] public static partial nint Camera2DCreate(float w, float h);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_destroy")] public static partial void Camera2DDestroy(nint c);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_set_viewport")] public static partial void Camera2DSetViewport(nint c, float w, float h);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_set_position")] public static partial void Camera2DSetPosition(nint c, float x, float y);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_get_position")] public static partial void Camera2DGetPosition(nint c, float* x, float* y);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_set_zoom")] public static partial void Camera2DSetZoom(nint c, float zoom);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_set_follow")] public static partial void Camera2DSetFollow(nint c, float dzw, float dzh, float halfLife);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_set_bounds")] public static partial void Camera2DSetBounds(nint c, [MarshalAs(UnmanagedType.U1)] bool enabled, float minX, float minY, float maxX, float maxY);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_follow")] public static partial void Camera2DFollow(nint c, float x, float y, float dt);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_shake")] public static partial void Camera2DShake(nint c, float intensity, float duration, uint seed);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_update")] public static partial void Camera2DUpdate(nint c, float dt);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_world_to_screen")] public static partial void Camera2DWorldToScreen(nint c, float x, float y, float* ox, float* oy);
    [LibraryImport(Library, EntryPoint = "mge_camera2d_screen_to_world")] public static partial void Camera2DScreenToWorld(nint c, float x, float y, float* ox, float* oy);

    // Time, input, components, audio, voxel (#383)
    [LibraryImport(Library, EntryPoint = "mge_time_fixed_delta")] public static partial float TimeFixedDelta(nint app);
    [LibraryImport(Library, EntryPoint = "mge_time_alpha")] public static partial float TimeAlpha(nint app);
    [LibraryImport(Library, EntryPoint = "mge_time_elapsed")] public static partial double TimeElapsed(nint app);
    [LibraryImport(Library, EntryPoint = "mge_time_frame_count")] public static partial ulong TimeFrameCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_time_set_scale")] public static partial void TimeSetScale(nint app, float scale);
    [LibraryImport(Library, EntryPoint = "mge_input_is_action_released", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool ActionReleased(nint app, string action);
    [LibraryImport(Library, EntryPoint = "mge_test_inject_key", StringMarshalling = StringMarshalling.Utf8)] public static partial void InjectKey(nint app, string key, [MarshalAs(UnmanagedType.U1)] bool down);
    [LibraryImport(Library, EntryPoint = "mge_transform_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool TransformHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_transform_remove")] public static partial void TransformRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_character_controller_set")] public static partial int CharacterSet(nint app, ulong entity, NativeCharacterController* c);
    [LibraryImport(Library, EntryPoint = "mge_character_controller_get")] public static partial int CharacterGet(nint app, ulong entity, NativeCharacterController* c);
    [LibraryImport(Library, EntryPoint = "mge_character_controller_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool CharacterHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_character_controller_remove")] public static partial void CharacterRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_set")] public static partial int RigidBodySet(nint app, ulong entity, NativeRigidBody* b);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_get")] public static partial int RigidBodyGet(nint app, ulong entity, NativeRigidBody* b);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool RigidBodyHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_remove")] public static partial void RigidBodyRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_mesh_upload")] public static partial nint MeshUpload(nint app, float* vertices, nuint vertexCount, uint* indices, nuint indexCount);
    [LibraryImport(Library, EntryPoint = "mge_ease_apply")] public static partial float EaseApply(int ease, float t);
    [LibraryImport(Library, EntryPoint = "mge_audio_sfx_create_custom")] public static partial nint SfxCreateCustom(nint app, NativeSfxParams* p);
    [LibraryImport(Library, EntryPoint = "mge_audio_sample_load_wav", StringMarshalling = StringMarshalling.Utf8)] public static partial nint SampleLoadWav(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_audio_sample_rms")] public static partial float SampleRms(nint sample);
    [LibraryImport(Library, EntryPoint = "mge_audio_sample_frame_count")] public static partial nuint SampleFrameCount(nint sample);
    [LibraryImport(Library, EntryPoint = "mge_block_registry_create")] public static partial nint BlockRegistryCreate(nint app);
    [LibraryImport(Library, EntryPoint = "mge_block_register")] public static partial ushort BlockRegister(nint reg, NativeBlockDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_block_registry_destroy")] public static partial void BlockRegistryDestroy(nint reg);
    [LibraryImport(Library, EntryPoint = "mge_voxel_world_create")] public static partial nint VoxelWorldCreate(nint app, nint reg, delegate* unmanaged<int, int, int, nint, ushort> generator, nint userData);
    [LibraryImport(Library, EntryPoint = "mge_voxel_world_destroy")] public static partial void VoxelWorldDestroy(nint world);
    [LibraryImport(Library, EntryPoint = "mge_voxel_world_get_block")] public static partial ushort VoxelWorldGetBlock(nint world, int x, int y, int z);
    [LibraryImport(Library, EntryPoint = "mge_voxel_world_set_block")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool VoxelWorldSetBlock(nint world, int x, int y, int z, ushort block);
    [LibraryImport(Library, EntryPoint = "mge_voxel_world_raycast")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool VoxelWorldRaycast(nint world, float* origin, float* dir, float maxDist, NativeVoxelHit* hit);

    // Navigation (#380)
    [LibraryImport(Library, EntryPoint = "mge_nav_query_options_default")] public static partial void NavQueryOptionsDefault(NativeNavQueryOptions* o);
    [LibraryImport(Library, EntryPoint = "mge_grid_path_options_default")] public static partial void GridPathOptionsDefault(NativeGridPathOptions* o);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_build")] public static partial nint NavMeshBuild(float* positions, nuint vertexCount, uint* indices, nuint indexCount, float maxSlope);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_destroy")] public static partial void NavMeshDestroy(nint mesh);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_triangle_count")] public static partial int NavMeshTriangleCount(nint mesh);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_region_count")] public static partial int NavMeshRegionCount(nint mesh);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_add_link")] public static partial int NavMeshAddLink(nint mesh, float* start, float* end, [MarshalAs(UnmanagedType.U1)] bool bidirectional, float cost, uint userId, float maxSnap);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_find_path")] public static partial int NavMeshFindPath(nint mesh, float* start, float* end, NativeNavQueryOptions* o, float* points, int* links, nuint capacity);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_raycast")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NavMeshRaycast(nint mesh, float* start, float* end, float maxSnap, float* fraction, float* position);
    [LibraryImport(Library, EntryPoint = "mge_navmesh_find_nearest")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NavMeshFindNearest(nint mesh, float* point, float maxDistance, float* outPosition);
    [LibraryImport(Library, EntryPoint = "mge_grid_find_path")] public static partial int GridFindPath(int width, int height, float* costs, int sx, int sy, int gx, int gy, NativeGridPathOptions* o, int* cells, nuint capacity);
    [LibraryImport(Library, EntryPoint = "mge_flow_field_build")] public static partial nint FlowFieldBuild(int width, int height, float* costs, int* goals, nuint goalCount, NativeGridPathOptions* o);
    [LibraryImport(Library, EntryPoint = "mge_flow_field_destroy")] public static partial void FlowFieldDestroy(nint field);
    [LibraryImport(Library, EntryPoint = "mge_flow_field_distance")] public static partial float FlowFieldDistance(nint field, int x, int y);
    [LibraryImport(Library, EntryPoint = "mge_flow_field_next")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool FlowFieldNext(nint field, int x, int y, int* ox, int* oy);
    [LibraryImport(Library, EntryPoint = "mge_flow_field_direction")] public static partial void FlowFieldDirection(nint field, int x, int y, float* dx, float* dy);
    [LibraryImport(Library, EntryPoint = "mge_flow_field_sample")] public static partial void FlowFieldSample(nint field, float x, float y, float* dx, float* dy);

    // Tweens, sequences and events (#379)
    [LibraryImport(Library, EntryPoint = "mge_tween_play")] public static partial uint TweenPlay(nint app, NativeTweenDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_tween_cancel")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool TweenCancel(nint app, uint tween);
    [LibraryImport(Library, EntryPoint = "mge_tween_is_active")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool TweenIsActive(nint app, uint tween);
    [LibraryImport(Library, EntryPoint = "mge_tween_count")] public static partial nuint TweenCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_sequence_create")] public static partial nint SequenceCreate(nint app);
    [LibraryImport(Library, EntryPoint = "mge_sequence_destroy")] public static partial void SequenceDestroy(nint seq);
    [LibraryImport(Library, EntryPoint = "mge_sequence_wait")] public static partial void SequenceWait(nint seq, float seconds);
    [LibraryImport(Library, EntryPoint = "mge_sequence_call")] public static partial void SequenceCall(nint seq, delegate* unmanaged<nint, void> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_sequence_during")] public static partial void SequenceDuring(nint seq, float seconds, delegate* unmanaged<float, nint, void> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_sequence_wait_until")] public static partial void SequenceWaitUntil(nint seq, delegate* unmanaged<nint, byte> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_sequence_set_loop")] public static partial void SequenceSetLoop(nint seq, [MarshalAs(UnmanagedType.U1)] bool loop);
    [LibraryImport(Library, EntryPoint = "mge_sequence_play")] public static partial void SequencePlay(nint seq);
    [LibraryImport(Library, EntryPoint = "mge_sequence_stop")] public static partial void SequenceStop(nint seq);
    [LibraryImport(Library, EntryPoint = "mge_sequence_finished")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool SequenceFinished(nint seq);
    [LibraryImport(Library, EntryPoint = "mge_event_subscribe")] public static partial ulong EventSubscribe(nint app, uint type, delegate* unmanaged<uint, void*, nuint, nint, void> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_event_unsubscribe")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool EventUnsubscribe(nint app, ulong sub);
    [LibraryImport(Library, EntryPoint = "mge_event_emit")] public static partial void EventEmit(nint app, uint type, void* payload, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_event_publish")] public static partial void EventPublish(nint app, uint type, void* payload, nuint size);

    // Runtime component iteration, reflected fields and systems (#383)
    [LibraryImport(Library, EntryPoint = "mge_component_each")]
    public static partial void ComponentEach(nint app, uint* ids, nuint count, delegate* unmanaged<ulong, void**, nint, void> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_component_group")] public static partial int ComponentGroup(nint app, uint* ids, nuint count);
    [LibraryImport(Library, EntryPoint = "mge_component_add_field", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool ComponentAddField(nint app, uint id, string name, int type, nuint offset);
    [LibraryImport(Library, EntryPoint = "mge_system_add", StringMarshalling = StringMarshalling.Utf8)]
    public static partial int SystemAdd(nint app, int phase, string name, delegate* unmanaged<nint, float, nint, void> fn, nint user);
}
