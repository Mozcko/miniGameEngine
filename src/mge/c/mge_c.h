// NOLINTBEGIN(readability-identifier-naming)
#ifndef MGE_C_H
#define MGE_C_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
#if defined(MGE_C_BUILD_SHARED)
#define MGE_C_API __declspec(dllexport)
#elif defined(MGE_C_USE_SHARED)
#define MGE_C_API __declspec(dllimport)
#else
#define MGE_C_API
#endif
#else
#if defined(MGE_C_BUILD_SHARED)
#define MGE_C_API __attribute__((visibility("default")))
#else
#define MGE_C_API
#endif
#endif

/* --- Versioning --- */
#define MGE_C_API_VERSION_MAJOR 1
#define MGE_C_API_VERSION_MINOR 0
#define MGE_C_API_VERSION ((MGE_C_API_VERSION_MAJOR << 16) | MGE_C_API_VERSION_MINOR)

/**
 * Returns the compiled C API version: (MAJOR << 16) | MINOR.
 */
MGE_C_API uint32_t mge_c_api_version(void);

/**
 * Returns the engine version string (e.g., "1.0.0" or "1.1.0").
 */
MGE_C_API const char* mge_version_string(void);

/* --- Error Codes & Logging --- */
typedef enum mge_result {
    MGE_OK = 0,
    MGE_ERROR = -1,
    MGE_ERROR_INVALID_ARGUMENT = -2,
    MGE_ERROR_INVALID_HANDLE = -3,
    MGE_ERROR_NOT_INITIALIZED = -4,
    MGE_ERROR_GPU = -5,
    MGE_ERROR_NOT_FOUND = -6,
    MGE_ERROR_UNSUPPORTED = -7
} mge_result;

/**
 * Returns the last error message recorded on the current thread.
 * The pointer remains valid until the next API call on the same thread.
 */
MGE_C_API const char* mge_last_error(void);

MGE_C_API void mge_log_info(const char* category, const char* message);
MGE_C_API void mge_log_warn(const char* category, const char* message);
MGE_C_API void mge_log_error(const char* category, const char* message);

/* --- Math Types (POD) --- */
typedef struct mge_vec2 {
    float x;
    float y;
} mge_vec2;

typedef struct mge_vec3 {
    float x;
    float y;
    float z;
} mge_vec3;

typedef struct mge_vec4 {
    float x;
    float y;
    float z;
    float w;
} mge_vec4;

/* --- Opaque Handles --- */
typedef struct mge_app mge_app;
typedef struct mge_mesh mge_mesh;
typedef struct mge_texture mge_texture;
typedef struct mge_audio_sample mge_audio_sample;
typedef struct mge_block_registry mge_block_registry;
typedef struct mge_voxel_world mge_voxel_world;

typedef uint64_t mge_entity;
#define MGE_NULL_ENTITY 0xFFFFFFFFFFFFFFFFULL

typedef uint32_t mge_component_id;
#define MGE_INVALID_COMPONENT_ID 0xFFFFFFFFu

typedef uint16_t mge_block_id;
#define MGE_BLOCK_AIR 0

typedef uint64_t mge_sound_instance;

/* --- Application Lifecycle --- */
typedef enum mge_module_flags {
    MGE_MODULE_NONE = 0,
    MGE_MODULE_PLATFORM = (1 << 0),
    MGE_MODULE_GPU = (1 << 1),
    MGE_MODULE_GRAPHICS = (1 << 2),
    MGE_MODULE_AUDIO = (1 << 3),
    MGE_MODULE_DEFAULT = (MGE_MODULE_PLATFORM | MGE_MODULE_GPU | MGE_MODULE_GRAPHICS | MGE_MODULE_AUDIO)
} mge_module_flags;

typedef struct mge_app_config {
    size_t struct_size; /* sizeof(mge_app_config) for ABI compatibility */
    const char* title;
    int32_t width;
    int32_t height;
    bool headless;
    bool vsync;
    int32_t tick_rate;  /* Fixed steps per second (e.g., 60) */
    int32_t max_frames; /* 0 = unlimited; >0 exits automatically after n frames */
    uint32_t modules;   /* Bitmask of mge_module_flags */
} mge_app_config;

typedef struct mge_app_callbacks {
    size_t struct_size; /* sizeof(mge_app_callbacks) */
    bool (*on_init)(mge_app* app, void* user_data);
    void (*on_fixed_update)(mge_app* app, float dt, void* user_data);
    void (*on_update)(mge_app* app, float dt, void* user_data);
    void (*on_render)(mge_app* app, void* user_data);
    void (*on_shutdown)(mge_app* app, void* user_data);
    void* user_data;
} mge_app_callbacks;

/**
 * Initializes and runs the application until stop is requested.
 * Returns 0 on normal exit or a non-zero error code.
 */
MGE_C_API int mge_app_run(const mge_app_config* config, const mge_app_callbacks* callbacks);

/**
 * Requests a controlled shutdown of the application's main loop.
 */
MGE_C_API void mge_app_request_stop(mge_app* app);

/* Time queries */
MGE_C_API float mge_time_delta(mge_app* app);
MGE_C_API float mge_time_fixed_delta(mge_app* app);
MGE_C_API float mge_time_alpha(mge_app* app);
MGE_C_API double mge_time_elapsed(mge_app* app);
MGE_C_API uint64_t mge_time_frame_count(mge_app* app);
MGE_C_API void mge_time_set_scale(mge_app* app, float scale);

/* --- Input --- */
MGE_C_API mge_result mge_input_bind_action(mge_app* app, const char* action, const char* key_name);
MGE_C_API mge_result mge_input_bind_axis(mge_app* app, const char* axis, const char* negative_key,
                                         const char* positive_key);
MGE_C_API bool mge_input_is_action_pressed(mge_app* app, const char* action);
MGE_C_API bool mge_input_is_action_down(mge_app* app, const char* action);
MGE_C_API bool mge_input_is_action_released(mge_app* app, const char* action);
MGE_C_API float mge_input_get_axis(mge_app* app, const char* axis);
MGE_C_API void mge_input_mouse_delta(mge_app* app, float* dx, float* dy);
MGE_C_API void mge_input_set_cursor_lock(mge_app* app, bool locked);

/* --- Gamepad (#206) ---
 * Slots 0..3 (player index). Button names: South, East, West, North, Back, Guide, Start, LeftStick,
 * RightStick, LeftShoulder, RightShoulder, DpadUp, DpadDown, DpadLeft, DpadRight. Axis names: LeftX, LeftY,
 * RightX, RightY (-1..1, y down), LeftTrigger, RightTrigger (0..1). Axis and stick values have the engine's
 * deadzones applied (radial for sticks). Unknown names and slots read as released / 0. */
#define MGE_MAX_GAMEPADS 4

typedef enum mge_input_device {
    MGE_INPUT_DEVICE_KEYBOARD_MOUSE = 0,
    MGE_INPUT_DEVICE_GAMEPAD = 1
} mge_input_device;

MGE_C_API int mge_input_gamepad_count(mge_app* app);
MGE_C_API bool mge_input_gamepad_connected(mge_app* app, int gamepad);
/* Device name, or "" when the slot is empty. Valid until the next frame. */
MGE_C_API const char* mge_input_gamepad_name(mge_app* app, int gamepad);
MGE_C_API bool mge_input_gamepad_button_down(mge_app* app, int gamepad, const char* button);
MGE_C_API bool mge_input_gamepad_button_pressed(mge_app* app, int gamepad, const char* button);
MGE_C_API bool mge_input_gamepad_button_released(mge_app* app, int gamepad, const char* button);
MGE_C_API float mge_input_gamepad_axis(mge_app* app, int gamepad, const char* axis);
MGE_C_API void mge_input_gamepad_stick(mge_app* app, int gamepad, bool left, float* x, float* y);
/* Rumble with intensities in [0, 1]; false without a window/platform or when the slot is empty. */
MGE_C_API bool mge_input_gamepad_rumble(mge_app* app, int gamepad, float low_frequency, float high_frequency,
                                        uint32_t duration_ms);
/* Keyboard/mouse or gamepad, whichever had the last real input (for button prompts). */
MGE_C_API mge_input_device mge_input_last_device(mge_app* app);
MGE_C_API int mge_input_last_gamepad(mge_app* app);

/* Adds a gamepad button to an action (alongside its key; either one triggers it). */
MGE_C_API mge_result mge_input_bind_action_gamepad(mge_app* app, const char* action, int gamepad,
                                                   const char* button);
/* Adds a gamepad axis to an axis binding: value = axis * scale, summed with the keys and clamped to [-1, 1].
 */
MGE_C_API mge_result mge_input_bind_axis_gamepad(mge_app* app, const char* axis, int gamepad,
                                                 const char* gamepad_axis, float scale);

/**
 * Injects a key press or release for testing purposes (headless test injection).
 */
MGE_C_API void mge_test_inject_key(mge_app* app, const char* key_name, bool down);
/* Gamepad injection for tests: works headless too. Edges (pressed/released) last one frame. */
MGE_C_API void mge_test_inject_gamepad(mge_app* app, int gamepad, bool connected, const char* name);
MGE_C_API void mge_test_inject_gamepad_button(mge_app* app, int gamepad, const char* button, bool down);
MGE_C_API void mge_test_inject_gamepad_axis(mge_app* app, int gamepad, const char* axis, float value);

/* --- ECS --- */
typedef struct mge_transform {
    float position[3];
    float rotation[4]; /* xyzw quaternion */
    float scale[3];
} mge_transform;

typedef struct mge_camera {
    float fov_y;
    float near_plane;
    float far_plane;
    bool is_orthographic;
    float ortho_size;
} mge_camera;

typedef struct mge_character_controller {
    int32_t mode; /* 0 = walk, 1 = fly */
    float speed;
    float jump_speed;
    float gravity;
    bool is_grounded;
} mge_character_controller;

typedef struct mge_rigid_body {
    float velocity[3];
    float mass;
    float restitution;
    float gravity_scale;
    bool use_gravity;
    bool is_kinematic;
} mge_rigid_body;

MGE_C_API mge_entity mge_entity_create(mge_app* app);
MGE_C_API void mge_entity_destroy(mge_app* app, mge_entity entity);
MGE_C_API bool mge_entity_is_valid(mge_app* app, mge_entity entity);

/* Built-in components */
MGE_C_API mge_result mge_transform_set(mge_app* app, mge_entity entity, const mge_transform* transform);
MGE_C_API mge_result mge_transform_get(mge_app* app, mge_entity entity, mge_transform* out_transform);
MGE_C_API bool mge_transform_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_transform_remove(mge_app* app, mge_entity entity);

MGE_C_API mge_result mge_camera_set(mge_app* app, mge_entity entity, const mge_camera* camera);
MGE_C_API mge_result mge_camera_get(mge_app* app, mge_entity entity, mge_camera* out_camera);
MGE_C_API bool mge_camera_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_camera_remove(mge_app* app, mge_entity entity);

MGE_C_API mge_result mge_character_controller_set(mge_app* app, mge_entity entity,
                                                  const mge_character_controller* controller);
MGE_C_API mge_result mge_character_controller_get(mge_app* app, mge_entity entity,
                                                  mge_character_controller* out_controller);
MGE_C_API bool mge_character_controller_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_character_controller_remove(mge_app* app, mge_entity entity);

MGE_C_API mge_result mge_rigid_body_set(mge_app* app, mge_entity entity, const mge_rigid_body* body);
MGE_C_API mge_result mge_rigid_body_get(mge_app* app, mge_entity entity, mge_rigid_body* out_body);
MGE_C_API bool mge_rigid_body_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_rigid_body_remove(mge_app* app, mge_entity entity);

/* Runtime (dynamic) components */
MGE_C_API mge_component_id mge_component_register(mge_app* app, const char* name, size_t size, size_t align);
/**
 * Pointers returned by mge_component_add and mge_component_get or passed to
 * mge_component_each remain valid when adding components. Removing a component
 * (mge_component_remove) or destroying an entity (mge_entity_destroy) invalidates pointers
 * to that component and to the one that was last in its pool.
 * Entities created or modified during mge_component_each are not visited in that pass;
 * destroyed entities or entities without the component are safely skipped.
 */
MGE_C_API void* mge_component_add(mge_app* app, mge_entity entity, mge_component_id comp_id);
/**
 * Returns a pointer to the component memory, or NULL if it does not exist.
 * Pointers remain valid when adding components; removing a component or destroying
 * an entity invalidates pointers to that component and to the one that was last in its pool.
 */
MGE_C_API void* mge_component_get(mge_app* app, mge_entity entity, mge_component_id comp_id);
MGE_C_API bool mge_component_has(mge_app* app, mge_entity entity, mge_component_id comp_id);
MGE_C_API void mge_component_remove(mge_app* app, mge_entity entity, mge_component_id comp_id);
/**
 * Iterates over entities that have all the specified components.
 * Pointers passed to the callback remain valid when adding components; removing a
 * component or destroying an entity invalidates pointers to that component and to the one
 * that was last in its pool. Entities created during iteration are not visited in that pass.
 */
MGE_C_API void mge_component_each(mge_app* app, const mge_component_id* comp_ids, size_t comp_count,
                                  void (*callback)(mge_entity entity, void** components, void* user_data),
                                  void* user_data);

/* Scenes and saves with runtime components (#208) */
/** Field types for mge_component_add_field. MGE_FIELD_ENTITY is an mge_entity (remapped on load). */
typedef enum mge_field_type {
    MGE_FIELD_BOOL = 0,
    MGE_FIELD_I32,
    MGE_FIELD_U32,
    MGE_FIELD_I64,
    MGE_FIELD_F32,
    MGE_FIELD_F64,
    MGE_FIELD_VEC2, /* float[2] */
    MGE_FIELD_VEC3, /* float[3] */
    MGE_FIELD_VEC4, /* float[4] */
    MGE_FIELD_QUAT, /* float[4]: x, y, z, w */
    MGE_FIELD_ENTITY
} mge_field_type;
/**
 * Describes one field of a runtime component so scenes and saves include it, e.g.
 *   mge_component_add_field(app, health_id, "current", MGE_FIELD_F32, offsetof(Health, current));
 * Fails (false + mge_last_error) when the field does not fit in the component.
 */
MGE_C_API bool mge_component_add_field(mge_app* app, mge_component_id comp_id, const char* name,
                                       mge_field_type type, size_t offset);
/**
 * Saves every entity with a reflected component – Transform, Camera, CharacterController, RigidBody and the
 * runtime components described with mge_component_add_field – as an mge-scene JSON file (atomic write).
 */
MGE_C_API mge_result mge_scene_save(mge_app* app, const char* path);
/**
 * Adds the entities of a scene file to the world (entity references are remapped). Returns the number of
 * entities created, or -1 on error (mge_last_error). Unknown components are skipped with a logged warning.
 */
MGE_C_API int mge_scene_load(mge_app* app, const char* path);

/* Systems */
typedef enum mge_system_phase {
    MGE_PHASE_FIXED = 0,
    MGE_PHASE_UPDATE = 1,
    MGE_PHASE_RENDER = 2
} mge_system_phase;

MGE_C_API mge_result mge_system_add(mge_app* app, mge_system_phase phase, const char* name,
                                    void (*fn)(mge_app* app, float dt, void* user_data), void* user_data);

/* --- Procgen & Meshes --- */
MGE_C_API mge_mesh* mge_mesh_create_cube(mge_app* app, float size);
MGE_C_API mge_mesh* mge_mesh_create_sphere(mge_app* app, float radius, int rings, int sectors);
MGE_C_API mge_mesh* mge_mesh_create_plane(mge_app* app, float width, float depth);
MGE_C_API mge_mesh* mge_mesh_create_cylinder(mge_app* app, float radius, float height, int sectors);
MGE_C_API mge_mesh* mge_mesh_upload(mge_app* app, const float* vertices, size_t vertex_count,
                                    const uint32_t* indices, size_t index_count);
MGE_C_API void mge_mesh_destroy(mge_mesh* mesh);

/* --- Rendering --- */
typedef struct mge_lighting {
    float sun_dir[3];
    float sun_color[3];
    float sun_intensity;
    float sky_ambient[3];
    float ground_ambient[3];
    float fog_color[3];
    float fog_density;
} mge_lighting;

MGE_C_API void mge_renderer_draw_mesh(mge_app* app, mge_mesh* mesh, const float model[16],
                                      const float color[4]);
MGE_C_API void mge_renderer_set_lighting(mge_app* app, const mge_lighting* lighting);
MGE_C_API void mge_renderer_set_camera(mge_app* app, const float view[16], const float proj[16]);
MGE_C_API void mge_sky_set_time_of_day(mge_app* app, float hour);
MGE_C_API void mge_sky_advance_time(mge_app* app, float hours);

/* --- 2D UI & Text --- */
MGE_C_API void mge_ui_rect(mge_app* app, float x, float y, float w, float h, const float color[4]);
MGE_C_API void mge_ui_rect_outline(mge_app* app, float x, float y, float w, float h, const float color[4],
                                   float thickness);
MGE_C_API void mge_ui_line(mge_app* app, float x0, float y0, float x1, float y1, const float color[4],
                           float thickness);
MGE_C_API void mge_ui_text(mge_app* app, float x, float y, const char* text, float scale,
                           const float color[4]);

MGE_C_API mge_texture* mge_texture_create_rgba(mge_app* app, int width, int height, const uint8_t* pixels);
MGE_C_API void mge_texture_destroy(mge_texture* texture);
MGE_C_API void mge_ui_image(mge_app* app, mge_texture* texture, float x, float y, float w, float h,
                            const float color[4]);

/* --- Immediate-mode UI toolkit (#378, ADR 0008) ---
 * Menus and HUDs with layout, focus and keyboard/gamepad navigation (arrows / D-pad move, Enter / Space /
 * South confirm, Escape / East back). Build it every frame in on_render: mge_ui_begin, panels and widgets,
 * mge_ui_end (which draws it). Coordinates are logical pixels, y down. Widget ids are their labels;
 * "Play##menu" shows "Play" with a distinct id. Calls outside begin/end are ignored. */
typedef enum mge_ui_anchor {
    MGE_UI_TOP_LEFT = 0,
    MGE_UI_TOP,
    MGE_UI_TOP_RIGHT,
    MGE_UI_LEFT,
    MGE_UI_CENTER,
    MGE_UI_RIGHT,
    MGE_UI_BOTTOM_LEFT,
    MGE_UI_BOTTOM,
    MGE_UI_BOTTOM_RIGHT
} mge_ui_anchor;

/* width/height <= 0: the window's logical size (required headless). */
MGE_C_API void mge_ui_begin(mge_app* app, float width, float height);
MGE_C_API void mge_ui_end(mge_app* app);
MGE_C_API void mge_ui_set_scale(mge_app* app, float scale);
/* Panel with a background; children stack vertically. A 0 width/height fits the content. */
MGE_C_API void mge_ui_begin_panel(mge_app* app, const char* id, float x, float y, float width, float height);
MGE_C_API void mge_ui_begin_panel_anchored(mge_app* app, const char* id, mge_ui_anchor anchor, float width,
                                           float height);
MGE_C_API void mge_ui_end_panel(mge_app* app);
MGE_C_API void mge_ui_begin_row(mge_app* app);
MGE_C_API void mge_ui_begin_column(mge_app* app);
MGE_C_API void mge_ui_end_layout(mge_app* app);
MGE_C_API void mge_ui_spacer(mge_app* app, float pixels);
MGE_C_API void mge_ui_label(mge_app* app, const char* text);
/* True on the frame it is clicked or confirmed. */
MGE_C_API bool mge_ui_button(mge_app* app, const char* label);
/* These return true when they changed *value. */
MGE_C_API bool mge_ui_toggle(mge_app* app, const char* label, bool* value);
MGE_C_API bool mge_ui_slider(mge_app* app, const char* label, float* value, float min, float max, float step);
/* Single-line input editing a NUL-terminated buffer (at most capacity - 1 bytes). */
MGE_C_API bool mge_ui_text_field(mge_app* app, const char* label, char* buffer, size_t capacity);
MGE_C_API void mge_ui_progress_bar(mge_app* app, float fraction, const char* overlay);
MGE_C_API bool mge_ui_back_pressed(mge_app* app);
/* The mouse is over a panel (ignore the click in the game) / a text field has the focus. */
MGE_C_API bool mge_ui_wants_mouse(mge_app* app);
MGE_C_API bool mge_ui_wants_text_input(mge_app* app);
/* Draw commands of the last frame (for tests). */
MGE_C_API size_t mge_ui_command_count(mge_app* app);

/* --- Audio --- */
typedef enum mge_sfx_preset {
    MGE_SFX_JUMP = 0,
    MGE_SFX_COIN = 1,
    MGE_SFX_HURT = 2,
    MGE_SFX_EXPLOSION = 3,
    MGE_SFX_POWER_UP = 4,
    MGE_SFX_CLICK = 5
} mge_sfx_preset;

typedef struct mge_sfx_params {
    int32_t wave_type; /* 0: Square, 1: Saw, 2: Sine, 3: Noise, 4: Triangle */
    float attack_time;
    float sustain_time;
    float sustain_punch;
    float decay_time;
    float start_frequency;
    float min_frequency;
    float slide;
    float delta_slide;
    float square_duty;
    float duty_sweep;
    float vibrato_depth;
    float vibrato_speed;
    float change_amount;
    float change_speed;
    float lp_filter_cutoff;
    float lp_filter_sweep;
    float lp_filter_resonance;
    float hp_filter_cutoff;
    float hp_filter_sweep;
    float phaser_offset;
    float phaser_sweep;
    float repeat_speed;
} mge_sfx_params;

MGE_C_API mge_audio_sample* mge_audio_sfx_create_preset(mge_app* app, mge_sfx_preset preset, uint32_t seed);
MGE_C_API mge_audio_sample* mge_audio_sfx_create_custom(mge_app* app, const mge_sfx_params* params);
MGE_C_API mge_audio_sample* mge_audio_sample_load_wav(mge_app* app, const char* file_path);
MGE_C_API void mge_audio_sample_destroy(mge_audio_sample* sample);
MGE_C_API size_t mge_audio_sample_frame_count(const mge_audio_sample* sample);
MGE_C_API float mge_audio_sample_rms(const mge_audio_sample* sample);

MGE_C_API mge_sound_instance mge_audio_play(mge_app* app, mge_audio_sample* sample, float gain, float pan);
MGE_C_API void mge_audio_song_play(mge_app* app, const char* song_name, float fade_seconds);
MGE_C_API void mge_audio_song_stop(mge_app* app, float fade_seconds);
MGE_C_API void mge_audio_set_master_volume(mge_app* app, float volume);
MGE_C_API void mge_audio_set_sfx_volume(mge_app* app, float volume);
MGE_C_API void mge_audio_set_music_volume(mge_app* app, float volume);
MGE_C_API void mge_audio_set_mute(mge_app* app, bool mute);

/* --- Voxel & Physics --- */
typedef struct mge_block_desc {
    const char* name;
    bool is_solid;
    bool is_opaque;
    float color[4];
} mge_block_desc;

typedef mge_block_id (*mge_voxel_generator_fn)(int32_t x, int32_t y, int32_t z, void* user_data);

typedef struct mge_voxel_raycast_hit {
    int32_t block[3];
    int32_t normal[3];
    float distance;
    mge_block_id block_id;
    float point[3];
} mge_voxel_raycast_hit;

MGE_C_API mge_block_registry* mge_block_registry_create(mge_app* app);
MGE_C_API mge_block_id mge_block_register(mge_block_registry* reg, const mge_block_desc* desc);
MGE_C_API void mge_block_registry_destroy(mge_block_registry* reg);

MGE_C_API mge_voxel_world* mge_voxel_world_create(mge_app* app, mge_block_registry* reg,
                                                  mge_voxel_generator_fn generator, void* user_data);
MGE_C_API void mge_voxel_world_destroy(mge_voxel_world* world);

MGE_C_API mge_block_id mge_voxel_world_get_block(mge_voxel_world* world, int32_t x, int32_t y, int32_t z);
MGE_C_API bool mge_voxel_world_set_block(mge_voxel_world* world, int32_t x, int32_t y, int32_t z,
                                         mge_block_id block);
MGE_C_API bool mge_voxel_world_raycast(mge_voxel_world* world, const float origin[3], const float dir[3],
                                       float max_dist, mge_voxel_raycast_hit* out_hit);

/* --- Localization (#378, headless) ---
 * CSV tables "key,en,es,…". Strings returned are owned by the table and valid until the next call on it. */
typedef struct mge_localization mge_localization;

MGE_C_API mge_localization* mge_localization_create(void);
MGE_C_API void mge_localization_destroy(mge_localization* loc);
/* Adds the CSV's languages and keys (later loads override). False + mge_last_error on malformed CSV. */
MGE_C_API bool mge_localization_load_csv(mge_localization* loc, const char* csv);
/* Path relative to the asset root (or absolute); asset packs first. */
MGE_C_API bool mge_localization_load_csv_file(mge_localization* loc, const char* path);
MGE_C_API void mge_localization_set_language(mge_localization* loc, const char* language);
MGE_C_API const char* mge_localization_language(const mge_localization* loc);
/* Text in the current language, else the fallback language ("en"), else the key itself. */
MGE_C_API const char* mge_tr(mge_localization* loc, const char* key);
/* Plural: key.one / key.few / key.other… for count in the current language; {n} is replaced by count. */
MGE_C_API const char* mge_tr_plural(mge_localization* loc, const char* key, int64_t count);

/* --- Dialogue (#378, ADR 0009: a Yarn Spinner subset, headless) ---
 * Load a script, start a node and call mge_dialogue_advance until MGE_DIALOGUE_END; on OPTIONS pick one with
 * mge_dialogue_choose, then advance. Strings returned are valid until the next call on the same dialogue. */
typedef struct mge_dialogue mge_dialogue;

typedef enum mge_dialogue_step {
    MGE_DIALOGUE_LINE = 0,
    MGE_DIALOGUE_OPTIONS = 1,
    MGE_DIALOGUE_COMMAND = 2,
    MGE_DIALOGUE_END = 3
} mge_dialogue_step;

/* Parses a script (several nodes). NULL + mge_last_error ("line N: …") on a syntax error. */
MGE_C_API mge_dialogue* mge_dialogue_create(const char* script);
/* The same from a file under the asset root (asset packs first). */
MGE_C_API mge_dialogue* mge_dialogue_load(const char* path);
MGE_C_API void mge_dialogue_destroy(mge_dialogue* dialogue);
MGE_C_API bool mge_dialogue_has_node(const mge_dialogue* dialogue, const char* node);
/* Starts at a node (variables are kept); false if it does not exist. */
MGE_C_API bool mge_dialogue_start(mge_dialogue* dialogue, const char* node);
MGE_C_API mge_dialogue_step mge_dialogue_advance(mge_dialogue* dialogue);
MGE_C_API mge_dialogue_step mge_dialogue_current_step(const mge_dialogue* dialogue);
MGE_C_API const char* mge_dialogue_line_text(mge_dialogue* dialogue);
MGE_C_API const char* mge_dialogue_line_speaker(mge_dialogue* dialogue); /* "" for narration */
MGE_C_API const char* mge_dialogue_line_id(mge_dialogue* dialogue);      /* From #line:id, or "" */
MGE_C_API size_t mge_dialogue_option_count(const mge_dialogue* dialogue);
MGE_C_API const char* mge_dialogue_option_text(mge_dialogue* dialogue, size_t index);
/* False when the option's <<if>> failed (grey it out or hide it). */
MGE_C_API bool mge_dialogue_option_available(const mge_dialogue* dialogue, size_t index);
MGE_C_API mge_result mge_dialogue_choose(mge_dialogue* dialogue, size_t index);
/* A <<command args>> for the game: its name and its arguments (split on spaces, quotes kept together). */
MGE_C_API const char* mge_dialogue_command_name(mge_dialogue* dialogue);
MGE_C_API size_t mge_dialogue_command_arg_count(const mge_dialogue* dialogue);
MGE_C_API const char* mge_dialogue_command_arg(mge_dialogue* dialogue, size_t index);
/* Variables ($name without the '$'), shared with the script */
MGE_C_API void mge_dialogue_set_number(mge_dialogue* dialogue, const char* variable, double value);
MGE_C_API void mge_dialogue_set_bool(mge_dialogue* dialogue, const char* variable, bool value);
MGE_C_API void mge_dialogue_set_string(mge_dialogue* dialogue, const char* variable, const char* value);
MGE_C_API double mge_dialogue_get_number(const mge_dialogue* dialogue, const char* variable);
MGE_C_API bool mge_dialogue_get_bool(const mge_dialogue* dialogue, const char* variable);
MGE_C_API const char* mge_dialogue_get_string(mge_dialogue* dialogue, const char* variable);
MGE_C_API int32_t mge_dialogue_visit_count(const mge_dialogue* dialogue, const char* node);
/* Lines and options with a #line:id are looked up in `loc` (NULL turns it off). loc must outlive the
 * dialogue or be cleared first. */
MGE_C_API void mge_dialogue_set_localization(mge_dialogue* dialogue, const mge_localization* loc);
/* Mid-conversation state as JSON (node, position, variables, visits); restore re-presents the current line or
 * options and returns false (state unchanged) when it does not match the script. */
MGE_C_API const char* mge_dialogue_save(mge_dialogue* dialogue);
MGE_C_API bool mge_dialogue_restore(mge_dialogue* dialogue, const char* json);

#ifdef __cplusplus
}
#endif

#endif /* MGE_C_H */
// NOLINTEND(readability-identifier-naming)
