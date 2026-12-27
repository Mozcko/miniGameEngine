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

/* --- Crash reports (#539) ---
 * When the program dies, or at the first fatal error of the engine: a text file with the reason, the stack,
 * the last log messages and the notes of the game. `mge crash <file>` shows functions and lines. */

/* The folder of the player for saves and settings, created if missing. NULL: it can't be found. Valid until
 * the next call. */
MGE_C_API const char* mge_user_data_path(const char* organization, const char* application);
/* As early as possible, on the main thread. directory: created when there is something to write. max_reports:
 * the oldest are deleted (0: none). signals: false for a host with handlers of its own (then only fatal
 * errors, and what mge_crash_reports_write writes). */
MGE_C_API mge_result mge_crash_reports_install(const char* directory, const char* application,
                                               int max_reports, bool signals);
MGE_C_API void mge_crash_reports_remove(void);
/* A line of the report: the level, the seed... Up to 32 keys; NULL or "" removes one */
MGE_C_API void mge_crash_reports_note(const char* key, const char* value);
/* Writes one now, for errors that the game catches. Its path, valid until the next call; NULL: not installed
 */
MGE_C_API const char* mge_crash_reports_write(const char* reason);
/* The newest one in a directory, to tell the player about it; NULL: there are none. Valid until the next call
 */
MGE_C_API const char* mge_crash_reports_newest(const char* directory);

/* --- Platform services (#538) ---
 * What a store gives a game: achievements, statistics, leaderboards, files in the cloud, presence and
 * overlay. Behind them is Steam, if the engine was built with its SDK (-DMGE_STEAMWORKS_SDK) and it is
 * running, or a folder of this machine. They don't need an app; main thread only.
 */
typedef struct mge_services mge_services;

typedef struct mge_achievement {
    const char* id; /* As in the store */
    const char* title;
    const char* description;
    const char*
        stat; /* It unlocks by itself when this statistic reaches the goal; NULL: only when asked to */
    double goal;
} mge_achievement;

typedef struct mge_services_params {
    size_t struct_size;
    const char* directory; /* For the local ones, usually in mge_user_data_path; NULL: nothing is kept */
    const mge_achievement* achievements; /* Those of the game (copied); none: every id is taken as good */
    int achievement_count;
    const char* player_name; /* For the local ones: "Player", "en" */
    const char* language;
    uint32_t steam_app_id; /* 0: Steam isn't tried */
} mge_services_params;

typedef enum mge_score_order {
    MGE_SCORE_HIGHER_IS_BETTER = 0,
    MGE_SCORE_LOWER_IS_BETTER = 1
} mge_score_order;
typedef enum mge_score_view {
    MGE_SCORES_TOP = 0,
    MGE_SCORES_AROUND_PLAYER = 1,
    MGE_SCORES_FRIENDS = 2
} mge_score_view;
typedef enum mge_overlay_page {
    MGE_OVERLAY_FRIENDS = 0,
    MGE_OVERLAY_ACHIEVEMENTS = 1,
    MGE_OVERLAY_COMMUNITY = 2,
    MGE_OVERLAY_SETTINGS = 3
} mge_overlay_page;
typedef enum mge_service_event_kind {
    MGE_SERVICE_ACHIEVEMENT_UNLOCKED = 0, /* name */
    MGE_SERVICE_SCORE_SUBMITTED = 1,      /* Of request; name: the board, rank: that of the player now */
    MGE_SERVICE_SCORES_RECEIVED = 2,      /* Of request; name: the board, score_count */
    MGE_SERVICE_OVERLAY_SHOWN = 3,        /* A good moment for a pause */
    MGE_SERVICE_OVERLAY_HIDDEN = 4
} mge_service_event_kind;

/* Strings of both are valid until the next mge_services_update */
typedef struct mge_service_event {
    mge_service_event_kind kind;
    const char* name;
    uint32_t request;
    bool ok;  /* false: the request failed: no connection, no such board... */
    int rank; /* 0: unknown */
    int score_count;
} mge_service_event;
typedef struct mge_score_entry {
    int rank; /* From 1 */
    int score;
    const char* player;
    bool self;
} mge_score_entry;

MGE_C_API void mge_services_params_default(mge_services_params* params);
/* params: NULL = the default ones. NULL: a wrong argument */
MGE_C_API mge_services* mge_services_create(const mge_services_params* params);
MGE_C_API void mge_services_destroy(mge_services* services);              /* Saves what is missing */
MGE_C_API const char* mge_services_backend(const mge_services* services); /* "local" or "steam" */
/* It shows its own messages, such as those of achievements; otherwise that is for the game */
MGE_C_API bool mge_services_has_overlay(const mge_services* services);
/* Each frame. Collects what has happened and saves what has changed */
MGE_C_API void mge_services_update(mge_services* services, float dt);
/* Of the last update */
MGE_C_API int mge_services_event_count(const mge_services* services);
MGE_C_API bool mge_services_get_event(const mge_services* services, int index, mge_service_event* out);
MGE_C_API bool mge_services_get_score(const mge_services* services, int event, int index,
                                      mge_score_entry* out);

/* Strings: valid until the next call of the same function */
MGE_C_API const char* mge_services_player_id(mge_services* services);
MGE_C_API const char* mge_services_player_name(mge_services* services);
MGE_C_API const char* mge_services_language(mge_services* services); /* "en", "es", "pt-BR"... */
MGE_C_API void mge_services_set_player_name(mge_services* services,
                                            const char* name); /* Only the local ones */

MGE_C_API mge_result mge_services_unlock(mge_services* services, const char* achievement);
MGE_C_API bool mge_services_unlocked(const mge_services* services, const char* achievement);
/* Locks the achievements again and puts the statistics at 0 */
MGE_C_API void mge_services_reset_progress(mge_services* services);
MGE_C_API double mge_services_stat(const mge_services* services,
                                   const char* name); /* 0 if it was never set */
MGE_C_API mge_result mge_services_set_stat(mge_services* services, const char* name, double value);
MGE_C_API mge_result mge_services_add_to_stat(mge_services* services, const char* name, double by);

/* One entry for each player, the best. They return the number of an event that comes later, 0: a wrong
 * argument */
MGE_C_API uint32_t mge_services_submit_score(mge_services* services, const char* board, int score,
                                             mge_score_order order);
MGE_C_API uint32_t mge_services_request_scores(mge_services* services, const char* board, mge_score_view view,
                                               int count);

/* Small files that follow the player to other machines: "slot1.sav", "saves/slot1.sav" */
MGE_C_API mge_result mge_services_write_file(mge_services* services, const char* name, const void* data,
                                             size_t size);
/* NULL: there is none. Valid until the next call */
MGE_C_API const void* mge_services_read_file(mge_services* services, const char* name, size_t* out_size);
MGE_C_API mge_result mge_services_delete_file(mge_services* services, const char* name);
MGE_C_API int mge_services_file_count(mge_services* services); /* Also makes the list for the next one */
MGE_C_API const char* mge_services_file_name(const mge_services* services, int index);

/* What friends see, by the keys of the store; value NULL or "": no more */
MGE_C_API void mge_services_set_presence(mge_services* services, const char* key, const char* value);
MGE_C_API bool mge_services_open_overlay(mge_services* services,
                                         mge_overlay_page page); /* false: there is none */
MGE_C_API bool mge_services_open_url(mge_services* services, const char* url);
MGE_C_API mge_result
mge_services_sync(mge_services* services); /* Saves now; update does it, too, in a moment */
/* At the start of main(): true = Steam is starting the game again, quit */
MGE_C_API bool mge_restart_through_steam(uint32_t app_id);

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

/* --- Replays (#537) ---
 * The input and the time of each frame in a file; played back, the game does the same again. Any game,
 * without code: MGE_RECORD=<file> ./game and then `mge replay <file>`. */

typedef enum mge_replay_mode {
    MGE_REPLAY_OFF = 0,
    MGE_REPLAY_RECORDING = 1,
    MGE_REPLAY_PLAYING = 2
} mge_replay_mode;

/* In on_init. The file has what was recorded up to a crash. */
MGE_C_API mge_result mge_replay_record(mge_app* app, const char* path);
/* In on_init. The application stops at its end, and mge_app_run returns 1 if the state was another in some
 * frame. real_time: as fast as it was, to watch it; if not, as fast as it can. */
MGE_C_API mge_result mge_replay_play(mge_app* app, const char* path, bool real_time);
MGE_C_API mge_replay_mode mge_replay_get_mode(mge_app* app);
/* Something that is different each time: a seed, the date. Recording or without a replay this returns `now`;
 * playing, what it was then. Ask in the same order for the same name. */
MGE_C_API uint64_t mge_replay_value(mge_app* app, const char* name, uint64_t now);
/* In on_fixed_update or on_update: this is part of the state that is compared after each frame, for a game
 * that keeps it outside of entities. As many times as needed; plain values, without pointers or padding.
 * Without any call, what is compared is the mge_transform of every entity. */
MGE_C_API void mge_replay_add_state(mge_app* app, const void* data, size_t size);
/* Recorded or played so far, and those of the file that is played */
MGE_C_API uint64_t mge_replay_frame(mge_app* app);
MGE_C_API uint64_t mge_replay_frame_count(mge_app* app);
/* The first frame that had another state (from 1), or 0 */
MGE_C_API uint64_t mge_replay_diverged_at(mge_app* app);

/* --- Loops on several threads ---
 * Calls fn(first, last, user_data) for blocks of `grain` items (fewer in the last one) from 0 to count, on
 * this thread and on worker threads, and returns when all are done. The blocks are the same however many
 * threads there are, but not their order. Several run at once: each one should only write what belongs to its
 * items, and not call other functions of this API. A good block takes from some 5 microseconds to a tenth of
 * the loop. */
typedef void (*mge_loop_fn)(size_t first, size_t last, void* user_data);
MGE_C_API mge_result mge_parallel_for(mge_app* app, size_t count, size_t grain, mge_loop_fn fn,
                                      void* user_data);

/* --- Input ---
 * Key names (case and underscores don't matter): A-Z, 0-9, F1-F12, Space, Enter, Escape, Tab, Backspace, Up,
 * Down, Left, Right, LeftShift, RightShift, LeftCtrl, RightCtrl, LeftAlt, RightAlt (also Esc, Return, Shift,
 * Ctrl, Alt) and MouseLeft, MouseMiddle, MouseRight, MouseX1, MouseX2. Binding an unknown name returns
 * MGE_ERROR_INVALID_ARGUMENT. */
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
    MGE_INPUT_DEVICE_GAMEPAD = 1,
    MGE_INPUT_DEVICE_TOUCH = 2 /* Show the controls on the screen */
} mge_input_device;

/* The control of an action to put in a sentence (#548), on the device that was used last: "E", "Space", "A",
 * or "Cross" with a gamepad of PlayStation. The name of the action when nothing is bound to it, or with the
 * fingers. Valid until the next call. The picture of it: mge_ui_action_glyph. */
MGE_C_API const char* mge_input_action_label(mge_app* app, const char* action);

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

/* Presses or releases a key or mouse button for tests: works headless too, and reaches the UI. Edges
 * (pressed/released) last one frame. */
MGE_C_API void mge_test_inject_key(mge_app* app, const char* key_name, bool down);
/* Gamepad injection for tests: works headless too. Edges (pressed/released) last one frame. */
MGE_C_API void mge_test_inject_gamepad(mge_app* app, int gamepad, bool connected, const char* name);
MGE_C_API void mge_test_inject_gamepad_button(mge_app* app, int gamepad, const char* button, bool down);
MGE_C_API void mge_test_inject_gamepad_axis(mge_app* app, int gamepad, const char* axis, float value);
/* A finger that is there from now on or that moved, or (down = false) that is lifted */
MGE_C_API void mge_test_inject_touch(mge_app* app, uint64_t id, float x, float y, bool down);

/* --- Fingers on the screen (#536) ---
 * Pixels of the window, y pointing down, like the mouse. The first finger moves the mouse, too, so a UI made
 * for the mouse works. Sticks and buttons for the thumbs: mge_ui_touch_stick, mge_ui_touch_button. */

typedef struct mge_touch {
    uint64_t id; /* The same until it is lifted */
    float x, y;
    float start_x, start_y;
    float delta_x, delta_y; /* This frame */
    float pressure;
    bool began;     /* This frame. A quick tap begins and ends in the same one. */
    bool ended;     /* This frame; it isn't there in the next one */
    bool cancelled; /* Ended because the system took it: not a tap */
} mge_touch;

MGE_C_API int mge_input_touch_count(mge_app* app);
/* In the order in which they began. False: no such finger */
MGE_C_API bool mge_input_touch_get(mge_app* app, int index, mge_touch* out);
/* To try a game for phones with the mouse: the left button is a finger and, with Ctrl held, there is a second
 * one on the other side of the middle of the window. MGE_MOUSE_TOUCH=1 does the same. */
MGE_C_API void mge_input_set_mouse_touch(mge_app* app, bool on);

typedef enum mge_gesture_type {
    MGE_GESTURE_TAP = 0,
    MGE_GESTURE_LONG_PRESS = 1, /* Told once, while the finger is down */
    MGE_GESTURE_SWIPE = 2       /* A quick movement, told when the finger is lifted */
} mge_gesture_type;

typedef struct mge_gesture {
    mge_gesture_type type;
    int taps; /* 1, 2 for a double tap... The first one was told as a tap, too */
    uint64_t touch;
    float x, y; /* Where it ended */
    float start_x, start_y;
    float seconds;
    float direction_x, direction_y; /* Swipe: 1, 0 right; -1, 0 left; 0, 1 down; 0, -1 up */
    float velocity_x, velocity_y;   /* Pixels per second */
} mge_gesture;

/* Pixels: on a phone, a finger covers about 40 */
typedef struct mge_gesture_settings {
    float slop;          /* A finger that moved less than this is still */
    float rotation_slop; /* Radians, before two fingers turn */
    float tap_seconds, double_tap_seconds, double_tap_distance;
    float long_press_seconds;
    float swipe_distance, swipe_seconds;
} mge_gesture_settings;

/* What the fingers did this frame, to move, zoom and turn something with them */
typedef struct mge_touch_transform {
    int fingers;
    float center_x, center_y;
    float pan_x, pan_y;
    float scale;    /* Pinch: multiply the zoom by it */
    float rotation; /* Radians, clockwise */
} mge_touch_transform;

/* Of this frame. Fingers on the controls and panels of the UI don't count. */
MGE_C_API int mge_gesture_count(mge_app* app);
MGE_C_API bool mge_gesture_get(mge_app* app, int index, mge_gesture* out);
MGE_C_API void mge_gesture_get_transform(mge_app* app, mge_touch_transform* out);
MGE_C_API void mge_gesture_get_settings(mge_app* app, mge_gesture_settings* out);
MGE_C_API void mge_gesture_set_settings(mge_app* app, const mge_gesture_settings* settings);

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
/**
 * Keeps the entities that have all of these components (two or more) together, in the same order in the
 * memory of each one: mge_component_each over exactly these, in any order, then takes less time. Call it
 * once, in on_init, for the sets that the game visits most. A component can be in one group; an error leaves
 * everything as it was. Pointers to a component in a group are valid only until a component of the group is
 * added to any entity that doesn't have it, or removed: get them again after that.
 */
MGE_C_API mge_result mge_component_group(mge_app* app, const mge_component_id* comp_ids, size_t comp_count);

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
/* The same with this many squares, 1 to 1024 each, such as for water with waves (mge_renderer_draw_water) */
MGE_C_API mge_mesh* mge_mesh_create_grid(mge_app* app, float width, float depth, int columns, int rows);
MGE_C_API mge_mesh* mge_mesh_create_cylinder(mge_app* app, float radius, float height, int sectors);
/* x y z positions and 3 indices per triangle: white, with smooth normals. It draws nothing if an index is out
 * of range. */
MGE_C_API mge_mesh* mge_mesh_upload(mge_app* app, const float* vertices, size_t vertex_count,
                                    const uint32_t* indices, size_t index_count);
/* An empty mesh whose shape changes every frame: see mge_soft_body_update_mesh. */
MGE_C_API mge_mesh* mge_mesh_create_dynamic(mge_app* app);
MGE_C_API void mge_mesh_destroy(mge_mesh* mesh);

/* --- glTF models and animation (#377) ---
 * Models load through the asset root and packs. With a GPU they are uploaded and drawn every frame by the
 * built-in renderer (after on_render's own draws, in the same pass); headless apps get the node tree, skins
 * and clips without GPU data, so instancing and animation still work. A model must outlive its instances:
 * mge_model_destroy destroys them. Animators and animation players step once per frame, before on_render. */
typedef struct mge_model mge_model;
typedef struct mge_animator_controller mge_animator_controller;

MGE_C_API mge_model* mge_model_load(mge_app* app, const char* path); /* .gltf or .glb; NULL on failure */
MGE_C_API mge_model* mge_model_load_memory(mge_app* app, const void* data, size_t size);
MGE_C_API void mge_model_destroy(mge_model* model);
MGE_C_API size_t mge_model_node_count(const mge_model* model);
MGE_C_API size_t mge_model_mesh_count(const mge_model* model);
/* Clips = the file's animations, in file order. */
MGE_C_API int32_t mge_model_clip_count(const mge_model* model);
MGE_C_API const char* mge_model_clip_name(const mge_model* model, int32_t clip);
MGE_C_API float mge_model_clip_duration(const mge_model* model, int32_t clip);
MGE_C_API int32_t mge_model_find_clip(const mge_model* model, const char* name); /* -1 if unknown */
/* Creates the model's entities under a new root entity (returned): move the root with mge_transform_set.
 * Destroying the root removes the whole instance (its nodes go before the next draw). */
MGE_C_API mge_entity mge_model_instantiate(mge_app* app, mge_model* model);
/* The entity of a named node in the instance rooted at `root` (MGE_NULL_ENTITY if none). */
MGE_C_API mge_entity mge_model_find_node(mge_app* app, mge_entity root, const char* name);

/* Plays one clip on every skinned or morphed node of an instance (pass its root) or on one node; replaces
 * an attached animator. */
MGE_C_API mge_result mge_animation_play(mge_app* app, mge_entity entity, int32_t clip, bool loop,
                                        float speed);
MGE_C_API void mge_animation_stop(mge_app* app, mge_entity entity);  /* Keeps the current pose */
MGE_C_API float mge_animation_time(mge_app* app, mge_entity entity); /* Seconds played */

/* Animator: a state machine of clips (one layer) built once, then attached to instances. */
typedef enum mge_animator_parameter_type {
    MGE_ANIMATOR_FLOAT = 0,
    MGE_ANIMATOR_BOOL = 1,
    MGE_ANIMATOR_TRIGGER = 2 /* A bool that the transition using it resets */
} mge_animator_parameter_type;

typedef enum mge_animator_condition {
    MGE_ANIMATOR_GREATER = 0, /* float > threshold */
    MGE_ANIMATOR_LESS = 1,    /* float < threshold */
    MGE_ANIMATOR_IS_TRUE = 2, /* bool or trigger set */
    MGE_ANIMATOR_IS_FALSE = 3
} mge_animator_condition;

MGE_C_API mge_animator_controller* mge_animator_controller_create(void);
MGE_C_API void mge_animator_controller_destroy(mge_animator_controller* controller);
MGE_C_API mge_result mge_animator_add_parameter(mge_animator_controller* controller, const char* name,
                                                mge_animator_parameter_type type);
/* Returns the state index (the first state is the default), or -1. duration = the clip's length
 * (mge_model_clip_duration). */
MGE_C_API int32_t mge_animator_add_state(mge_animator_controller* controller, const char* name, int32_t clip,
                                         float duration, float speed, bool loop);
/* A named event at `time` seconds into the state, reported once per crossing. */
MGE_C_API mge_result mge_animator_add_event(mge_animator_controller* controller, int32_t state, float time,
                                            const char* name);
MGE_C_API mge_result mge_animator_set_default_state(mge_animator_controller* controller, int32_t state);
/* from -1 = any state. duration = crossfade seconds; exit_time = normalized time to wait for (< 0 = none).
 * Returns the transition index, or -1. */
MGE_C_API int32_t mge_animator_add_transition(mge_animator_controller* controller, int32_t from, int32_t to,
                                              float duration, float exit_time);
MGE_C_API mge_result mge_animator_add_condition(mge_animator_controller* controller, int32_t transition,
                                                const char* parameter, mge_animator_condition op,
                                                float threshold);
/* Attaches a copy of the controller to an instance (root) or node; replaces a playing clip. */
MGE_C_API mge_result mge_animator_attach(mge_app* app, mge_entity entity,
                                         const mge_animator_controller* controller);
MGE_C_API void mge_animator_set_float(mge_app* app, mge_entity entity, const char* name, float value);
MGE_C_API void mge_animator_set_bool(mge_app* app, mge_entity entity, const char* name, bool value);
MGE_C_API void mge_animator_set_trigger(mge_app* app, mge_entity entity, const char* name);
MGE_C_API int32_t mge_animator_current_state(mge_app* app, mge_entity entity); /* -1 without an animator */
MGE_C_API const char* mge_animator_current_state_name(mge_app* app, mge_entity entity);
MGE_C_API float mge_animator_normalized_time(mge_app* app, mge_entity entity);
/* Events of the last step (valid until the next frame). */
MGE_C_API size_t mge_animator_event_count(mge_app* app, mge_entity entity);
MGE_C_API const char* mge_animator_event_name(mge_app* app, mge_entity entity, size_t index);

/* --- Acting (#541-#550) ---
 * What goes over the animation of a character. `entity` is the root of its model (mge_model_instantiate), or
 * any entity above its skinned and morphed nodes. On each joint or morph target the later ones win: clip or
 * animator, overlay, gestures, emotions, the mouth that speaks, blinks. They move each frame by themselves,
 * before on_render. MGE_ERROR_INVALID_HANDLE: the entity is gone.
 *
 *   mge_face_from_model(app, ana);                     Or mge_face_load(app, ana, "people/ana.face.json")
 *   mge_gestures_basic(app, ana, "head", "shoulder_l", "shoulder_r");
 *   mge_face_feel(app, ana, "angry", 0.6f, 0.35f);
 *   mge_gesture_play(app, ana, "nod", 1.0f, 0.0f);
 *   mge_lip_sync_speak(app, ana, track, 0.0f); */

/* How a clip goes over what is below */
typedef enum mge_layer_blend {
    MGE_BLEND_REPLACE = 0,           /* Instead of it, as much as the weight says */
    MGE_BLEND_ADDITIVE = 1,          /* On top: what the clip changes from its first frame */
    MGE_BLEND_ADDITIVE_FROM_REST = 2 /* What it changes from the rest pose of the skeleton */
} mge_layer_blend;

/* The overlay that the game directs: what it says stays until mge_overlay_clear, so clear it each frame and
 * say where each clip is now. joint: only this one and those below; NULL: all. */
MGE_C_API void mge_overlay_clear(mge_app* app, mge_entity entity);
MGE_C_API mge_result mge_overlay_play(mge_app* app, mge_entity entity, const char* clip, float time,
                                      bool loop, float weight, const char* joint, mge_layer_blend blend);
MGE_C_API mge_result mge_overlay_set_morph(mge_app* app, mge_entity entity, const char* target, float value,
                                           float weight);
/* Turns a joint a little more, in degrees around the axes of the character: x nods, y turns, z tilts */
MGE_C_API mge_result mge_overlay_turn_joint(mge_app* app, mge_entity entity, const char* joint,
                                            const float degrees[3]);

/* Gestures: short movements over whatever it is doing. A library adds to those that the character knows. */
/* A .gestures.json, relative to the asset root, also in packs; or its text */
MGE_C_API mge_result mge_gestures_load(mge_app* app, mge_entity entity, const char* path);
MGE_C_API mge_result mge_gestures_parse(mge_app* app, mge_entity entity, const char* json);
/* For any skeleton: "nod", "shake" and "tilt" with the head, "shrug" with the shoulders (NULL: without them)
 */
MGE_C_API mge_result mge_gestures_basic(mge_app* app, mge_entity entity, const char* head,
                                        const char* shoulder_left, const char* shoulder_right);
/* from: seconds of it that have passed. MGE_ERROR_NOT_FOUND: it doesn't know it, or has no such clip */
MGE_C_API mge_result mge_gesture_play(mge_app* app, mge_entity entity, const char* name, float weight,
                                      float from);
MGE_C_API void mge_gesture_stop(mge_app* app, mge_entity entity, const char* name);    /* NULL: all of them */
MGE_C_API bool mge_gesture_playing(mge_app* app, mge_entity entity, const char* name); /* NULL: any */

/* Faces: emotions, blinks and eyes. A .face.json, or its text, says what the face of a model has; from_model:
 * from its morph targets, with the names of ARKit or Oculus (MGE_ERROR_NOT_FOUND: it has neither). They also
 * give the character the shapes of its mouth, for mge_lip_sync_*. */
MGE_C_API mge_result mge_face_load(mge_app* app, mge_entity entity, const char* path);
MGE_C_API mge_result mge_face_parse(mge_app* app, mge_entity entity, const char* json);
MGE_C_API mge_result mge_face_from_model(mge_app* app, mge_entity entity);
/* Goes there from what it feels now. NULL, "" or "none": no emotion. MGE_ERROR_NOT_FOUND: it has no such one
 */
MGE_C_API mge_result mge_face_feel(mge_app* app, mge_entity entity, const char* emotion, float intensity,
                                   float seconds);
MGE_C_API float mge_face_emotion(mge_app* app, mge_entity entity, const char* emotion); /* How much, now */
MGE_C_API void mge_face_blink(mge_app* app, mge_entity entity);                         /* Now */
MGE_C_API float mge_face_lids(mge_app* app, mge_entity entity);                         /* 1: closed */
MGE_C_API void mge_face_look(mge_app* app, mge_entity entity, float left, float up);    /* Degrees */
/* Blinks and small jumps of the eyes: seconds between them, more or less; 0: none. seed: 0 = another one for
 * each character */
MGE_C_API void mge_face_set_idle(mge_app* app, mge_entity entity, float blink_every, float glance_every,
                                 float glance_degrees, uint32_t seed);

/* Attention: where a character looks. The eyes go first, then the head, and the back a little, as far as each
 * one turns. Without joints for the eyes, those of its face move. head: the joint; NULL: the one whose name
 * ends in "head", and if there is none only the eyes look. The joints below it, but not the hips, and those
 * of the eyes come along. MGE_ERROR_NOT_FOUND: it has no such joint. */
MGE_C_API mge_result mge_attention_setup(mge_app* app, mge_entity entity, const char* head);
/* Of its targets, it looks at the one with the highest priority that it can see without turning around; of
 * two that are the same, at the last one that was new. name: who wants it; each one has one target, so call
 * it again to change it. target: what it looks at, in its eyes if it has an attention, too, or at `point`
 * from it, in its axes; MGE_NULL_ENTITY: at `point` in the world. point can be NULL with a target. weight
 * 0.5: only halfway there. */
MGE_C_API mge_result mge_attention_look(mge_app* app, mge_entity entity, const char* name, mge_entity target,
                                        const float point[3], float priority, float weight);
MGE_C_API void mge_attention_forget(mge_app* app, mge_entity entity, const char* name); /* NULL: all */
/* The name of the one that it looks at now, valid until the next call for this character. NULL: none */
MGE_C_API const char* mge_attention_target(mge_app* app, mge_entity entity);
/* Where the head and the eyes want to be now, in degrees to its left and up; NULL is allowed. Returns how
 * much of the head's: 0 = it does what the animation says */
MGE_C_API float mge_attention_gaze(mge_app* app, mge_entity entity, float head[2], float eyes[2]);
/* How much a joint of those turns: its share of what is left to turn, against those after it, and its limit
 * in degrees to the sides, and up or down. share 0: it doesn't. MGE_ERROR_NOT_FOUND: it isn't one of them */
MGE_C_API mge_result mge_attention_set_joint(mge_app* app, mge_entity entity, const char* joint, float share,
                                             float sides, float up);

typedef struct mge_attention_settings {
    size_t struct_size; /* sizeof(mge_attention_settings) */
    float eyes[3];      /* From the origin of the character, where others look at, too */
    float reach[2];     /* Degrees to the sides, and up or down; beyond, it doesn't look */
    float eyes_limit[2];
    float head_seconds; /* To get there, more or less */
    float eyes_seconds;
    float strength; /* Of all of it: 0 to 1 */
} mge_attention_settings;
/* Set struct_size first. MGE_ERROR_INVALID_HANDLE: it has no attention */
MGE_C_API mge_result mge_attention_get_settings(mge_app* app, mge_entity entity,
                                                mge_attention_settings* settings);
MGE_C_API mge_result mge_attention_set_settings(mge_app* app, mge_entity entity,
                                                const mge_attention_settings* settings);

/* Staging: characters that go to their marks. They walk there without sliding their feet, turn, and sit down
 * exactly where the seat is. A stage has the marks and the floor; the characters keep nothing of it. */
struct mge_navmesh; /* Below */
typedef struct mge_stage mge_stage;
MGE_C_API mge_stage* mge_stage_create(void);
MGE_C_API void mge_stage_destroy(mge_stage* stage);
/* Adds it, or changes the one with that name. yaw: to where one looks from there, in degrees: 0 along +Z, 90
 * along +X. pose: what one does there, of mge_staging_set_pose; NULL: stand */
MGE_C_API mge_result mge_stage_set_mark(mge_stage* stage, const char* name, const float position[3],
                                        float yaw, const char* pose);
/* Where one can walk, which it copies. NULL, or without this call: everywhere, in straight lines */
MGE_C_API mge_result mge_stage_set_floor(mge_stage* stage, const struct mge_navmesh* floor);

/* What the character knows how to do: nothing yet. idle: a clip for when it stands; NULL: its animation goes
 * on. root: the joint that takes the body with it in the clips; NULL: the first one. MGE_ERROR_NOT_FOUND: the
 * model has no such clip or joint */
MGE_C_API mge_result mge_staging_setup(mge_app* app, mge_entity entity, const char* idle, const char* root);
/* A way to walk; "walk" is the usual one. clip: of both steps. speed: metres per second; 0: that of the clip,
 * if its root moves, or 1.4 */
MGE_C_API mge_result mge_staging_set_gait(mge_app* app, mge_entity entity, const char* name, const char* clip,
                                          float speed);
/* Something it does at a mark, such as "sit". Clips: to get there, meanwhile, and to leave; without enter or
 * exit, the other one backwards; NULL is allowed for all of them. approach: metres in front of the mark, from
 * where it enters; < 0: as far as the clip goes, or 0.45 */
MGE_C_API mge_result mge_staging_set_pose(mge_app* app, mge_entity entity, const char* name,
                                          const char* enter, const char* loop, const char* exit,
                                          float approach);

/* Goes to a mark, instead of what it was doing: it leaves its pose, turns, walks, and takes the pose of the
 * mark. gait NULL: "walk". seconds: to be there after them; 0: as long as it takes. MGE_ERROR_NOT_FOUND: no
 * such mark or gait; MGE_ERROR: there is no way */
MGE_C_API mge_result mge_staging_walk(mge_app* app, mge_entity entity, const mge_stage* stage,
                                      const char* mark, const char* gait, float seconds);
/* The same to a point. stage can be NULL. yaw: how it stands there; NULL: as it arrives. short_of: metres
 * before the point, to go to somebody and not into them */
MGE_C_API mge_result mge_staging_walk_to(mge_app* app, mge_entity entity, const mge_stage* stage,
                                         const float point[3], const float* yaw, float short_of,
                                         const char* gait, float seconds);
/* Turns to a point, on the spot. seconds 0: as long as it takes */
MGE_C_API mge_result mge_staging_turn(mge_app* app, mge_entity entity, const float point[3], float seconds);
MGE_C_API mge_result mge_staging_stand(mge_app* app, mge_entity entity); /* Leaves its pose */
/* At a mark, at once */
MGE_C_API mge_result mge_staging_place(mge_app* app, mge_entity entity, const mge_stage* stage,
                                       const char* mark);
MGE_C_API void mge_staging_finish(mge_app* app, mge_entity entity); /* As if the time had passed */
MGE_C_API void mge_staging_stop(mge_app* app, mge_entity entity);   /* Where it is; it leaves its pose, too */
/* Until it is there and has turned or sat down. 0: it isn't going anywhere */
MGE_C_API float mge_staging_seconds_left(mge_app* app, mge_entity entity);
/* The pose that it has or is taking, valid until the next call for this character. NULL: none */
MGE_C_API const char* mge_staging_pose(mge_app* app, mge_entity entity);

/* Springs (#550): hair, tails, ears and skirts that move by themselves, late and swinging, with gravity, wind
 * and the shape of the body. Set struct_size first (mge_spring_chain_default does it). */
typedef struct mge_spring_chain {
    size_t struct_size; /* sizeof(mge_spring_chain) */
    float stiffness;    /* Swings per second: less is softer, and comes later */
    float damping;      /* 0: it goes on swinging; 1: it goes back without that */
    float gravity;      /* Of 9.81. The pose in the file of the model is how it hangs */
    float air;          /* How much it is held back when the character runs, and moved by the wind */
    float radius;       /* Against the colliders, in units of the model */
    float max_degrees;  /* Of each joint, from where the animation has it */
} mge_spring_chain;
MGE_C_API void mge_spring_chain_default(mge_spring_chain* chain);
/* This joint and all those below it. chain NULL: the default. Again: changes it. MGE_ERROR_NOT_FOUND: the
 * model has no such joint */
MGE_C_API mge_result mge_springs_add_chain(mge_app* app, mge_entity entity, const char* joint,
                                           const mge_spring_chain* chain);
/* One for each of the highest joints whose names have this in them, in upper or lower case, such as "hair".
 * Returns how many */
MGE_C_API int32_t mge_springs_add_chains(mge_app* app, mge_entity entity, const char* name,
                                         const mge_spring_chain* chain);
/* A part of the body that they don't go through: a capsule from a to b, in the axes of the joint (NULL: of
 * the model). b NULL: a sphere */
MGE_C_API mge_result mge_springs_add_collider(mge_app* app, mge_entity entity, const char* joint,
                                              const float a[3], const float b[3], float radius);
/* The same from a joint to another, such as "neck" and "head" */
MGE_C_API mge_result mge_springs_add_bone_collider(mge_app* app, mge_entity entity, const char* from,
                                                   const char* to, float radius);
/* wind: metres per second, in the world; NULL: none. strength 0: what the animation says */
MGE_C_API mge_result mge_springs_set(mge_app* app, mge_entity entity, const float wind[3], float strength);
MGE_C_API void mge_springs_reset(mge_app* app, mge_entity entity); /* Again from the animation: a cut */
MGE_C_API void mge_springs_clear(mge_app* app, mge_entity entity); /* No springs anymore */

/* Where a joint is in the world, as it was last drawn: for what it holds. false: it has no such joint, or
 * hasn't moved yet */
MGE_C_API bool mge_model_joint(mge_app* app, mge_entity entity, const char* joint, mge_transform* place);

/* What a mouth does during a voice: made with `mge lipsync voice.ogg`, Rhubarb or Amazon Polly, or guessed
 * from a text in English ("en") or Spanish ("es"); seconds 0: as long as it takes to say it. */
typedef struct mge_viseme_track mge_viseme_track;
MGE_C_API mge_viseme_track* mge_viseme_track_load(const char* path); /* Relative to the asset root; or NULL */
MGE_C_API mge_viseme_track* mge_viseme_track_parse(const char* text); /* Or NULL */
MGE_C_API mge_viseme_track* mge_viseme_track_from_text(const char* text, float seconds, const char* language);
MGE_C_API void mge_viseme_track_destroy(mge_viseme_track* track); /* Mouths that say it go on */
MGE_C_API float mge_viseme_track_duration(const mge_viseme_track* track);
MGE_C_API int mge_viseme_track_key_count(const mge_viseme_track* track);
/* The viseme ("sil", "PP", "aa"...), with its time and weight if they aren't NULL. NULL: no such key */
MGE_C_API const char* mge_viseme_track_key(const mge_viseme_track* track, int index, float* time,
                                           float* weight);

/* offset: seconds of it that have passed */
MGE_C_API mge_result mge_lip_sync_speak(mge_app* app, mge_entity entity, const mge_viseme_track* track,
                                        float offset);
/* Each frame, with the time of the audio, so that they don't drift apart */
MGE_C_API void mge_lip_sync_follow(mge_app* app, mge_entity entity, float seconds);
/* Without a track: the mouth opens with the loudness of the voice, 0 to 1. Each frame */
MGE_C_API void mge_lip_sync_set_level(mge_app* app, mge_entity entity, float level);
MGE_C_API void mge_lip_sync_stop(mge_app* app, mge_entity entity);
MGE_C_API bool mge_lip_sync_speaking(mge_app* app, mge_entity entity);
MGE_C_API float mge_lip_sync_viseme(mge_app* app, mge_entity entity, const char* viseme); /* How much, now */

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

/* color multiplies the mesh's vertex colours (RGB; alpha is ignored, the draw is opaque); NULL = white. */
MGE_C_API void mge_renderer_draw_mesh(mge_app* app, mge_mesh* mesh, const float model[16],
                                      const float color[4]);
MGE_C_API void mge_renderer_set_lighting(mge_app* app, const mge_lighting* lighting);
MGE_C_API void mge_renderer_set_camera(mge_app* app, const float view[16], const float proj[16]);
MGE_C_API void mge_sky_set_time_of_day(mge_app* app, float hour);
MGE_C_API void mge_sky_advance_time(mge_app* app, float hours);

/* --- Rendering setup: assets, post-processing, lights, shadows, sky (#381) ---
 * 3D draws (mge_renderer_draw_mesh / _textured) made in on_render are recorded and drawn at its end, after
 * the shadow pass, so keep their meshes and textures alive until on_render returns. */

/* Asset packs (mge pack): every loader reads them first, with the same relative paths as loose files. */
MGE_C_API mge_result mge_asset_pack_mount(const char* path); /* The last mounted wins */
MGE_C_API void mge_asset_packs_unmount_all(void);
MGE_C_API bool mge_asset_exists(const char* path); /* In a mounted pack or under the asset root */

typedef enum mge_asset_state {
    MGE_ASSET_LOADING = 0,
    MGE_ASSET_READY = 1,
    MGE_ASSET_FAILED = 2
} mge_asset_state;

/* PNG / JPG / … file relative to the asset root (or absolute). NULL + mge_last_error when it can't be read.
 */
MGE_C_API mge_texture* mge_texture_load(mge_app* app, const char* path);
/* Returns at once: the file is read and decoded on a worker thread and uploaded during a later frame. The
 * handle draws nothing until mge_texture_state is MGE_ASSET_READY; a failed load stays MGE_ASSET_FAILED.
 * Destroy it as any texture (also while loading). */
MGE_C_API mge_texture* mge_texture_load_async(mge_app* app, const char* path);
MGE_C_API mge_asset_state mge_texture_state(const mge_texture* texture);
MGE_C_API void mge_texture_size(const mge_texture* texture, int32_t* out_width, int32_t* out_height);

typedef struct mge_asset_progress {
    uint32_t requested; /* Asynchronous loads started since the last mge_assets_reset_progress */
    uint32_t completed; /* Finished, ready or failed */
    uint32_t failed;
    float fraction; /* completed / requested (1 when nothing was requested) */
} mge_asset_progress;

MGE_C_API mge_asset_progress mge_assets_progress(const mge_app* app);
MGE_C_API void mge_assets_reset_progress(mge_app* app);
MGE_C_API void mge_assets_finish_all(mge_app* app); /* Blocks until every pending load is uploaded */

/* Like mge_renderer_draw_mesh, sampling a texture (NULL = white) with the mesh's UVs. */
MGE_C_API void mge_renderer_draw_textured(mge_app* app, mge_mesh* mesh, const float model[16],
                                          mge_texture* texture);

/* Post-processing: the scene renders into an HDR target that these passes write to the screen (before
 * the 2D UI). Off until mge_renderer_set_post is called; NULL turns every effect off again. */
typedef enum mge_tonemap {
    MGE_TONEMAP_NONE = 0,
    MGE_TONEMAP_ACES = 1,
    MGE_TONEMAP_AGX = 2
} mge_tonemap;

typedef enum mge_antialiasing {
    MGE_AA_NONE = 0,
    MGE_AA_FXAA = 1,
    MGE_AA_SMAA = 2,
    MGE_AA_TAA = 3 /* Averages the last frames: also quiets what flickers. FXAA with several window views */
} mge_antialiasing;

typedef struct mge_post_settings {
    size_t struct_size;
    bool bloom;
    float bloom_threshold; /* Brightness where bloom starts (default 0.8) */
    float bloom_intensity; /* default 0.6 */
    mge_tonemap tonemap;
    float exposure; /* default 1 */
    mge_antialiasing antialiasing;
    float vignette;     /* 0 = off … 1 = black corners */
    float saturation;   /* Colour grade: 1 = unchanged */
    float contrast;     /* 1 = unchanged */
    float render_scale; /* < 1 renders smaller and upscales (pixelated look); default 1 */
    float motion_blur;  /* 0 = off (default); 0.5 = the shutter is open half of the frame, as in films */
} mge_post_settings;

/* Every effect off (struct_size set). */
MGE_C_API void mge_post_settings_default(mge_post_settings* settings);
/* Bloom, ACES, FXAA and a soft vignette. */
MGE_C_API void mge_post_settings_modern(mge_post_settings* settings);
MGE_C_API mge_result mge_renderer_set_post(mge_app* app, const mge_post_settings* settings);
/* For a cut to another camera or place, before the next frame is drawn: TAA forgets the frames before it and
 * the jump isn't blurred as motion. A camera that turns more than 30 degrees at once does it by itself. */
MGE_C_API mge_result mge_renderer_reset_history(mge_app* app);

/* Point and spot lights: components lit at their entity's Transform (spots shine along its rotation's -Z).
 * As many as you like: a pixel adds up those near it (up to 126). */
typedef struct mge_point_light {
    float color[3];
    float intensity;
    float range; /* Light reaches 0 here */
    bool enabled;
    bool cast_shadow; /* Shadowed through the shadow atlas when shadows are on (see local_lights) */
} mge_point_light;

typedef struct mge_spot_light {
    float color[3];
    float intensity;
    float range;
    float inner_angle; /* Degrees from the axis: full intensity inside */
    float outer_angle; /* Fades to 0 here */
    bool enabled;
    bool cast_shadow;
} mge_spot_light;

MGE_C_API void mge_point_light_default(mge_point_light* light);
MGE_C_API void mge_spot_light_default(mge_spot_light* light);
MGE_C_API mge_result mge_point_light_set(mge_app* app, mge_entity entity, const mge_point_light* light);
MGE_C_API mge_result mge_point_light_get(mge_app* app, mge_entity entity, mge_point_light* out_light);
MGE_C_API bool mge_point_light_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_point_light_remove(mge_app* app, mge_entity entity);
MGE_C_API mge_result mge_spot_light_set(mge_app* app, mge_entity entity, const mge_spot_light* light);
MGE_C_API mge_result mge_spot_light_get(mge_app* app, mge_entity entity, mge_spot_light* out_light);
MGE_C_API bool mge_spot_light_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_spot_light_remove(mge_app* app, mge_entity entity);

/* Decals (#524): pictures projected onto whatever surfaces are inside a box, such as bullet holes, blood or
 * signs. They change the colour, normal and roughness before the lighting. First a material, with a name;
 * then components, in any number. */
typedef struct mge_decal_material {
    size_t struct_size;
    /* Copied, so they may be destroyed afterwards. NULL: none */
    const mge_texture* albedo;             /* Its alpha says where there is something */
    const mge_texture* normal;             /* Tangent space, +Y up */
    const mge_texture* metallic_roughness; /* g: roughness, b: metallic; times the next two */
    float roughness;                       /* Default 1. For surfaces of glTF models */
    float metallic;
    float normal_scale;
    float albedo_strength; /* 0: changes only the normal and the roughness; default 1 */
    float emissive;        /* How much of the colour shines by itself; default 0 */
} mge_decal_material;

/* Component: the box is around the entity's Transform, and the picture looks along its +Z */
typedef struct mge_decal {
    const char* material; /* From mge_decal_get: valid until the component changes */
    float size[3];        /* Width, height, and depth of what it covers */
    float color[4];       /* Times that of the material; a: opacity */
    float max_angle;      /* Surfaces turned away by more degrees than this don't get it. 180: all do */
    int32_t order;        /* Higher ones cover lower ones; at the same order, newer ones */
    float lifetime;       /* Seconds until the entity is destroyed; 0 = never */
    float fade;           /* Of those, how many it takes to disappear */
    float age;            /* Grows by itself */
    bool enabled;
} mge_decal;

MGE_C_API void mge_decal_material_default(mge_decal_material* material);
/* Adds a material, or changes the one with that name. NULL: a box full of the colour of the decal */
MGE_C_API mge_result mge_decal_material_set(mge_app* app, const char* name,
                                            const mge_decal_material* material);
MGE_C_API void mge_decal_default(mge_decal* decal);
MGE_C_API mge_result mge_decal_set(mge_app* app, mge_entity entity, const mge_decal* decal);
MGE_C_API mge_result mge_decal_get(mge_app* app, mge_entity entity, mge_decal* out_decal);
MGE_C_API bool mge_decal_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_decal_remove(mge_app* app, mge_entity entity);
/* A new entity with the decal on a surface, such as where a ray hit: upright on a wall, and turned
 * counter-clockwise by `angle` degrees. MGE_NULL_ENTITY if an argument is invalid */
MGE_C_API mge_entity mge_decal_place(mge_app* app, const mge_decal* decal, const float point[3],
                                     const float normal[3], float angle);

/* Sun shadows (cascaded shadow maps from mge_lighting's sun direction) for the recorded 3D draws and the glTF
 * models. */
typedef struct mge_shadow_settings {
    size_t struct_size;
    bool enabled;
    uint32_t resolution;   /* Per cascade, default 2048 */
    int32_t cascade_count; /* 1–4, default 3 */
    float max_distance;    /* Shadows fade out at this view distance (default 60) */
    float depth_bias;      /* Against acne (default 0.0008) */
    float normal_offset;   /* In shadow texels (default 1.5) */
    int32_t local_lights;  /* Shadow-casting point/spot lights that get atlas tiles (default 4) */
} mge_shadow_settings;

MGE_C_API void mge_shadow_settings_default(mge_shadow_settings* settings); /* enabled = true */
MGE_C_API mge_result mge_renderer_set_shadows(mge_app* app, const mge_shadow_settings* settings);

/* Lets the GPU decide which of the recorded meshes and models each camera sees, without those behind others,
 * and draw them with few commands (off by default). Same image, for thousands of draws per frame; it needs
 * the same draws in the same order each frame to be at its best, as only what changed is sent. */
MGE_C_API mge_result mge_renderer_set_gpu_driven(mge_app* app, bool enabled);

/* Sky and day/night. The sky is drawn behind the 3D pass (on by default). With auto_lighting the sun, ambient
 * and fog follow the time of day instead of mge_renderer_set_lighting; a day length > 0 advances it every
 * frame (seconds per 24 hours). */
MGE_C_API void mge_sky_set_enabled(mge_app* app, bool enabled);
MGE_C_API float mge_sky_get_time_of_day(const mge_app* app);
MGE_C_API void mge_sky_set_day_length(mge_app* app, float seconds);
MGE_C_API void mge_sky_set_auto_lighting(mge_app* app, bool enabled);
/* The lighting used this frame (the set one, or the day/night one with auto_lighting). */
MGE_C_API void mge_renderer_get_lighting(const mge_app* app, mge_lighting* out_lighting);

/* --- Views: split screen, minimaps, mirrors (#528) ---
 * What on_render draws is drawn once for every view added in it. Without any for the window, the camera of
 * mge_renderer_set_camera fills the window as always, so a minimap only needs the view of its texture. */

/* A texture that views draw into, for meshes and mge_ui_image; destroy it like any other. It is black until
 * the first frame that draws it, and what is drawn into it shows its image of the frame before. With mipmaps
 * for one that is seen from far away. NULL and mge_last_error without a GPU. */
MGE_C_API mge_texture* mge_render_texture_create(mge_app* app, int width, int height, bool mipmaps);

typedef struct mge_view {
    size_t struct_size;  /* Set by mge_view_default */
    mge_texture* target; /* From mge_render_texture_create; NULL (default) = the window */
    float rect[4];       /* Its part: x, y, width, height, as fractions from the top left (default: all) */
    float view[16];      /* As in mge_renderer_set_camera */
    float proj[16];
    uint32_t layers; /* Shows the draws that have one of these bits (default: all) */
    bool mirrored;   /* The image with left and right swapped: mge_view_set_mirror sets it */
    bool sky;        /* Default: true */
    bool shadows;    /* Default: true, if mge_renderer_set_shadows turned them on */
} mge_view;

MGE_C_API void mge_view_default(mge_view* view);
/* The part of player `index` (from 0) of `count`: columns or, with rows, one above the other; from three on
 * a grid */
MGE_C_API void mge_view_set_split(mge_view* view, int count, int index, bool rows);
/* In pixels, for the aspect of the projection */
MGE_C_API void mge_view_size(const mge_app* app, const mge_view* view, int32_t* out_width,
                             int32_t* out_height);
/* The camera component of an entity, with the aspect of the view: set target and rect before */
MGE_C_API mge_result mge_view_set_entity(mge_app* app, mge_view* view, mge_entity camera);
/* What the eye sees in a flat mirror, given by its center and by half its width and half its height as
 * vectors (right x up points to the front). Put the texture on a flat box of that size: the faces of
 * mge_mesh_create_cube show a texture upright. False, and nothing changed, if the eye is behind it. */
MGE_C_API bool mge_view_set_mirror(mge_view* view, const float eye[3], const float center[3],
                                   const float right[3], const float up[3], float far_plane);
/* In on_render, for this frame. Views with a target are drawn first, in their order. */
MGE_C_API mge_result mge_renderer_add_view(mge_app* app, const mge_view* view);
/* Of the 3D draws after it in this frame (1 without it, like models and particles, which are always in 1) */
MGE_C_API void mge_renderer_set_draw_layers(mge_app* app, uint32_t layers);

/* --- 2D UI & Text --- */
MGE_C_API void mge_ui_rect(mge_app* app, float x, float y, float w, float h, const float color[4]);
MGE_C_API void mge_ui_rect_outline(mge_app* app, float x, float y, float w, float h, const float color[4],
                                   float thickness);
MGE_C_API void mge_ui_line(mge_app* app, float x0, float y0, float x1, float y1, const float color[4],
                           float thickness);
MGE_C_API void mge_ui_text(mge_app* app, float x, float y, const char* text, float scale,
                           const float color[4]);

/* Fonts (#533). "fonts/title.json" is made by `mge font Title.ttf`: sharp at any size, with round outlines
 * and soft shadows. A .ttf or .otf works, too: for texts of about `pixels` (ignored for .json), with ASCII
 * and the letters of western Europe. NULL if it can't be read (mge_last_error). Headless apps can measure
 * with them. */
typedef struct mge_font mge_font;
MGE_C_API mge_font* mge_font_load(mge_app* app, const char* path, float pixels);
/* Not while the texts of a frame that use it are waiting to be drawn, between on_render and the next
 * on_update */
MGE_C_API void mge_font_destroy(mge_font* font);
/* The size of a text of `pixels`; font NULL: the built-in one, which is even with multiples of 8 */
MGE_C_API void mge_font_measure(const mge_font* font, const char* text, float pixels, float* out_width,
                                float* out_height);

/* Behind the letters, in pixels. The outline of a font of `mge font` can be as wide as (range / 2 - 1) x text
 * size / atlas size; other fonts have shadows without softness. */
typedef struct mge_text_effects {
    size_t struct_size;
    float outline; /* Width; 0: none */
    float outline_color[4];
    float shadow[2];       /* Where it falls */
    float shadow_softness; /* With no offset: a glow. Both 0: no shadow */
    float shadow_color[4];
} mge_text_effects;

/* Nothing, but black */
MGE_C_API void mge_text_effects_default(mge_text_effects* effects);
/* mge_ui_text with a font (NULL: the built-in one) of `pixels`; effects may be NULL */
MGE_C_API void mge_ui_text_font(mge_app* app, const mge_font* font, float x, float y, const char* text,
                                float pixels, const float color[4], const mge_text_effects* effects);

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
/* Of the texts alone, on top of the scale (#535); widgets grow with them. The built-in font keeps whole
 * pixels. */
MGE_C_API void mge_ui_set_text_scale(mge_app* app, float scale);
/* White, black and yellow with outlines, or the normal colours again. */
MGE_C_API void mge_ui_set_high_contrast(mge_app* app, bool on);
/* The font of all widgets and subtitles, `pixels` tall (#533); NULL: the built-in one (16). Not between
 * mge_ui_begin and mge_ui_end. */
MGE_C_API mge_result mge_ui_set_font(mge_app* app, mge_font* font, float pixels);
/* Of all their texts, times the scale; NULL: none */
MGE_C_API mge_result mge_ui_set_text_effects(mge_app* app, const mge_text_effects* effects);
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
/* A picture of the control of an action (#548): a key, or a button as it is on the gamepad that is in use.
 * height: in pixels x the scale of the UI, 0 = that of the text around it. */
MGE_C_API void mge_ui_action_glyph(mge_app* app, const char* action, float height);
/* The same around a point, without layout. alpha: to make it appear or go. */
MGE_C_API void mge_ui_draw_action_glyph(mge_app* app, const char* action, float x, float y, float height,
                                        float alpha);
MGE_C_API bool mge_ui_back_pressed(mge_app* app);
/* The mouse is over a panel (ignore the click in the game) / a text field has the focus. */
MGE_C_API bool mge_ui_wants_mouse(mge_app* app);
MGE_C_API bool mge_ui_wants_text_input(mge_app* app);
/* A stick for the thumb that lands in this area, without layout: -1 to 1 like that of a gamepad, y pointing
 * down. radius: in pixels x the scale of the UI, 0 = 60. */
MGE_C_API void mge_ui_touch_stick(mge_app* app, const char* id, float x, float y, float width, float height,
                                  float radius, float* out_x, float* out_y);
typedef struct mge_touch_button {
    bool down;
    bool pressed; /* This frame */
    bool released;
} mge_touch_button;
/* A round button, without layout. Several can be held at once, with a stick. */
MGE_C_API mge_touch_button mge_ui_touch_button(mge_app* app, const char* label, float x, float y, float width,
                                               float height);
/* This finger landed on a control or a panel: the game should ignore it. */
MGE_C_API bool mge_ui_wants_touch(mge_app* app, const mge_touch* touch);
/* Draw commands of the last frame (for tests). */
MGE_C_API size_t mge_ui_command_count(mge_app* app);

/* --- Accessibility (#535) --- */

typedef enum mge_color_deficiency {
    MGE_COLOR_DEFICIENCY_NONE = 0,
    MGE_COLOR_DEFICIENCY_PROTAN = 1,  /* Red */
    MGE_COLOR_DEFICIENCY_DEUTAN = 2,  /* Green: the most common one */
    MGE_COLOR_DEFICIENCY_TRITAN = 3,  /* Blue */
    MGE_COLOR_DEFICIENCY_ACHROMAT = 4 /* No colours at all: only to simulate */
} mge_color_deficiency;

typedef struct mge_color_vision {
    mge_color_deficiency deficiency;
    /* true: the game as somebody with it sees it, to check it. false: what they can't tell apart is moved to
     * colours that they can, as an option for the player */
    bool simulate;
    float strength; /* 0-1: most people have a part of it */
} mge_color_vision;

/* A filter over the whole image, also the UI; NULL turns it off. MGE_COLOR_VISION=deutan (or protan, tritan,
 * achromat; with -correct at the end it corrects) starts any game with it. */
MGE_C_API mge_result mge_set_color_vision(mge_app* app, const mge_color_vision* vision);
/* The same for one colour, to choose or test a palette */
MGE_C_API mge_result mge_color_vision_apply(const mge_color_vision* vision, const float rgb[3],
                                            float out_rgb[3]);
/* Of two colours, 1 to 21 (WCAG 2): text needs 4.5, or 3 if it is large, and 7 with high contrast */
MGE_C_API float mge_contrast_ratio(const float rgb_a[3], const float rgb_b[3]);

/* Subtitles: who says what, for as long as it takes to say or to read. They move on by themselves with the
 * time of the game; mge_subtitle_draw shows them. Texts may have {#ffcc00}colour{/} and {b}bold{/b}. */
typedef struct mge_subtitle_settings {
    size_t struct_size;
    bool enabled;
    bool captions; /* Also sounds, [Door creaks] */
    bool speaker_names;
    bool speaker_colors;
    float text_scale;            /* On top of the scales of the UI */
    float background;            /* 0-1, how opaque the box behind the text is */
    float characters_per_second; /* To read; only for lines without a length */
    float min_seconds, max_seconds;
    int characters_per_line;
    int lines; /* Longer texts are shown in parts */
} mge_subtitle_settings;

MGE_C_API void mge_subtitle_settings_default(mge_subtitle_settings* settings);
MGE_C_API mge_result mge_subtitle_set_settings(mge_app* app, const mge_subtitle_settings* settings);
/* seconds: how long the voice speaks, 0 = as long as it takes to read. delay: seconds from now. Another line
 * of the same speaker ends the one before; those of others are shown together. speaker may be NULL or "". */
MGE_C_API mge_result mge_subtitle_say(mge_app* app, const char* speaker, const char* text, float seconds,
                                      float delay);
MGE_C_API mge_result mge_subtitle_caption(mge_app* app, const char* sound, float seconds, float delay);
/* Skipped: also what is still to come */
MGE_C_API void mge_subtitle_clear(mge_app* app);
/* Without one of their own, speakers get one of a few that differ also for the colour-blind */
MGE_C_API void mge_subtitle_set_speaker_color(mge_app* app, const char* speaker, float r, float g, float b);

typedef struct mge_subtitle {
    const char* speaker; /* "" if nobody; both valid until the subtitles change */
    const char* text;
    bool caption;
} mge_subtitle;
/* What is shown now, oldest first */
MGE_C_API int mge_subtitle_count(mge_app* app);
MGE_C_API bool mge_subtitle_get(mge_app* app, int index, mge_subtitle* out);
/* Between mge_ui_begin and mge_ui_end. bottom: left free below, x the scale of the UI; 0 = 40 */
MGE_C_API void mge_subtitle_draw(mge_app* app, float bottom);

/* An .srt or .vtt file, for a video or a cutscene */
typedef struct mge_subtitle_track mge_subtitle_track;
/* Relative to the asset root, also in packs. NULL if it can't be read: mge_last_error */
MGE_C_API mge_subtitle_track* mge_subtitle_track_load(const char* path);
MGE_C_API mge_subtitle_track* mge_subtitle_track_parse(const char* text);
MGE_C_API void mge_subtitle_track_destroy(mge_subtitle_track* track);
MGE_C_API int mge_subtitle_track_count(const mge_subtitle_track* track);
/* What the track has at this second, instead of the last call: each frame, with the time of the video or
 * cutscene. NULL takes it away. The app keeps what it needs: the track may be destroyed any time. */
MGE_C_API void mge_subtitle_follow(mge_app* app, const mge_subtitle_track* track, float seconds);

/* --- 2D characters on skeletons (#534) ---
 * Made in DragonBones (hero_ske.json, hero_tex.json and hero_tex.png). A mge_rig is the file, one for all who
 * look like it; a mge_rig_player is one of them. Pixels with y down, angles in radians, clockwise.
 *
 *   mge_rig* rig = mge_rig_load("rigs/fox_ske.json", NULL);
 *   mge_texture* texture = mge_texture_load(app, mge_rig_texture(rig));
 *   mge_rig_player* fox = mge_rig_player_create(rig);
 *   mge_rig_player_play(fox, "run", NULL);
 *   mge_rig_player_update(fox, dt);                   on_update
 *   mge_ui_rig(app, texture, fox, &where);            on_render
 */
typedef struct mge_rig mge_rig;
typedef struct mge_rig_player mge_rig_player;

/* Relative to the asset root, also in packs. armature: which one of the file, NULL = the first. NULL: it
 * can't be read, see mge_last_error */
MGE_C_API mge_rig* mge_rig_load(const char* path, const char* armature);
/* The two files as text; atlas: NULL if it is inside the first one */
MGE_C_API mge_rig* mge_rig_parse(const char* skeleton, const char* atlas, const char* armature);
MGE_C_API void mge_rig_destroy(mge_rig* rig); /* Its players go on */
/* Strings of a rig are its own: valid until it and its players are destroyed */
MGE_C_API const char* mge_rig_texture(const mge_rig* rig); /* The path of its picture; "" without one */
MGE_C_API int mge_rig_clip_count(const mge_rig* rig);
MGE_C_API const char* mge_rig_clip_name(const mge_rig* rig, int clip); /* NULL: there is no such clip */
MGE_C_API float mge_rig_clip_duration(const mge_rig* rig, int clip);   /* Seconds */
MGE_C_API int mge_rig_skin_count(const mge_rig* rig);
MGE_C_API const char* mge_rig_skin_name(const mge_rig* rig, int skin);

typedef struct mge_rig_play_params {
    size_t struct_size;
    int layer;         /* Above 0: over what the lower ones do, only what the clip moves, until it ends */
    float fade;        /* Seconds to blend in; below 0 (default): what the clip says, or 0.15 */
    float speed;       /* 1 */
    int loop;          /* 1 or 0; -1 (default): what the clip says */
    const char* joint; /* Only this joint and those after it; NULL: all */
    bool restart;      /* Even if it is already playing */
} mge_rig_play_params;

typedef struct mge_rig_goal {
    size_t struct_size;
    float target[2];    /* In the rig's space: mge_rig_to_local */
    bool two_bones;     /* The parent turns too, so that the tip gets there: an arm, a leg */
    bool bend_positive; /* Which way that elbow or knee goes */
    float weight;       /* 0..1, 1 */
    float facing;       /* Without two_bones: what looks there, as an angle from the bone */
    float max_turn;     /* ...and how far it may turn from where the clips have it */
} mge_rig_goal;

typedef struct mge_rig_place {
    size_t struct_size;
    float position[2]; /* Of the rig's origin, in logical pixels */
    float rotation;
    float scale[2]; /* -1, 1 looks the other way */
    float tint[4];
    bool nearest;            /* Pixel art */
    mge_texture* normal_map; /* As in mge_sprite */
} mge_rig_place;

MGE_C_API void mge_rig_play_params_default(mge_rig_play_params* params);
MGE_C_API void mge_rig_goal_default(mge_rig_goal* goal);
MGE_C_API void mge_rig_place_default(mge_rig_place* place);

MGE_C_API mge_rig_player* mge_rig_player_create(const mge_rig* rig); /* Playing its default clip, if any */
MGE_C_API void mge_rig_player_destroy(mge_rig_player* player);
/* Each frame, with the time since the last one */
MGE_C_API void mge_rig_player_update(mge_rig_player* player, float dt);
/* params: NULL = the default ones. A clip that is already playing goes on, with this speed */
MGE_C_API mge_result mge_rig_player_play(mge_rig_player* player, const char* clip,
                                         const mge_rig_play_params* params);
MGE_C_API void mge_rig_player_stop(mge_rig_player* player, int layer, float fade);
MGE_C_API void mge_rig_player_set_speed(mge_rig_player* player, float speed, int layer);
MGE_C_API void mge_rig_player_set_time(mge_rig_player* player, float seconds, int layer);
MGE_C_API const char* mge_rig_player_clip(const mge_rig_player* player, int layer); /* NULL: none */
MGE_C_API float mge_rig_player_time(const mge_rig_player* player, int layer);
/* A one-shot clip at its end, or no clip */
MGE_C_API bool mge_rig_player_finished(const mge_rig_player* player, int layer);
/* Seen from the next update on */
MGE_C_API mge_result mge_rig_player_set_skin(mge_rig_player* player, const char* skin);
/* Any piece of the rig instead of what the clips show there; "": nothing, NULL: what the clips show again */
MGE_C_API mge_result mge_rig_player_set_piece(mge_rig_player* player, const char* slot, const char* piece);
/* On top of the clips' colour (multiplied); rgba */
MGE_C_API mge_result mge_rig_player_set_color(mge_rig_player* player, const char* slot, const float color[4]);
/* The joint turns to a point in every update, after the clips. goal: NULL = no more */
MGE_C_API mge_result mge_rig_player_set_goal(mge_rig_player* player, const char* joint,
                                             const mge_rig_goal* goal);
/* Markers that the clips passed in the last update */
MGE_C_API int mge_rig_player_event_count(const mge_rig_player* player);
MGE_C_API const char* mge_rig_player_event(const mge_rig_player* player, int index);
MGE_C_API bool mge_rig_player_fired(const mge_rig_player* player, const char* event);
/* Where a joint and the far end of its bone are, for what it holds. place: NULL = in the rig's space. Any out
 * may be NULL. false: there is no such joint */
MGE_C_API bool mge_rig_player_joint(const mge_rig_player* player, const char* joint,
                                    const mge_rig_place* place, float out_position[2], float out_tip[2]);
/* From logical pixels to the rig's space, for goals */
MGE_C_API void mge_rig_to_local(const mge_rig_place* place, float x, float y, float* out_x, float* out_y);
/* In on_render, in the same batches as mge_ui_sprite */
MGE_C_API mge_result mge_ui_rig(mge_app* app, mge_texture* texture, const mge_rig_player* player,
                                const mge_rig_place* place);

/* --- Video (#532) --- */
/* MPEG-1 files with MP2 sound: ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 -b:a 128k -f mpeg out.mpg
 * The sound goes through the mixer of the app and the pictures follow it. */
typedef struct mge_video mge_video;

typedef struct mge_video_params {
    size_t struct_size;
    float volume;
    bool loop;
    bool paused; /* Stays at the first picture until mge_video_play */
    bool silent;
    int32_t frames_ahead; /* Decoded in advance, for scenes that are slow to decode */
} mge_video_params;

typedef struct mge_video_info {
    int32_t width, height; /* Pixels */
    float pixel_aspect;    /* How wide they are for their height; 1 in almost every file */
    double frame_rate, seconds;
    bool has_audio;
} mge_video_info;

MGE_C_API void mge_video_params_default(mge_video_params* params);
/* Relative to the asset root, also in packs; params may be NULL. NULL if it can't be played (mge_last_error),
 * or if the engine was built with -DMGE_VIDEO=OFF. */
MGE_C_API mge_video* mge_video_open(mge_app* app, const char* path, const mge_video_params* params);
/* Also its texture */
MGE_C_API void mge_video_destroy(mge_video* video);
/* Each frame, in on_update, with the time since the last one. true: there is a new picture */
MGE_C_API bool mge_video_update(mge_video* video, float dt);
/* The picture, for mge_ui_image, materials or sprites. It is of the video: don't destroy it. NULL until the
 * first one is decoded, a few milliseconds after opening it, and in headless apps. */
MGE_C_API mge_texture* mge_video_texture(mge_video* video);
/* The same as RGBA8, row 0 at the top; valid until the next update */
MGE_C_API const uint8_t* mge_video_pixels(const mge_video* video);
/* From the start if it had ended */
MGE_C_API void mge_video_play(mge_video* video);
MGE_C_API void mge_video_pause(mge_video* video);
MGE_C_API void mge_video_seek(mge_video* video, double seconds);
MGE_C_API void mge_video_set_loop(mge_video* video, bool loop);
MGE_C_API void mge_video_set_volume(mge_video* video, float volume);
MGE_C_API bool mge_video_is_playing(const mge_video* video);
/* Also true for NULL, so that a game that waits for the end goes on */
MGE_C_API bool mge_video_ended(const mge_video* video);
/* Seconds, for mge_subtitle_follow */
MGE_C_API double mge_video_time(const mge_video* video);
MGE_C_API bool mge_video_get_info(const mge_video* video, mge_video_info* out);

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

/* --- Rigid bodies (#507) ---
 * The engine's own solver (mge_physics). Bodies are the entities with a Transform and a rigid body component:
 * mge_rigid_body_set for simple ones that don't rotate, mge_rigid_body_set_desc for everything else.
 * Transform position = center of the body. Deterministic. */
typedef struct mge_physics_world mge_physics_world;
typedef struct mge_collision_mesh mge_collision_mesh;

typedef enum mge_body_shape {
    MGE_BODY_BOX = 0,
    MGE_BODY_SPHERE = 1,
    MGE_BODY_CAPSULE = 2, /* Along the body's y axis */
    MGE_BODY_MESH = 3     /* Static triangles, whatever the mass */
} mge_body_shape;

typedef struct mge_rigid_body_desc {
    size_t struct_size;
    mge_body_shape shape;
    float half_extents[3];          /* Box */
    float radius;                   /* Sphere, capsule */
    float height;                   /* Capsule: total, with both caps */
    const mge_collision_mesh* mesh; /* Mesh. The body keeps the triangles after mge_collision_mesh_destroy */
    float mass;                     /* 0 = static; with a velocity, a moving platform that nothing stops */
    float friction;
    float restitution;
    float gravity_scale;
    float linear_damping;
    float angular_damping;
    bool rotates; /* false: only moves, and a box stays aligned with the axes (cheaper) */
    float velocity[3];
    float angular_velocity[3]; /* rad/s around the world's axes */
    bool grounded;             /* Only read: resting on something after the last step */
    bool can_sleep; /* At rest, it costs nothing until something disturbs it (bodies that rotate) */
    bool sleeping;  /* Only read */
} mge_rigid_body_desc;

/* A body of 1 kg that rotates (static for MGE_BODY_MESH), with struct_size set. */
MGE_C_API void mge_rigid_body_desc_default(mge_rigid_body_desc* desc, mge_body_shape shape);
/* Adds or replaces the entity's rigid body. */
MGE_C_API mge_result mge_rigid_body_set_desc(mge_app* app, mge_entity entity,
                                             const mge_rigid_body_desc* desc);
/* Set out_desc->struct_size first. mesh comes back NULL. */
MGE_C_API mge_result mge_rigid_body_get_desc(mge_app* app, mge_entity entity, mge_rigid_body_desc* out_desc);
/* Either may be NULL: that one stays as it is. */
MGE_C_API mge_result mge_rigid_body_set_velocity(mge_app* app, mge_entity entity, const float linear[3],
                                                 const float angular[3]);
/* A hit, in kg m/s, at a point in world space (NULL: at the center, without spin). */
MGE_C_API mge_result mge_rigid_body_apply_impulse(mge_app* app, mge_entity entity, const float impulse[3],
                                                  const float point[3]);

/* A push, in N, that lasts until the end of the next step: call it before every step to keep pushing. At a
 * point in world space, or at the center if it's NULL. */
MGE_C_API mge_result mge_rigid_body_add_force(mge_app* app, mge_entity entity, const float force[3],
                                              const float point[3]);

/* Hits, velocities, contacts, new positions and mge_rigid_body_set_desc wake a body by themselves: this is
 * for anything else. */
MGE_C_API mge_result mge_rigid_body_wake(mge_app* app, mge_entity entity);

/* Triangles for bodies with MGE_BODY_MESH: xyz positions, 3 indices per triangle. NULL if none is usable. */
MGE_C_API mge_collision_mesh* mge_collision_mesh_create(const float* positions, size_t vertex_count,
                                                        const uint32_t* indices, size_t index_count);
MGE_C_API void mge_collision_mesh_destroy(mge_collision_mesh* mesh);

/* gravity may be NULL (0, -28, 0: the one of mge_character_controller). */
MGE_C_API mge_physics_world* mge_physics_world_create(const float gravity[3]);
MGE_C_API void mge_physics_world_destroy(mge_physics_world* world);
/* Small steps per step for bodies that rotate (4 by default): more for tall stacks and fast spins. */
MGE_C_API mge_result mge_physics_world_set_substeps(mge_physics_world* world, int32_t substeps);
/* Bodies that rotate sleep after `delay` seconds without going anywhere faster than `velocity` (0.05 m/s and
 * 0.5 s by default). velocity 0 = never. */
MGE_C_API mge_result mge_physics_world_set_sleep(mge_physics_world* world, float velocity, float delay);
/* How many sleep, after the last step. */
MGE_C_API int32_t mge_physics_world_sleeping_count(const mge_physics_world* world);
/* Speed of the air in m/s, which moves soft bodies (#512). 0, 0, 0 by default. Change it a bit all the time
 * to have gusts. */
MGE_C_API mge_result mge_physics_world_set_wind(mge_physics_world* world, const float wind[3]);
/* Small steps per step for soft bodies (8 by default): more for longer ropes and larger cloths. */
MGE_C_API mge_result mge_physics_world_set_soft_substeps(mge_physics_world* world, int32_t substeps);
/* Moves every body of the app (call it from on_fixed_update). voxels, which may be NULL, is solid ground. */
MGE_C_API mge_result mge_physics_world_step(mge_physics_world* world, mge_app* app, mge_voxel_world* voxels,
                                            float dt);

typedef struct mge_body_raycast_hit {
    mge_entity entity; /* MGE_NULL_ENTITY = the voxels */
    float distance;    /* 0 if the ray starts inside */
    float point[3];
    float normal[3];
} mge_body_raycast_hit;

/* The first body, or solid block of voxels (which may be NULL), that the ray meets. direction doesn't need to
 * be a unit vector. ignore: a body it goes through, such as the one it comes from, or MGE_NULL_ENTITY. */
MGE_C_API bool mge_physics_world_raycast(mge_physics_world* world, mge_app* app, mge_voxel_world* voxels,
                                         const float origin[3], const float direction[3], float max_distance,
                                         mge_entity ignore, mge_body_raycast_hit* out_hit);

/* --- Vehicles (#511) ---
 * A rigid body that rotates with wheels: springs, an engine, brakes, steering and tires that grip and slide.
 * mge_physics_world_step drives it. In the body's space, x is right, y up and -z forward. */
typedef enum mge_vehicle_drive {
    MGE_DRIVE_REAR = 0,
    MGE_DRIVE_FRONT = 1,
    MGE_DRIVE_ALL = 2
} mge_vehicle_drive;

typedef struct mge_vehicle_wheel {
    size_t struct_size;
    float attach[3]; /* Where its center is with the spring fully compressed */
    float radius;
    float suspension_length; /* Travel of the center below attach */
    float steering;          /* Share of the vehicle's steering angle: 1 = front wheels, -0.3 = rear */
    bool driven;             /* The engine moves it */
    bool handbrake;          /* The handbrake locks it */
    float grip;              /* Force that it stands, in times its load (default 1.2) */
} mge_vehicle_wheel;

typedef struct mge_vehicle_desc {
    size_t struct_size;
    float acceleration;  /* m/s2 from standstill; less and less up to top_speed (default 12) */
    float top_speed;     /* m/s */
    float reverse_speed; /* m/s */
    float braking;       /* m/s2 */
    float coasting;      /* m/s2 that it loses without throttle */
    bool traction_control;
    bool anti_lock;
    bool auto_hold;             /* Without throttle, it brakes when it's almost stopped */
    float max_steer;            /* Radians */
    float steer_speed;          /* Radians per second */
    bool steer_assist;          /* At speed, turns the wheels no more than the grip can use */
    float suspension_frequency; /* Hz: 1.5 is soft, 4 hard */
    float suspension_damping;   /* 1 = doesn't bounce */
    float peak_slip;            /* More = lazier tires */
    float slide_grip;           /* Share of the grip left when a tire slides: less = drifts more */
    float stability;            /* 0 = may tip over, 1 = never */
    float downforce;            /* Extra weight at top speed, in times its own */
} mge_vehicle_desc;

typedef struct mge_vehicle_state {
    size_t struct_size;
    float speed; /* m/s forward */
    int32_t wheel_count;
    int32_t grounded_wheels;
} mge_vehicle_state;

typedef struct mge_vehicle_wheel_state {
    size_t struct_size;
    float position[3]; /* World space, to draw it: the wheel turns around its local x axis */
    float rotation[4];
    bool grounded;
    mge_entity ground; /* The body under it; MGE_NULL_ENTITY = voxels, or nothing */
    float contact_point[3];
    float contact_normal[3];
    float length;      /* Of the spring */
    float steer_angle; /* Radians, right is positive */
    float spin;        /* rad/s, forward is positive */
    float load;        /* N */
    float skid;        /* m/s at which the tire slides: marks, smoke, sound */
} mge_vehicle_wheel_state;

MGE_C_API void mge_vehicle_desc_default(mge_vehicle_desc* desc);
MGE_C_API void mge_vehicle_wheel_default(mge_vehicle_wheel* wheel);
/* The four wheels of a car: track between left and right, wheelbase between front and rear, attached at
 * height over the center of the body. Front left, front right, rear left, rear right; the front ones steer.
 */
MGE_C_API void mge_vehicle_car_wheels(float track, float wheelbase, float height, float wheel_radius,
                                      mge_vehicle_drive drive, mge_vehicle_wheel out_wheels[4]);
/* Adds or replaces the entity's vehicle; it also needs a Transform and a rigid body that rotates. wheels NULL
 * = the ones it has, as they are: to change the rest while it drives. desc NULL = defaults. */
MGE_C_API mge_result mge_vehicle_set(mge_app* app, mge_entity entity, const mge_vehicle_desc* desc,
                                     const mge_vehicle_wheel* wheels, size_t wheel_count);
MGE_C_API bool mge_vehicle_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_vehicle_remove(mge_app* app, mge_entity entity);
/* throttle -1..1 (against the movement it brakes first), brake 0..1, steer -1..1 (right is positive),
 * handbrake 0..1. They stay until the next call. */
MGE_C_API mge_result mge_vehicle_set_input(mge_app* app, mge_entity entity, float throttle, float brake,
                                           float steer, float handbrake);
/* What a wheel drives on: 1.2 asphalt, 0.6 grass, 0.15 ice. wheel -1 = all. */
MGE_C_API mge_result mge_vehicle_set_grip(mge_app* app, mge_entity entity, int32_t wheel, float grip);
/* Set out_state->struct_size first, in both. */
MGE_C_API mge_result mge_vehicle_get_state(mge_app* app, mge_entity entity, mge_vehicle_state* out_state);
MGE_C_API mge_result mge_vehicle_get_wheel(mge_app* app, mge_entity entity, int32_t wheel,
                                           mge_vehicle_wheel_state* out_state);

/* --- Ropes and cloths (#512) ---
 * A grid of particles in world space, one row for a rope, that mge_physics_world_step moves. They collide
 * with voxels, rigid bodies and characters but don't push them. Particle (column, row) is row * columns +
 * column. */
typedef struct mge_soft_body_desc {
    size_t struct_size;
    float radius;   /* Half the thickness (default 0.02) */
    float mass;     /* kg, of the whole */
    float friction; /* Default 0.5 */
    float gravity_scale;
    float damping;   /* Speed that it loses, 1/s */
    float drag;      /* How much air slows it down and wind pushes it (default 1) */
    float stretch;   /* Rope: share that it gets longer per N. Cloth: per N on each metre. 0 by default */
    float shear;     /* Cloth: how much its squares give into rhombs, m/N. More = softer folds */
    float stiffness; /* Against bending. Rope: N·m2 (1 = a hose), cloth: N·m (0.01 = canvas) */
    bool can_sleep;
} mge_soft_body_desc;

typedef struct mge_soft_body_state {
    size_t struct_size;
    int32_t columns;
    int32_t rows; /* 1 = a rope */
    int32_t pins;
    bool sleeping;
} mge_soft_body_state;

typedef struct mge_soft_mesh_options {
    size_t struct_size;
    int32_t sides;     /* Of a rope (default 8) */
    int32_t smoothing; /* Of a rope: pieces drawn between two particles (default 2) */
    float color[4];
    float uv_scale[2]; /* Cloth: the whole of it is 0..uv_scale. Rope: around, and per metre */
} mge_soft_mesh_options;

MGE_C_API void mge_soft_body_desc_default(mge_soft_body_desc* desc);
/* Adds or replaces the entity's soft body with a rope of 2 particles or more. length 0 = the distance between
 * the ends; if longer it hangs down. It needs pins to stay up. The entity needs no Transform. desc NULL =
 * defaults, in both. */
MGE_C_API mge_result mge_soft_body_set_rope(mge_app* app, mge_entity entity, const float from[3],
                                            const float to[3], int32_t particles, float length,
                                            const mge_soft_body_desc* desc);
/* A rectangle from its corner (0, 0) along `right`, with `columns` particles, and along `down`. */
MGE_C_API mge_result mge_soft_body_set_cloth(mge_app* app, mge_entity entity, const float corner[3],
                                             const float right[3], const float down[3], int32_t columns,
                                             int32_t rows, const mge_soft_body_desc* desc);
/* Changes the settings of the one that it has, and wakes it. */
MGE_C_API mge_result mge_soft_body_set_desc(mge_app* app, mge_entity entity, const mge_soft_body_desc* desc);
MGE_C_API bool mge_soft_body_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_soft_body_remove(mge_app* app, mge_entity entity);
/* Holds a particle where it is now: to an entity with a Transform, that it follows, or to the world with
 * MGE_NULL_ENTITY. */
MGE_C_API mge_result mge_soft_body_pin(mge_app* app, mge_entity entity, uint32_t particle, mge_entity to);
MGE_C_API mge_result mge_soft_body_unpin(mge_app* app, mge_entity entity, uint32_t particle);
MGE_C_API mge_result mge_soft_body_wake(mge_app* app, mge_entity entity);
/* All of it at once, with its pins to the world: teleports. */
MGE_C_API mge_result mge_soft_body_shift(mge_app* app, mge_entity entity, const float offset[3]);
/* Set out_state->struct_size first. */
MGE_C_API mge_result mge_soft_body_get_state(mge_app* app, mge_entity entity, mge_soft_body_state* out_state);
/* Up to max_particles positions, x y z. Returns how many particles it has; out_positions may be NULL. */
MGE_C_API int32_t mge_soft_body_positions(mge_app* app, mge_entity entity, float* out_positions,
                                          int32_t max_particles);

MGE_C_API void mge_soft_mesh_options_default(mge_soft_mesh_options* options);
/* Makes of a mesh from mge_mesh_create_dynamic the shape of the soft body, in world space (draw it with an
 * identity matrix), between its last two steps: alpha = mge_time_alpha. Once per frame. options may be NULL.
 */
MGE_C_API mge_result mge_soft_body_update_mesh(mge_app* app, mge_entity entity, mge_mesh* mesh, float alpha,
                                               const mge_soft_mesh_options* options);

/* --- Terrain (#525) ---
 * Ground as a grid of heights, x to the right and z towards the camera, drawn with less detail in the
 * distance. Characters, rigid bodies and vehicles stand on it, and all of them follow the edits. Everything
 * but the drawing works in headless apps too. */
typedef struct mge_terrain mge_terrain;
#define MGE_TERRAIN_LAYERS 8

/* samples_x x samples_z heights, 2 or more in each direction (2049 x 2049 with a spacing of 1 are 4 km2),
 * all 0. origin: where the first sample is; NULL = 0, 0, 0. app may be NULL: then it can't be drawn. NULL if
 * something is invalid. */
MGE_C_API mge_terrain* mge_terrain_create(mge_app* app, int32_t samples_x, int32_t samples_z, float spacing,
                                          const float origin[3]);
/* From the brightness of a PNG, its top row at the lowest z: black is min_height, white max_height. */
MGE_C_API mge_terrain* mge_terrain_create_from_png(mge_app* app, const char* path, float min_height,
                                                   float max_height, float spacing, const float origin[3]);
/* Bodies made of it stay as they are. */
MGE_C_API void mge_terrain_destroy(mge_terrain* terrain);
MGE_C_API void mge_terrain_get_size(const mge_terrain* terrain, int32_t* out_samples_x,
                                    int32_t* out_samples_z);
/* With everything on it: for worlds that move back to the origin. Not the bodies made of it: move their
 * Transform. */
MGE_C_API void mge_terrain_set_origin(mge_terrain* terrain, const float origin[3]);

/* Row after row, over the origin. count: of floats, and it has to be the one of the terrain. */
MGE_C_API mge_result mge_terrain_set_heights(mge_terrain* terrain, const float* heights, size_t count);
MGE_C_API mge_result mge_terrain_get_heights(const mge_terrain* terrain, float* out_heights, size_t count);

typedef struct mge_terrain_noise {
    size_t struct_size;
    uint32_t seed;
    float height;    /* The largest hills go from -height to height; ridged ones from 0 to height */
    float size;      /* Of the largest hills (default 200) */
    int32_t octaves; /* Each one adds hills of half the size and half the height (default 5) */
    float bend;  /* How far, in metres, everything is pushed around, for less regular shapes (default 0) */
    bool ridged; /* Sharp ranges of mountains */
    float sharpness; /* Ridged: 1 = a tent, more = steeper towards the top (default 2) */
} mge_terrain_noise;
MGE_C_API void mge_terrain_noise_default(mge_terrain_noise* noise);
/* Adds hills to the heights that there are, so several can be combined. */
MGE_C_API mge_result mge_terrain_add_noise(mge_terrain* terrain, const mge_terrain_noise* noise);

/* Round brushes in the world, strongest in the middle. After an edit, wake the bodies that lie there
 * (mge_rigid_body_wake). amount < 0 digs. */
MGE_C_API void mge_terrain_raise(mge_terrain* terrain, float x, float z, float radius, float amount);
/* Towards a height in the world; strength 1: all the way */
MGE_C_API void mge_terrain_flatten(mge_terrain* terrain, float x, float z, float radius, float height,
                                   float strength);
/* radius 0: all of the terrain; strength: how many times */
MGE_C_API void mge_terrain_smooth(mge_terrain* terrain, float x, float z, float radius, float strength);

/* In the world; beyond the border as at the border. */
MGE_C_API float mge_terrain_height_at(const mge_terrain* terrain, float x, float z);
MGE_C_API void mge_terrain_normal_at(const mge_terrain* terrain, float x, float z, float out_normal[3]);
MGE_C_API bool mge_terrain_raycast(const mge_terrain* terrain, const float origin[3],
                                   const float direction[3], float max_distance, float out_point[3],
                                   float out_normal[3]);

/* Which of the 8 layers is where: at first, layer 0 is everywhere. */
MGE_C_API void mge_terrain_paint(mge_terrain* terrain, float x, float z, float radius, int32_t layer,
                                 float strength);
/* Where a layer grows by itself; heights in the world, slopes in degrees (0 is flat) */
typedef struct mge_terrain_rule {
    size_t struct_size;
    int32_t layer;
    float min_height;
    float max_height;
    float height_blend; /* It fades in over this height (default 4) */
    float min_slope;
    float max_slope;
    float slope_blend;
    float strength;
    float noise; /* 0 to 1: patches where it doesn't grow, or less */
    float noise_size;
    uint32_t seed;
} mge_terrain_rule;
MGE_C_API void mge_terrain_rule_default(mge_terrain_rule* rule); /* Everywhere */
/* Each rule covers what is there with its layer, one after the other. */
MGE_C_API mge_result mge_terrain_apply_rules(mge_terrain* terrain, const mge_terrain_rule* rules,
                                             int32_t count);
/* The layer with the most weight, e.g. for the sound of steps */
MGE_C_API int32_t mge_terrain_layer_at(const mge_terrain* terrain, float x, float z);

typedef struct mge_terrain_layer {
    size_t struct_size;
    /* Copied, so they may be destroyed afterwards. NULL: none */
    const mge_texture* albedo;
    const mge_texture* normal;             /* Tangent space, +Y up */
    const mge_texture* metallic_roughness; /* g: roughness, b: metallic; times those below */
    float color[3];
    float tile_size; /* In the world, for one copy of the picture (default 4) */
    float roughness; /* With mge_terrain_settings.pbr */
    float metallic;
    float normal_scale;
    bool triplanar; /* Also seen from the sides, for cliffs */
} mge_terrain_layer;
typedef struct mge_terrain_settings {
    size_t struct_size;
    float detail; /* Up to how many samples from the camera all are drawn (default 128, 96 or more) */
    uint32_t texture_size; /* Of a layer (default 512). Only before the first layer and the first drawing */
    bool pbr;
    bool receives_decals;
    float variation; /* 0 to 1: brighter and darker patches, so that one doesn't see it repeat */
    float variation_size;
} mge_terrain_settings;
MGE_C_API void mge_terrain_settings_default(mge_terrain_settings* settings);
MGE_C_API mge_result mge_terrain_set_settings(mge_terrain* terrain, const mge_terrain_settings* settings);
MGE_C_API void mge_terrain_layer_default(mge_terrain_layer* layer);
MGE_C_API mge_result mge_terrain_set_layer(mge_terrain* terrain, int32_t index,
                                           const mge_terrain_layer* layer);
/* In on_render, like mge_renderer_draw_mesh. */
MGE_C_API void mge_renderer_draw_terrain(mge_app* app, mge_terrain* terrain);

/* The entity's rigid body becomes the ground, for mge_physics_world_step. It needs a Transform, at 0, 0, 0
 * unless the ground should lie elsewhere. */
MGE_C_API mge_result mge_rigid_body_set_terrain(mge_app* app, mge_entity entity, const mge_terrain* terrain);

typedef struct mge_terrain_move {
    float feet[3];
    float ground_normal[3];
    bool grounded;
    bool on_steep_slope; /* Steeper than it can climb */
    bool hit_wall;
} mge_terrain_move;
/* Moves an upright capsule, such as a character, by delta: along the ground, up to slopes of max_slope
 * degrees. was_grounded: after the last step, so that it stays on the ground downhill. Gravity is part of
 * delta. */
MGE_C_API mge_result mge_terrain_move_capsule(const mge_terrain* terrain, const float feet[3], float radius,
                                              float height, const float delta[3], float max_slope,
                                              bool was_grounded, mge_terrain_move* out_move);

/* --- Water and reflections (#526) --- */

/* A surface of water along x and z: waves that move, what is under it bent and dimmed with the depth, foam
 * where it is shallow, and reflections of the sky, of reflection probes and of what is in view. That needs
 * mge_renderer_set_post, also with every effect off, or a render texture: without, one only sees through it a
 * little, as the picture of the window itself can't be read. */
typedef struct mge_water {
    size_t struct_size;
    float wave_height;       /* From the calm level to the highest crest, in metres. 0: calm */
    float wave_length;       /* Of the longest waves, from crest to crest */
    float wave_speed;        /* Times that of real waves of these lengths */
    float wave_direction[2]; /* Where they go to, in x and z */
    float wave_spread;       /* 0: all of them the same way; 1: up to 60 degrees to the sides */
    float color[3];          /* Light that deep water gives back */
    float absorption[3];     /* Of the light of what is under it, lost per metre. 0: like glass */
    float refraction;        /* How much the waves bend what is under it. 0: not at all */
    float ripples;           /* Strength of the small waves that only the light shows */
    float ripple_size;       /* Of the largest of them, in metres */
    float roughness;         /* Small for a small sharp sun */
    float reflection;        /* How much is mirrored; default 1 */
    bool screen_reflections; /* Also what else is in view (default true) */
    float foam_color[3];
    float foam; /* Where the water is less deep than this, in metres. 0: none */
} mge_water;

MGE_C_API void mge_water_default(mge_water* water);
/* In on_render, like mge_renderer_draw_mesh; drawn after everything opaque. The mesh is flat, with vertices
 * every metre or so if the waves should be seen (mge_mesh_create_grid). NULL water: the defaults. time: in
 * seconds, such as mge_time_elapsed */
MGE_C_API mge_result mge_renderer_draw_water(mge_app* app, mge_mesh* mesh, const float model[16],
                                             const mge_water* water, double time);
/* The same waves, for what floats on them or dives: above the calm level at x, z in the world */
MGE_C_API float mge_water_height_at(const mge_water* water, float x, float z, double time);
MGE_C_API void mge_water_normal_at(const mge_water* water, float x, float z, double time,
                                   float out_normal[3]);

/* Component: what the place looks like from here, in all directions, for the glTF models, terrain with pbr
 * and water in its box. Everything drawn in on_render is in the picture, which is taken by itself, one per
 * frame, and again when the entity moves or `revision` changes. The box is around the entity's Transform;
 * give a room one that ends at the walls. Smaller probes cover larger ones. */
typedef struct mge_reflection_probe {
    float size[3];
    float offset[3]; /* From the middle of the box to where the picture is taken */
    float blend;     /* Outside of the box it fades over this many metres (default 0.5) */
    float intensity;
    float diffuse;       /* 0 to 1: how much it also replaces the ambient light; default 0 */
    bool box_projection; /* Default true; false: as if everything were far away (outside) */
    bool enabled;
    uint32_t layers; /* Of mge_renderer_set_draw_layers: what is in the picture. Leave out what moves */
    uint32_t revision;
} mge_reflection_probe;

MGE_C_API void mge_reflection_probe_default(mge_reflection_probe* probe);
MGE_C_API mge_result mge_reflection_probe_set(mge_app* app, mge_entity entity,
                                              const mge_reflection_probe* probe);
MGE_C_API mge_result mge_reflection_probe_get(mge_app* app, mge_entity entity,
                                              mge_reflection_probe* out_probe);
MGE_C_API bool mge_reflection_probe_has(mge_app* app, mge_entity entity);
MGE_C_API void mge_reflection_probe_remove(mge_app* app, mge_entity entity);
/* Takes the pictures of all probes again, after the light or the scene changed */
MGE_C_API void mge_renderer_refresh_probes(mge_app* app);

/* Reflections of what the camera sees, on smooth glTF models and terrain with pbr (off by default). They
 * show the frame before, and only what is in it: a probe or the sky fills in the rest. Like the water they
 * need mge_renderer_set_post. */
typedef struct mge_screen_reflections {
    size_t struct_size;
    bool enabled;
    float max_distance;  /* How far away a surface sees something, in metres (default 30) */
    float max_roughness; /* Rougher surfaces don't have them (default 0.45) */
    float thickness;     /* How far behind something a ray still hits it, in metres (default 0.4) */
    float intensity;     /* 1: they replace the other reflections */
    int32_t steps;       /* Along each ray, up to 256 (default 40) */
} mge_screen_reflections;

MGE_C_API void mge_screen_reflections_default(mge_screen_reflections* settings); /* enabled = true */
/* NULL: off */
MGE_C_API mge_result mge_renderer_set_screen_reflections(mge_app* app,
                                                         const mge_screen_reflections* settings);

/* --- Volumetric fog (#527) --- */

/* Fog with a body: the sun, through its shadows, and the local lights are seen in it as shafts and halos. On
 * everything that is drawn in 3D: meshes, models, terrain, water, particles and the sky. mge_lighting's own
 * fog is a colour that grows with distance; both can be on. */
typedef struct mge_volumetric_fog {
    size_t struct_size;
    bool enabled;
    float density;    /* Of the light that is lost in each metre (default 0.02) */
    float color[3];   /* Of the light that it sends on (default white); darker: smoke */
    float anisotropy; /* 0: to all sides; towards 1: on ahead, a glow around the sun (default 0.4) */
    float sun;        /* How much of each light is seen in it (default 1) */
    float local_lights;
    float ambient;
    float base_height;    /* Up to there it is this dense, in metres */
    float height_falloff; /* Above, times exp(-falloff * metres). 0: the same everywhere (default) */
    float distance;       /* In metres (default 80). What is farther away gets the fog up to there */
    float noise;          /* Banks of fog. 0: even (default); 1: with holes */
    float noise_size;     /* In metres (default 8) */
    float wind[3];        /* Moves the banks, in metres per second */
    uint32_t cells[3];    /* Across, up and into the picture (default 160, 90, 64) */
    uint32_t samples;     /* In each cell, up to 16 (default 2): more for thin shafts */
} mge_volumetric_fog;

MGE_C_API void mge_volumetric_fog_default(mge_volumetric_fog* settings); /* enabled = true */
/* NULL: off, as it is at first */
MGE_C_API mge_result mge_renderer_set_volumetric_fog(mge_app* app, const mge_volumetric_fog* settings);

/* --- Joints (#509) ---
 * They hold two bodies together where they are when the joint is made, or one to the world. Angles, positions
 * and motors say how body a moves as seen from b. A joint goes away with its bodies. */
typedef uint32_t mge_joint;
#define MGE_JOINT_INVALID 0xFFFFFFFFu

typedef enum mge_joint_type {
    MGE_JOINT_FIXED = 0,
    MGE_JOINT_HINGE = 1,    /* Around axis through anchor; limits in radians */
    MGE_JOINT_SLIDER = 2,   /* Along axis; limits in metres */
    MGE_JOINT_BALL = 3,     /* At anchor */
    MGE_JOINT_DISTANCE = 4, /* Between anchor (on a) and anchor_b (on b); limits in metres, < 0 = as now */
    MGE_JOINT_CONE = 5      /* A ball that leans up to cone_angle from axis; the limits are of its twist */
} mge_joint_type;

typedef struct mge_joint_desc {
    size_t struct_size;
    mge_joint_type type;
    float anchor[3]; /* World space */
    float axis[3];
    float anchor_b[3];
    float min_limit, max_limit; /* Hinge: default the full turn; slider: unlimited; distance: as now */
    bool motor;                 /* Hinge, slider */
    float motor_speed;          /* rad/s or m/s */
    float max_motor_force;      /* N·m or N */
    float break_force;          /* N; 0 = unbreakable */
    float cone_angle;           /* Cone: radians */
    float frequency;            /* Distance: Hz; > 0 makes a spring of it */
    float damping;              /* Distance: 0..1 */
    bool collide_connected;     /* Whether the two bodies also collide with each other */
} mge_joint_desc;

MGE_C_API void mge_joint_desc_default(mge_joint_desc* desc, mge_joint_type type);
/* b = MGE_NULL_ENTITY attaches a to the world. MGE_JOINT_INVALID on failure. */
MGE_C_API mge_joint mge_joint_add(mge_physics_world* world, mge_app* app, mge_entity a, mge_entity b,
                                  const mge_joint_desc* desc);
MGE_C_API void mge_joint_remove(mge_physics_world* world, mge_joint joint);
/* False once it was removed, broke or lost one of its bodies. */
MGE_C_API bool mge_joint_exists(const mge_physics_world* world, mge_joint joint);
MGE_C_API mge_result mge_joint_set_motor(mge_physics_world* world, mge_joint joint, bool enabled,
                                         float speed);
/* Hinge angle (radians) or slider position (metres) since creation; 0 for other joints. */
MGE_C_API float mge_joint_position(const mge_physics_world* world, mge_joint joint);
/* Those that broke in the last step. Writes up to capacity and returns how many there are. */
MGE_C_API int32_t mge_physics_world_broken_joints(const mge_physics_world* world, mge_joint* out_joints,
                                                  int32_t capacity);
/* After a rebase of a floating origin, with its shift: moves what holds bodies to the world. */
MGE_C_API void mge_physics_world_shift_origin(mge_physics_world* world, const float shift[3]);

/* --- 2D rigid bodies (#510) ---
 * Boxes, circles, capsules and convex polygons in the xy plane of their Transform, y down, that roll, stack
 * and hang from joints. Angles and spins are around z, clockwise on screen. Headless and deterministic. */
typedef struct mge_physics2d_world mge_physics2d_world;

typedef enum mge_shape2d {
    MGE_SHAPE2D_BOX = 0,
    MGE_SHAPE2D_CIRCLE = 1,
    MGE_SHAPE2D_CAPSULE = 2, /* Along local y */
    MGE_SHAPE2D_POLYGON = 3
} mge_shape2d;

#define MGE_POLYGON2D_MAX_CORNERS 8

typedef struct mge_body2d_desc {
    size_t struct_size;
    mge_shape2d shape;
    float half_extents[2];                        /* Box */
    float radius;                                 /* Circle, capsule */
    float height;                                 /* Capsule: total, with both caps */
    float corners[2 * MGE_POLYGON2D_MAX_CORNERS]; /* Polygon: xy pairs. It is their convex hull. */
    int32_t corner_count;
    float offset[2]; /* From the Transform to the shape */
    uint32_t layer;  /* Bits: the layers it is on */
    uint32_t mask;   /* Bits: the layers it interacts with */
    bool is_trigger; /* Stops nothing: see mge_physics2d_world_trigger_events */
    bool one_way;    /* Box with mass 0: only stops what comes from above */
    bool rotates;
    float mass; /* 0 = nothing moves it but the game, through its Transform, and it pushes what is on it */
    float friction;
    float restitution;
    float gravity_scale;
    float linear_damping;
    float angular_damping;
    float velocity[2];
    float angular_velocity; /* rad/s */
    bool grounded;          /* Only read: resting on something after the last step */
    bool can_sleep;         /* At rest, it costs nothing until something disturbs it */
    bool sleeping;          /* Only read */
} mge_body2d_desc;

/* A body of mass 1 that rotates, on layer 1 and in contact with all, with struct_size set. */
MGE_C_API void mge_body2d_desc_default(mge_body2d_desc* desc, mge_shape2d shape);
/* Adds or replaces the entity's 2D collider and body. */
MGE_C_API mge_result mge_body2d_set_desc(mge_app* app, mge_entity entity, const mge_body2d_desc* desc);
/* Set out_desc->struct_size first. */
MGE_C_API mge_result mge_body2d_get_desc(mge_app* app, mge_entity entity, mge_body2d_desc* out_desc);
MGE_C_API void mge_body2d_remove(mge_app* app, mge_entity entity);
/* Either may be NULL: that one stays as it is. */
MGE_C_API mge_result mge_body2d_set_velocity(mge_app* app, mge_entity entity, const float linear[2],
                                             const float* angular);
/* A hit, in mass x speed, at a point of the world (NULL: at the center of mass, without spin). */
MGE_C_API mge_result mge_body2d_apply_impulse(mge_app* app, mge_entity entity, const float impulse[2],
                                              const float point[2]);
/* Like mge_rigid_body_wake. */
MGE_C_API mge_result mge_body2d_wake(mge_app* app, mge_entity entity);

/* gravity may be NULL (0, 35). */
MGE_C_API mge_physics2d_world* mge_physics2d_world_create(const float gravity[2]);
MGE_C_API void mge_physics2d_world_destroy(mge_physics2d_world* world);
/* Small steps per step (4 by default): more for tall stacks and heavy loads on chains. */
MGE_C_API mge_result mge_physics2d_world_set_substeps(mge_physics2d_world* world, int32_t substeps);
/* Size of a common body (1 by default): 32 or so if the world is in pixels. It scales how slow is still and
 * how much shapes may overlap, and the speed limit (60 units/s). */
MGE_C_API mge_result mge_physics2d_world_set_unit(mge_physics2d_world* world, float unit);
/* Like mge_physics_world_set_sleep, in units per second. */
MGE_C_API mge_result mge_physics2d_world_set_sleep(mge_physics2d_world* world, float velocity, float delay);
MGE_C_API int32_t mge_physics2d_world_sleeping_count(const mge_physics2d_world* world);

/* Values of mge_physics2d_world_set_tiles. UP and DOWN: towards the right. */
typedef enum mge_tile2d {
    MGE_TILE2D_EMPTY = 0,
    MGE_TILE2D_SOLID = 1,
    MGE_TILE2D_ONE_WAY = 2, /* Only stops what comes from above */
    MGE_TILE2D_SLOPE_UP = 3,
    MGE_TILE2D_SLOPE_DOWN = 4,
    MGE_TILE2D_SLOPE_UP_LOW = 5, /* Half as steep: two tiles each */
    MGE_TILE2D_SLOPE_UP_HIGH = 6,
    MGE_TILE2D_SLOPE_DOWN_HIGH = 7,
    MGE_TILE2D_SLOPE_DOWN_LOW = 8
} mge_tile2d;

/* Ground of width x height tiles (mge_tile2d), by rows from the top, copied. The first one covers from the
 * origin of the world to tile_size. Nothing around them. NULL removes them. */
MGE_C_API mge_result mge_physics2d_world_set_tiles(mge_physics2d_world* world, const uint8_t* tiles,
                                                   int32_t width, int32_t height, const float tile_size[2]);
/* Moves every 2D body of the app (call it from on_fixed_update). */
MGE_C_API mge_result mge_physics2d_world_step(mge_physics2d_world* world, mge_app* app, float dt);

typedef struct mge_raycast2d_hit {
    mge_entity entity; /* MGE_NULL_ENTITY: a tile */
    float point[2];
    float normal[2];
    float distance;
} mge_raycast2d_hit;

/* The nearest solid shape or tile, where they were after the last step. mask: layers of bodies to look for.
 */
MGE_C_API bool mge_physics2d_world_raycast(const mge_physics2d_world* world, const float origin[2],
                                           const float direction[2], float max_distance, uint32_t mask,
                                           mge_raycast2d_hit* out_hit);

typedef struct mge_trigger2d_event {
    mge_entity trigger;
    mge_entity other;
    bool entered; /* false: it left */
} mge_trigger2d_event;

/* What entered or left a trigger in the last step. Writes up to capacity and returns how many there are. */
MGE_C_API int32_t mge_physics2d_world_trigger_events(const mge_physics2d_world* world,
                                                     mge_trigger2d_event* out_events, int32_t capacity);

/* Joints: like those in 3D (mge_joint). */
typedef enum mge_joint2d_type {
    MGE_JOINT2D_WELD = 0,
    MGE_JOINT2D_REVOLUTE = 1, /* Around anchor; limits in radians */
    MGE_JOINT2D_DISTANCE = 2  /* Between anchor (on a) and anchor_b (on b); limits < 0 = as now */
} mge_joint2d_type;

typedef struct mge_joint2d_desc {
    size_t struct_size;
    mge_joint2d_type type;
    float anchor[2]; /* World space */
    float anchor_b[2];
    float min_limit, max_limit; /* Revolute: default the full turn; distance: as now */
    bool motor;                 /* Revolute */
    float motor_speed;          /* rad/s */
    float max_motor_torque;
    float break_force;      /* 0 = unbreakable */
    float frequency;        /* Distance: Hz; > 0 makes a spring of it */
    float damping;          /* Distance: 0..1 */
    bool collide_connected; /* Whether the two bodies also collide with each other */
} mge_joint2d_desc;

MGE_C_API void mge_joint2d_desc_default(mge_joint2d_desc* desc, mge_joint2d_type type);
/* b = MGE_NULL_ENTITY attaches a to the world. MGE_JOINT_INVALID on failure. */
MGE_C_API mge_joint mge_joint2d_add(mge_physics2d_world* world, mge_app* app, mge_entity a, mge_entity b,
                                    const mge_joint2d_desc* desc);
MGE_C_API void mge_joint2d_remove(mge_physics2d_world* world, mge_joint joint);
MGE_C_API bool mge_joint2d_exists(const mge_physics2d_world* world, mge_joint joint);
MGE_C_API mge_result mge_joint2d_set_motor(mge_physics2d_world* world, mge_joint joint, bool enabled,
                                           float speed);
/* Radians that a revolute joint has turned since creation; 0 for the others. */
MGE_C_API float mge_joint2d_angle(const mge_physics2d_world* world, mge_joint joint);
/* Like mge_physics_world_broken_joints. */
MGE_C_API int32_t mge_physics2d_world_broken_joints(const mge_physics2d_world* world, mge_joint* out_joints,
                                                    int32_t capacity);

/* --- Jolt physics (#382) ---
 * Optional: built with -DMGE_WITH_JOLT=ON. Without it mge_jolt_available() is false, creating a world returns
 * NULL and the other calls report MGE_ERROR_UNSUPPORTED (or do nothing). Worlds are independent of apps;
 * single-threaded and deterministic. */
typedef struct mge_jolt_world mge_jolt_world;
typedef uint32_t mge_jolt_body;
typedef uint32_t mge_jolt_joint;
#define MGE_JOLT_INVALID 0xFFFFFFFFu /* No body (a joint's second body: the world) / failed creation */

typedef enum mge_jolt_shape {
    MGE_JOLT_BOX = 0,
    MGE_JOLT_SPHERE = 1,
    MGE_JOLT_CAPSULE = 2, /* Along local y: radius + half_height of the cylinder part */
    MGE_JOLT_CYLINDER = 3
} mge_jolt_shape;

typedef enum mge_jolt_motion {
    MGE_JOLT_STATIC = 0,
    MGE_JOLT_KINEMATIC = 1,
    MGE_JOLT_DYNAMIC = 2
} mge_jolt_motion;

typedef struct mge_jolt_body_desc {
    size_t struct_size;
    mge_jolt_shape shape;
    mge_jolt_motion motion;
    float half_extents[3]; /* Box */
    float radius;          /* Sphere, capsule, cylinder */
    float half_height;     /* Capsule, cylinder */
    float mass;            /* kg; 0 = from the volume at 1000 kg/m^3 */
    float friction;
    float restitution;
    float linear_damping;
    float angular_damping;
    float gravity_factor;
    bool sensor;     /* Reports contacts but doesn't collide */
    bool continuous; /* Against tunnelling (fast projectiles) */
    uint32_t user_data;
    uint32_t collision_group; /* Bodies sharing a non-zero group never collide */
} mge_jolt_body_desc;

typedef enum mge_jolt_joint_type {
    MGE_JOLT_JOINT_FIXED = 0,
    MGE_JOLT_JOINT_HINGE = 1,  /* Around axis through anchor; limits in radians */
    MGE_JOLT_JOINT_SLIDER = 2, /* Along axis; limits in metres */
    MGE_JOLT_JOINT_BALL = 3,
    MGE_JOLT_JOINT_DISTANCE = 4 /* Between anchor (on a) and anchor_b (on b); limits in metres */
} mge_jolt_joint_type;

typedef struct mge_jolt_joint_desc {
    size_t struct_size;
    mge_jolt_joint_type type;
    float anchor[3]; /* World space */
    float axis[3];
    float anchor_b[3];
    float min_limit,
        max_limit; /* Hinge: default the full turn; slider / distance: default unlimited / current */
    bool motor;
    float motor_speed;     /* rad/s or m/s */
    float max_motor_force; /* N·m or N */
    float break_force;     /* 0 = unbreakable */
} mge_jolt_joint_desc;

typedef struct mge_jolt_ray_hit {
    mge_jolt_body body;
    float distance;
    float point[3];
    float normal[3];
} mge_jolt_ray_hit;

MGE_C_API bool mge_jolt_available(void);
/* A dynamic 1 m box (struct_size set). */
MGE_C_API void mge_jolt_body_desc_default(mge_jolt_body_desc* desc);
MGE_C_API void mge_jolt_joint_desc_default(mge_jolt_joint_desc* desc, mge_jolt_joint_type type);
/* gravity may be NULL (0, -9.81, 0). */
MGE_C_API mge_jolt_world* mge_jolt_world_create(const float gravity[3]);
MGE_C_API void mge_jolt_world_destroy(mge_jolt_world* world);
MGE_C_API void mge_jolt_world_step(mge_jolt_world* world, float dt);
MGE_C_API uint32_t mge_jolt_world_body_count(const mge_jolt_world* world);
/* rotation may be NULL (identity). Returns MGE_JOLT_INVALID on failure. */
MGE_C_API mge_jolt_body mge_jolt_body_add(mge_jolt_world* world, const mge_jolt_body_desc* desc,
                                          const float position[3], const float rotation[4]);
MGE_C_API void mge_jolt_body_remove(mge_jolt_world* world, mge_jolt_body body);
MGE_C_API mge_result mge_jolt_body_get_transform(const mge_jolt_world* world, mge_jolt_body body,
                                                 float out_position[3], float out_rotation[4]);
MGE_C_API mge_result mge_jolt_body_set_transform(mge_jolt_world* world, mge_jolt_body body,
                                                 const float position[3], const float rotation[4]);
MGE_C_API mge_result mge_jolt_body_get_velocity(const mge_jolt_world* world, mge_jolt_body body,
                                                float out_linear[3]);
MGE_C_API mge_result mge_jolt_body_set_velocity(mge_jolt_world* world, mge_jolt_body body,
                                                const float linear[3]);
MGE_C_API mge_result mge_jolt_body_add_impulse(mge_jolt_world* world, mge_jolt_body body,
                                               const float impulse[3]);
MGE_C_API mge_result mge_jolt_body_add_force(mge_jolt_world* world, mge_jolt_body body, const float force[3]);
/* b = MGE_JOLT_INVALID attaches a to the world. */
MGE_C_API mge_jolt_joint mge_jolt_joint_add(mge_jolt_world* world, mge_jolt_body a, mge_jolt_body b,
                                            const mge_jolt_joint_desc* desc);
MGE_C_API void mge_jolt_joint_remove(mge_jolt_world* world, mge_jolt_joint joint);
/* Hinge angle (radians) or slider position (metres) since creation; 0 for other joints. */
MGE_C_API float mge_jolt_joint_position(const mge_jolt_world* world, mge_jolt_joint joint);
MGE_C_API bool mge_jolt_joint_is_broken(const mge_jolt_world* world, mge_jolt_joint joint);
MGE_C_API bool mge_jolt_raycast(const mge_jolt_world* world, const float origin[3], const float direction[3],
                                float max_distance, mge_jolt_ray_hit* out_hit);
/* ECS: a body created from desc at the entity's Transform by the next mge_jolt_world_step_app, which steps
 * the world and writes dynamic bodies back to their Transforms (call it from on_fixed_update). */
MGE_C_API mge_result mge_jolt_component_set(mge_app* app, mge_entity entity, const mge_jolt_body_desc* desc);
MGE_C_API mge_jolt_body mge_jolt_component_body(mge_app* app, mge_entity entity);
MGE_C_API void mge_jolt_world_step_app(mge_jolt_world* world, mge_app* app, float dt);

/* --- Networking (#382, headless) ---
 * Datagram transports (UDP, or a deterministic in-memory simulator for tests), client/server sessions with
 * reliable and unreliable messages, and replication of reflected components. Everything is polled with an
 * explicit time in seconds. */
typedef struct mge_net_simulator mge_net_simulator;
typedef struct mge_net_transport mge_net_transport;
typedef struct mge_net_server mge_net_server;
typedef struct mge_net_client mge_net_client;
typedef uint32_t mge_net_client_id;
#define MGE_NET_NO_CLIENT 0xFFFFFFFFu

typedef enum mge_net_channel {
    MGE_NET_UNRELIABLE = 0,
    MGE_NET_RELIABLE = 1
} mge_net_channel;

typedef enum mge_net_event_type {
    MGE_NET_CONNECTED = 0,
    MGE_NET_DISCONNECTED = 1,
    MGE_NET_MESSAGE = 2
} mge_net_event_type;

typedef struct mge_net_event {
    mge_net_event_type type;
    mge_net_client_id client; /* On a client: its own id */
    int32_t reason;           /* Disconnects: 1 requested, 2 timed out, 3 rejected, 4 server full, 5 kicked */
    mge_net_channel channel;
    const uint8_t* data; /* Messages: valid until the next poll on the same server / client */
    size_t size;
} mge_net_event;

typedef struct mge_net_config {
    size_t struct_size;
    uint32_t protocol_id; /* Both sides must match */
    double timeout;       /* Seconds of silence before a disconnect (default 5) */
    uint32_t max_clients; /* Server (default 16) */
} mge_net_config;

typedef struct mge_net_conditions {
    float latency_ms; /* One way */
    float jitter_ms;
    float loss;      /* 0..1 */
    float duplicate; /* 0..1 */
} mge_net_conditions;

MGE_C_API void mge_net_config_default(mge_net_config* config);
/* UDP on all interfaces; port 0 = any free port. NULL + mge_last_error when the socket can't be opened. */
MGE_C_API mge_net_transport* mge_net_udp_open(uint16_t port);
MGE_C_API mge_net_simulator* mge_net_simulator_create(uint64_t seed);
MGE_C_API void mge_net_simulator_destroy(mge_net_simulator* sim); /* After its endpoints */
MGE_C_API mge_net_transport* mge_net_simulator_endpoint(mge_net_simulator* sim, uint16_t port);
MGE_C_API void mge_net_simulator_set_conditions(mge_net_simulator* sim, const mge_net_conditions* conditions);
MGE_C_API void mge_net_simulator_advance(mge_net_simulator* sim, double seconds);
MGE_C_API double mge_net_simulator_now(const mge_net_simulator* sim);
MGE_C_API uint16_t mge_net_transport_port(const mge_net_transport* transport);
MGE_C_API void mge_net_transport_destroy(mge_net_transport* transport); /* After its server / client */

MGE_C_API mge_net_server* mge_net_server_create(mge_net_transport* transport, const mge_net_config* config);
MGE_C_API void mge_net_server_destroy(mge_net_server* server);
MGE_C_API void mge_net_server_update(mge_net_server* server, double now);
/* Next event since the last update (true), or false when there are none. */
MGE_C_API bool mge_net_server_poll(mge_net_server* server, mge_net_event* out_event);
MGE_C_API bool mge_net_server_send(mge_net_server* server, mge_net_client_id client, mge_net_channel channel,
                                   const void* data, size_t size);
MGE_C_API void mge_net_server_broadcast(mge_net_server* server, mge_net_channel channel, const void* data,
                                        size_t size);
MGE_C_API void mge_net_server_kick(mge_net_server* server, mge_net_client_id client);
MGE_C_API uint32_t mge_net_server_client_count(const mge_net_server* server);

typedef enum mge_net_client_state {
    MGE_NET_CLIENT_DISCONNECTED = 0,
    MGE_NET_CLIENT_CONNECTING = 1,
    MGE_NET_CLIENT_CONNECTED = 2
} mge_net_client_state;

MGE_C_API mge_net_client* mge_net_client_create(mge_net_transport* transport, const mge_net_config* config);
MGE_C_API void mge_net_client_destroy(mge_net_client* client);
/* address: "a.b.c.d:port" ("127.0.0.1:7777"). */
MGE_C_API mge_result mge_net_client_connect(mge_net_client* client, const char* address, double now);
MGE_C_API void mge_net_client_disconnect(mge_net_client* client);
MGE_C_API void mge_net_client_update(mge_net_client* client, double now);
MGE_C_API bool mge_net_client_poll(mge_net_client* client, mge_net_event* out_event);
MGE_C_API bool mge_net_client_send(mge_net_client* client, mge_net_channel channel, const void* data,
                                   size_t size);
MGE_C_API mge_net_client_state mge_net_client_get_state(const mge_net_client* client);
MGE_C_API mge_net_client_id mge_net_client_get_id(const mge_net_client* client);
MGE_C_API float mge_net_client_rtt_ms(const mge_net_client* client);

/* Replication: the server sends the replicated entities' components (reflected names, NULL = "Transform")
 * as snapshots; clients create and interpolate them, predict their own entity and reconcile. The same input
 * callback runs on the server (authoritative) and on the owning client (prediction). Replication handles
 * belong to an app: destroy them before mge_app_run returns (afterwards their calls do nothing). Session
 * events then come from the replication update: poll them from the server / client as usual. */
typedef struct mge_replication_server mge_replication_server;
typedef struct mge_replication_client mge_replication_client;
typedef void (*mge_net_input_fn)(mge_app* app, mge_entity entity, const uint8_t* input, size_t size, float dt,
                                 void* user_data);

MGE_C_API mge_replication_server* mge_replication_server_create(mge_app* app, mge_net_server* server,
                                                                const char* const* components,
                                                                size_t component_count);
MGE_C_API void mge_replication_server_destroy(mge_replication_server* replication);
/* owner = MGE_NET_NO_CLIENT: server-owned. */
MGE_C_API mge_result mge_replication_server_replicate(mge_replication_server* replication, mge_entity entity,
                                                      mge_net_client_id owner);
MGE_C_API void mge_replication_server_set_input(mge_replication_server* replication, mge_net_input_fn fn,
                                                void* user_data);
/* Updates the session too (no separate mge_net_server_update). */
MGE_C_API void mge_replication_server_update(mge_replication_server* replication, double now, float dt);

MGE_C_API mge_replication_client* mge_replication_client_create(mge_app* app, mge_net_client* client,
                                                                const char* const* components,
                                                                size_t component_count);
MGE_C_API void mge_replication_client_destroy(mge_replication_client* replication);
MGE_C_API void mge_replication_client_set_input(mge_replication_client* replication, mge_net_input_fn fn,
                                                void* user_data);
/* Sends this step's input (may be empty) and applies snapshots; updates the session too. */
MGE_C_API void mge_replication_client_update(mge_replication_client* replication, double now, float dt,
                                             const void* input, size_t input_size);
MGE_C_API void mge_replication_client_interpolate(mge_replication_client* replication, double now);
MGE_C_API mge_entity mge_replication_client_owned_entity(const mge_replication_client* replication);
MGE_C_API uint32_t mge_replication_client_entity_count(const mge_replication_client* replication);

/* --- Large worlds (#382) ---
 * Floating origin: the world position is origin (double) + local (float). Cell streaming loads scene cells
 * near a focus point through a C loader (called on the main thread) and destroys distant ones. Both belong to
 * an app: destroy them before mge_app_run returns. */
typedef struct mge_floating_origin mge_floating_origin;
typedef struct mge_cell_streamer mge_cell_streamer;

/* threshold: rebase when the focus is farther than this from the origin; granularity: origin snapping. */
MGE_C_API mge_floating_origin* mge_floating_origin_create(double threshold, double granularity);
MGE_C_API void mge_floating_origin_destroy(mge_floating_origin* origin);
/* Rebases the app's root Transforms when the focus passed the threshold: true + the shift applied (subtract
 * it from your own local positions). */
MGE_C_API bool mge_floating_origin_update(mge_floating_origin* origin, mge_app* app, const float focus[3],
                                          float out_shift[3]);
MGE_C_API void mge_floating_origin_get(const mge_floating_origin* origin, double out_origin[3]);
MGE_C_API void mge_floating_origin_to_world(const mge_floating_origin* origin, const float local[3],
                                            double out_world[3]);
MGE_C_API void mge_floating_origin_to_local(const mge_floating_origin* origin, const double world[3],
                                            float out_local[3]);
MGE_C_API int32_t mge_floating_origin_rebase_count(const mge_floating_origin* origin);

typedef struct mge_partition_settings {
    size_t struct_size;
    double cell_size;             /* default 256 */
    double load_radius;           /* Cells nearer than this load (default 512)… */
    double unload_radius;         /* …and unload beyond this (default 640, >= load_radius) */
    bool vertical;                /* false: cells on the xz grid; true: 3D cells */
    int32_t max_loads_per_update; /* default 4 */
} mge_partition_settings;

/* Returns the mge-scene JSON (as mge_scene_save writes it, positions relative to the cell's minimum corner)
 * for a cell, or NULL for an empty cell. The text is copied before the call returns. */
typedef const char* (*mge_cell_loader_fn)(int32_t x, int32_t y, int32_t z, void* user_data);

MGE_C_API void mge_partition_settings_default(mge_partition_settings* settings);
MGE_C_API mge_cell_streamer* mge_cell_streamer_create(mge_app* app, mge_floating_origin* origin,
                                                      const mge_partition_settings* settings,
                                                      mge_cell_loader_fn loader, void* user_data);
MGE_C_API void mge_cell_streamer_destroy(mge_cell_streamer* streamer);
/* focus: local position (relative to the floating origin). Unloads distant cells and asks the loader for up
 * to max_loads_per_update new ones, which appear in the world on the next update. */
MGE_C_API void mge_cell_streamer_update(mge_cell_streamer* streamer, const float focus[3]);
/* Loads and instantiates every cell wanted around focus now (loading screens, teleports). */
MGE_C_API void mge_cell_streamer_flush(mge_cell_streamer* streamer, const float focus[3]);
MGE_C_API uint32_t mge_cell_streamer_resident_count(const mge_cell_streamer* streamer);
MGE_C_API uint32_t mge_cell_streamer_entity_count(const mge_cell_streamer* streamer);
/* Entities of a resident cell (-1 when it isn't resident). */
MGE_C_API int32_t mge_cell_streamer_cell_entities(const mge_cell_streamer* streamer, int32_t x, int32_t y,
                                                  int32_t z);

/* --- Navigation (#380, headless: no app needed) ---
 * Y is up. Positions are float[3]; grid cells are int32 (x, y) pairs. Option structs may be NULL (defaults);
 * otherwise set struct_size = sizeof(struct). Results that fill caller buffers return the total count, which
 * may be larger than the capacity given (only `capacity` entries are written: call again with a bigger
 * buffer), 0 when there is no path, or -1 on invalid arguments (mge_last_error). */
typedef struct mge_navmesh mge_navmesh;
typedef struct mge_flow_field mge_flow_field;

typedef struct mge_nav_query_options {
    size_t struct_size;
    float max_snap_distance; /* Start/end farther than this from the mesh → no path (default 2) */
    int32_t max_expanded;    /* A* gives up after this many triangles (default 65536) */
    bool shortcut;           /* Drop corners that can be skipped in a straight line (default true) */
} mge_nav_query_options;

typedef struct mge_grid_path_options {
    size_t struct_size;
    bool allow_diagonal;  /* default true */
    bool cut_corners;     /* Diagonals need one free orthogonal neighbour instead of two (default false) */
    int32_t max_expanded; /* default 100000 */
    bool uniform_cost; /* mge_grid_find_path: free cells all cost 1, whatever their cost. Much faster around
                        * large obstacles (Jump Point Search; default false) */
} mge_grid_path_options;

/* Fills an options struct with the defaults (struct_size included). */
MGE_C_API void mge_nav_query_options_default(mge_nav_query_options* options);
MGE_C_API void mge_grid_path_options_default(mge_grid_path_options* options);

/* Builds a navmesh from a triangle list (positions: vertex_count × xyz; counter-clockwise front faces).
 * Steeper triangles than max_slope_degrees (<= 0 → 45) are not walkable. NULL on invalid input. */
MGE_C_API mge_navmesh* mge_navmesh_build(const float* positions, size_t vertex_count, const uint32_t* indices,
                                         size_t index_count, float max_slope_degrees);
MGE_C_API void mge_navmesh_destroy(mge_navmesh* mesh);
MGE_C_API int32_t mge_navmesh_triangle_count(const mge_navmesh* mesh);
MGE_C_API int32_t mge_navmesh_region_count(const mge_navmesh* mesh);
/* Off-mesh link (jump, ladder, teleport). cost < 0 → straight-line distance. Returns its index (reported in
 * paths), or -1 if an end is farther than max_snap_distance from the mesh. */
MGE_C_API int32_t mge_navmesh_add_link(mge_navmesh* mesh, const float start[3], const float end[3],
                                       bool bidirectional, float cost, uint32_t user_id,
                                       float max_snap_distance);
/* Path start → end: out_points gets xyz per point (capacity × 3 floats), out_links (optional) the off-mesh
 * link taken to reach each point or -1. Returns the number of points (see above). */
MGE_C_API int32_t mge_navmesh_find_path(const mge_navmesh* mesh, const float start[3], const float end[3],
                                        const mge_nav_query_options* options, float* out_points,
                                        int32_t* out_links, size_t capacity);
/* Straight line over the surface; true when it leaves the mesh (wall or drop) before `end`. out_fraction
 * (of start → end) and out_position are optional. */
MGE_C_API bool mge_navmesh_raycast(const mge_navmesh* mesh, const float start[3], const float end[3],
                                   float max_snap_distance, float* out_fraction, float out_position[3]);
/* Closest walkable point within max_distance; false when there is none. */
MGE_C_API bool mge_navmesh_find_nearest(const mge_navmesh* mesh, const float point[3], float max_distance,
                                        float out_position[3]);

/* A* on a grid of costs (width × height floats, row-major: costs[y * width + x]; <= 0 blocked, else the cost
 * of entering the cell). out_cells gets x, y per cell, start and goal included (capacity × 2 ints). Returns
 * the number of cells (see above). */
MGE_C_API int32_t mge_grid_find_path(int32_t width, int32_t height, const float* costs, int32_t start_x,
                                     int32_t start_y, int32_t goal_x, int32_t goal_y,
                                     const mge_grid_path_options* options, int32_t* out_cells,
                                     size_t capacity);
/* Flow field towards the nearest goal (goals: goal_count x, y pairs; same cost grid and rules as above). NULL
 * when no goal is usable or on invalid input. The costs are not kept. */
MGE_C_API mge_flow_field* mge_flow_field_build(int32_t width, int32_t height, const float* costs,
                                               const int32_t* goals, size_t goal_count,
                                               const mge_grid_path_options* options);
MGE_C_API void mge_flow_field_destroy(mge_flow_field* field);
/* Path cost from the cell to the nearest goal; INFINITY when blocked, outside or cut off. */
MGE_C_API float mge_flow_field_distance(const mge_flow_field* field, int32_t x, int32_t y);
/* The next cell towards the goal; false when the cell is a goal or unreachable. */
MGE_C_API bool mge_flow_field_next(const mge_flow_field* field, int32_t x, int32_t y, int32_t* out_x,
                                   int32_t* out_y);
/* Unit direction towards the goal at a cell, or smoothly at a position in cell units (cell (x, y) spans
 * [x, x + 1) × [y, y + 1)); 0, 0 when unreachable. */
MGE_C_API void mge_flow_field_direction(const mge_flow_field* field, int32_t x, int32_t y, float* out_dx,
                                        float* out_dy);
MGE_C_API void mge_flow_field_sample(const mge_flow_field* field, float x, float y, float* out_dx,
                                     float* out_dy);

/* --- Navigation on large maps and in the air (#518) ---
 * Both keep what they found out about the map, so that searches are quick, and look again only at what
 * changed. Several threads can search at the same time, while nobody calls an _update function. */

/* A large grid that many paths are searched on: 1024 × 1024 cells in a fraction of the time of
 * mge_grid_find_path. The paths are at most a few percent longer. */
typedef struct mge_grid_hierarchy mge_grid_hierarchy;
typedef struct mge_grid_hierarchy_options {
    size_t struct_size;
    int32_t chunk_size;  /* Cells along each side of a chunk, 8 to 64 (default 32) */
    bool allow_diagonal; /* default true */
    bool cut_corners;    /* default false */
} mge_grid_hierarchy_options;
MGE_C_API void mge_grid_hierarchy_options_default(mge_grid_hierarchy_options* options);
/* costs: as for mge_grid_find_path, but the free cells should cost 1 or more. They are copied. NULL on
 * invalid input. */
MGE_C_API mge_grid_hierarchy* mge_grid_hierarchy_create(int32_t width, int32_t height, const float* costs,
                                                        const mge_grid_hierarchy_options* options);
MGE_C_API void mge_grid_hierarchy_destroy(mge_grid_hierarchy* map);
/* Something was built or torn down. Takes effect with the next mge_grid_hierarchy_update. */
MGE_C_API void mge_grid_hierarchy_set_cost(mge_grid_hierarchy* map, int32_t x, int32_t y, float cost);
MGE_C_API void mge_grid_hierarchy_update(mge_grid_hierarchy* map);
/* As mge_grid_find_path */
MGE_C_API int32_t mge_grid_hierarchy_find_path(const mge_grid_hierarchy* map, int32_t start_x,
                                               int32_t start_y, int32_t goal_x, int32_t goal_y,
                                               int32_t* out_cells, size_t capacity);
/* Whether there is a way between two cells. Costs next to nothing. */
MGE_C_API bool mge_grid_hierarchy_connected(const mge_grid_hierarchy* map, int32_t ax, int32_t ay, int32_t bx,
                                            int32_t by);

/* The free space of a box of cells, for what flies or swims. Outside of the box all is solid. */
typedef struct mge_nav_volume mge_nav_volume;
typedef struct mge_nav_volume_settings {
    size_t struct_size;
    float origin[3];    /* The corner of the first cell (default 0, 0, 0) */
    float cell_size;    /* default 1 */
    float agent_radius; /* Keeps at least this far away from everything solid (default 0) */
} mge_nav_volume_settings;
MGE_C_API void mge_nav_volume_settings_default(mge_nav_volume_settings* settings);
/* 1 to 1024 cells along each side. solid: size_x * size_y * size_z values, solid[(z * size_y + y) * size_x +
 * x], not 0 = solid; NULL = all free. NULL on invalid input. */
MGE_C_API mge_nav_volume* mge_nav_volume_create(int32_t size_x, int32_t size_y, int32_t size_z,
                                                const uint8_t* solid,
                                                const mge_nav_volume_settings* settings);
/* The cells that the triangles touch are solid (positions: vertex_count × xyz). */
MGE_C_API mge_nav_volume* mge_nav_volume_create_from_triangles(int32_t size_x, int32_t size_y, int32_t size_z,
                                                               const float* positions, size_t vertex_count,
                                                               const uint32_t* indices, size_t index_count,
                                                               const mge_nav_volume_settings* settings);
MGE_C_API void mge_nav_volume_destroy(mge_nav_volume* volume);
/* Takes effect with the next mge_nav_volume_update. */
MGE_C_API void mge_nav_volume_set_solid(mge_nav_volume* volume, int32_t x, int32_t y, int32_t z, bool solid);
MGE_C_API void mge_nav_volume_update(mge_nav_volume* volume);
/* Whether an agent can be there. */
MGE_C_API bool mge_nav_volume_is_free(const mge_nav_volume* volume, const float point[3]);
/* As mge_navmesh_find_path; max_expanded counts cubes of free cells. */
MGE_C_API int32_t mge_nav_volume_find_path(const mge_nav_volume* volume, const float start[3],
                                           const float end[3], const mge_nav_query_options* options,
                                           float* out_points, size_t capacity);
/* A straight flight; true when something is in the way. out_fraction (of start → end) and out_position are
 * optional. */
MGE_C_API bool mge_nav_volume_raycast(const mge_nav_volume* volume, const float start[3], const float end[3],
                                      float* out_fraction, float out_position[3]);

/* --- Strategy toolkit (#517): fog of war, choosing units on the screen, orders for groups ---
 * On the ground plane, x/z, over a grid of cells. The handles don't belong to an app; destroy them when they
 * aren't needed any more. */
#define MGE_FOG_WALL 3.0e38f /* A height that nobody sees over */
#define MGE_FOG_TEAMS 8

/* Which cell a place is in: cell (x, y) covers origin + [x, x + 1) by [y, y + 1), times cell_size. NULL where
 * one is asked for = cells of 1 from 0, 0. */
typedef struct mge_grid_mapping {
    float origin_x, origin_z;
    float cell_size;
} mge_grid_mapping;

typedef enum mge_fog_state {
    MGE_FOG_HIDDEN = 0,
    MGE_FOG_EXPLORED = 1, /* Seen before, not now */
    MGE_FOG_VISIBLE = 2
} mge_fog_state;

typedef struct mge_fog_viewer {
    float radius;     /* In cells */
    int32_t team;     /* 0 to 7 */
    float eye_height; /* Sees over what is up to this much higher than its ground. MGE_FOG_WALL: over all */
} mge_fog_viewer;

typedef struct mge_fog mge_fog;
/* All hidden and flat. NULL if the size isn't one. */
MGE_C_API mge_fog* mge_fog_create(int32_t width, int32_t height);
MGE_C_API void mge_fog_destroy(mge_fog* fog);
/* A cell that is higher than a viewer's eyes can be seen, but not what is behind it. */
MGE_C_API void mge_fog_set_height(mge_fog* fog, int32_t x, int32_t y, float height);
/* What `team` sees also counts for `for_team`, but not the other way round. */
MGE_C_API void mge_fog_share_sight(mge_fog* fog, int32_t team, int32_t for_team, bool on);
MGE_C_API mge_fog_state mge_fog_get_state(const mge_fog* fog, int32_t x, int32_t y, int32_t team);
/* A viewer of the game's own, by a number that it chooses; call it again whenever it moves. False if there is
 * no such team. */
MGE_C_API bool mge_fog_look(mge_fog* fog, uint32_t viewer, int32_t x, int32_t y, const mge_fog_viewer* how);
MGE_C_API void mge_fog_forget(mge_fog* fog, uint32_t viewer);
/* Or entities (with a transform) that see. NULL = no longer. mge_fog_update, in on_fixed_update, looks where
 * all of them are now. */
MGE_C_API mge_result mge_fog_viewer_set(mge_app* app, mge_entity entity, const mge_fog_viewer* viewer);
MGE_C_API void mge_fog_update(mge_fog* fog, mge_app* app, const mge_grid_mapping* mapping);
/* As if it had been seen: a cell, or the whole map. */
MGE_C_API void mge_fog_explore(mge_fog* fog, int32_t x, int32_t y, int32_t team);
MGE_C_API void mge_fog_explore_all(mge_fog* fog, int32_t team);
/* What was explored, as JSON; good until the next call. mge_fog_load returns false, and changes nothing, if
 * it isn't that, or of another size. */
MGE_C_API const char* mge_fog_save(mge_fog* fog);
MGE_C_API bool mge_fog_load(mge_fog* fog, const char* json);
/* A team's fog as a picture to draw over the map: width * height RGBA pixels, first the row y = 0, black with
 * an alpha that fades. Returns whether it changed. mge_fog_pixels is NULL before the first update. */
MGE_C_API bool mge_fog_update_picture(mge_fog* fog, int32_t team, float dt);
MGE_C_API const uint8_t* mge_fog_pixels(const mge_fog* fog, int32_t team);

/* What the player can choose. */
typedef struct mge_selectable {
    float radius; /* Around the transform's position */
    int32_t team;
    int32_t kind;     /* Those that mge_selection_kind_at takes together */
    int32_t priority; /* A box takes only the ones with the highest: units before buildings */
    bool selected;    /* Written by the selection; mge_selectable_set ignores it */
} mge_selectable;
/* NULL = no longer. */
MGE_C_API mge_result mge_selectable_set(mge_app* app, mge_entity entity, const mge_selectable* selectable);
MGE_C_API bool mge_selectable_get(mge_app* app, mge_entity entity, mge_selectable* out_selectable);

/* A camera and the size of what it is drawn to. Points are pixels, origin top left, y down. */
typedef struct mge_screen_view {
    float view_projection[16];
    float width, height;
} mge_screen_view;
/* The camera of mge_renderer_set_camera, and the window. False without an app that runs. */
MGE_C_API bool mge_screen_view_get(mge_app* app, mge_screen_view* out_view);
/* Where a sphere is on the screen; false behind the camera. out_radius may be NULL. */
MGE_C_API bool mge_screen_view_project(const mge_screen_view* view, const float position[3], float radius,
                                       float out_point[2], float* out_radius);
/* Where the line of sight through a point meets the height `y`; false if it doesn't. */
MGE_C_API bool mge_screen_view_ground(const mge_screen_view* view, const float point[2], float y,
                                      float out_position[3]);
/* The selectable under a point, of any team, or at most `slop` pixels from it. The null entity if none is. */
MGE_C_API mge_entity mge_screen_view_entity_at(const mge_screen_view* view, mge_app* app,
                                               const float point[2], float slop);

typedef enum mge_select_mode {
    MGE_SELECT_REPLACE = 0,
    MGE_SELECT_ADD = 1,
    MGE_SELECT_TOGGLE = 2 /* Those that are in it leave */
} mge_select_mode;

/* What is chosen now, by one player and of one team (-1 = any). Each function returns how many that are. */
typedef struct mge_selection mge_selection;
MGE_C_API mge_selection* mge_selection_create(int32_t team);
MGE_C_API void mge_selection_destroy(mge_selection* selection);
MGE_C_API int32_t mge_selection_click(mge_selection* selection, mge_app* app, const mge_screen_view* view,
                                      const float point[2], mge_select_mode mode);
MGE_C_API int32_t mge_selection_box(mge_selection* selection, mge_app* app, const mge_screen_view* view,
                                    const float from[2], const float to[2], mge_select_mode mode);
/* All on the screen of the same kind as the one there (a double click). */
MGE_C_API int32_t mge_selection_kind_at(mge_selection* selection, mge_app* app, const mge_screen_view* view,
                                        const float point[2], mge_select_mode mode);
MGE_C_API int32_t mge_selection_set(mge_selection* selection, mge_app* app, const mge_entity* entities,
                                    size_t count, mge_select_mode mode); /* 0 entities, REPLACE: clears it */
/* Writes up to `capacity` of them and returns how many there are. Those that are gone have left. */
MGE_C_API int32_t mge_selection_entities(mge_selection* selection, mge_app* app, mge_entity* out_entities,
                                         size_t capacity);
/* Groups 0 to 9: keep what is chosen, and choose it again (0 if nobody is left: nothing changes). */
MGE_C_API void mge_selection_store(mge_selection* selection, mge_app* app, int32_t group);
MGE_C_API int32_t mge_selection_recall(mge_selection* selection, mge_app* app, int32_t group,
                                       mge_select_mode mode);

/* How a unit moves. */
typedef struct mge_nav_agent {
    float max_speed;   /* Default 3 */
    float max_accel;   /* Default 20 */
    float radius;      /* Default 0.3: they keep twice this between them */
    float separation;  /* Default 4: how hard they push each other away */
    float velocity[2]; /* x, z. Written by the group orders; mge_nav_agent_set ignores it */
} mge_nav_agent;
MGE_C_API void mge_nav_agent_default(mge_nav_agent* agent);
MGE_C_API mge_result mge_nav_agent_set(mge_app* app, mge_entity entity, const mge_nav_agent* agent);
MGE_C_API bool mge_nav_agent_get(mge_app* app, mge_entity entity, mge_nav_agent* out_agent);

typedef enum mge_formation {
    MGE_FORMATION_BOX = 0,
    MGE_FORMATION_LINE = 1,   /* About four times as wide as deep */
    MGE_FORMATION_COLUMN = 2, /* About four times as deep as wide */
    MGE_FORMATION_WEDGE = 3,
    MGE_FORMATION_CIRCLE = 4
} mge_formation;
/* The places of `count` units around 0, 0, the front ones first: x (right), y (forward) for each. */
MGE_C_API mge_result mge_formation_offsets(mge_formation formation, size_t count, float spacing,
                                           float* out_offsets);

typedef struct mge_move_options {
    size_t struct_size;
    mge_formation formation;
    float spacing;      /* Between units; 0 = 2.5 times the largest radius */
    float facing[2];    /* x, z. 0, 0 = the way they are going */
    bool queue;         /* After what they are doing, instead of now */
    bool keep_together; /* All as fast as the slowest one (default true) */
} mge_move_options;
MGE_C_API void mge_move_options_default(mge_move_options* options);

/* Walks groups of units (entities with a transform and an mge_nav_agent) around the obstacles of a grid, each
 * one to its own place in a formation. costs: as for mge_grid_find_path; copied. NULL on invalid input. */
typedef struct mge_group_orders mge_group_orders;
MGE_C_API mge_group_orders* mge_group_orders_create(int32_t width, int32_t height, const float* costs,
                                                    const mge_grid_mapping* mapping);
MGE_C_API void mge_group_orders_destroy(mge_group_orders* orders);
/* Something was built or torn down: units on their way go around it. */
MGE_C_API void mge_group_orders_set_cost(mge_group_orders* orders, int32_t x, int32_t y, float cost);
/* options may be NULL. Those that can't get there go as close as they can. Returns how many obey, or -1 on
 * invalid arguments. */
MGE_C_API int32_t mge_group_orders_move(mge_group_orders* orders, mge_app* app, const mge_entity* units,
                                        size_t count, const float target[3], const mge_move_options* options);
/* They stay where they are. Also for units that the game puts elsewhere. */
MGE_C_API void mge_group_orders_stop(mge_group_orders* orders, mge_app* app, const mge_entity* units,
                                     size_t count);
/* Moves all the units. Call it in on_fixed_update. */
MGE_C_API void mge_group_orders_step(mge_group_orders* orders, mge_app* app, float dt);
/* How many places a unit still has to go to (more than one with `queue`), and the next one (x, z; may be
 * NULL). */
MGE_C_API int32_t mge_unit_moves(mge_app* app, mge_entity entity, float out_place[2]);
/* Stands still for now, because it shoots or so, and goes on later. False if it never got an order. */
MGE_C_API bool mge_unit_set_hold(mge_app* app, mge_entity entity, bool hold);

/* --- Particles (#379) ---
 * Emitters are stepped every frame by the app (after on_update) and drawn in the 3D pass as camera-facing
 * billboards; headless apps step them too. Destroy them before mge_app_run returns or after: at shutdown they
 * are detached and only mge_particles_destroy is still valid. */
typedef struct mge_particle_emitter mge_particle_emitter;
typedef enum mge_particle_preset {
    MGE_PARTICLES_SPARKS = 0,
    MGE_PARTICLES_FIRE = 1,
    MGE_PARTICLES_SMOKE = 2,
    MGE_PARTICLES_EXPLOSION = 3,
    MGE_PARTICLES_RAIN = 4
} mge_particle_preset;
typedef enum mge_particle_shape {
    MGE_PARTICLE_SHAPE_POINT = 0,
    MGE_PARTICLE_SHAPE_SPHERE = 1,
    MGE_PARTICLE_SHAPE_CONE = 2,
    MGE_PARTICLE_SHAPE_BOX = 3
} mge_particle_shape;
typedef struct mge_particle_params {
    size_t struct_size;
    uint32_t capacity;    /* Pool size (default 256) */
    float rate;           /* Particles per second (default 20) */
    int32_t burst_count;  /* Emitted at once… */
    float burst_interval; /* …every this many seconds (0 = once) */
    float duration;       /* Seconds of emission (<= 0 = forever) */
    bool loop;            /* Restart after duration */
    mge_particle_shape shape;
    float direction[3]; /* Cone axis (default up) */
    float cone_angle;   /* Degrees (default 25) */
    float radius;       /* Sphere / cone base radius */
    float box_half_extents[3];
    float life_min, life_max;
    float speed_min, speed_max;
    float size_min, size_max;
    float gravity[3];     /* default 0, -9.81, 0 */
    float drag;           /* Fraction of velocity lost per second */
    float color_start[4]; /* Colour over life: start → end (default white → transparent white) */
    float color_end[4];
    float size_end; /* Size multiplier at the end of life (default 1) */
    bool additive;  /* Additive blending instead of alpha */
    uint64_t seed;
    /* Simulated on the GPU, for tens or hundreds of thousands (without one: on the CPU as before). Only these
       can collide with what the camera sees; what it doesn't see, or what isn't opaque, isn't there. */
    bool gpu;
    bool collide;
    bool collide_dies;       /* A particle ends where it hits, like a drop of rain */
    float collide_bounce;    /* How much of the speed towards the surface comes back (default 0.3) */
    float collide_friction;  /* How much of the speed along it is lost (default 0.2) */
    float collide_thickness; /* World units: a surface that moves takes along particles this far behind it
                                (0.1) */
} mge_particle_params;
/* Fills params with the defaults of a preset (struct_size included), to tweak before mge_particles_create. */
MGE_C_API void mge_particle_params_preset(mge_particle_params* params, mge_particle_preset preset);
MGE_C_API mge_particle_emitter* mge_particles_create(mge_app* app, const mge_particle_params* params);
MGE_C_API mge_particle_emitter* mge_particles_create_preset(mge_app* app, mge_particle_preset preset);
MGE_C_API void mge_particles_destroy(mge_particle_emitter* emitter);
/* Emits from a fixed position, or follows an entity's Transform (MGE_NULL_ENTITY detaches). */
MGE_C_API void mge_particles_set_position(mge_particle_emitter* emitter, const float position[3]);
MGE_C_API void mge_particles_attach(mge_particle_emitter* emitter, mge_entity entity);
MGE_C_API void mge_particles_burst(mge_particle_emitter* emitter, int32_t count);
MGE_C_API void mge_particles_play(mge_particle_emitter* emitter);
MGE_C_API void mge_particles_stop(mge_particle_emitter* emitter); /* Living particles finish */
/* On the GPU: an upper bound (those emitted within the longest life). */
MGE_C_API size_t mge_particles_alive(const mge_particle_emitter* emitter);
/* Emission over and every particle dead. */
MGE_C_API bool mge_particles_finished(const mge_particle_emitter* emitter);
/* --- Tweens, sequences and events (#379) --- */
typedef enum mge_ease {
    MGE_EASE_LINEAR = 0,
    MGE_EASE_IN_QUAD,
    MGE_EASE_OUT_QUAD,
    MGE_EASE_IN_OUT_QUAD,
    MGE_EASE_IN_CUBIC,
    MGE_EASE_OUT_CUBIC,
    MGE_EASE_IN_OUT_CUBIC,
    MGE_EASE_IN_SINE,
    MGE_EASE_OUT_SINE,
    MGE_EASE_IN_OUT_SINE,
    MGE_EASE_IN_EXPO,
    MGE_EASE_OUT_EXPO,
    MGE_EASE_IN_OUT_EXPO,
    MGE_EASE_IN_BACK,
    MGE_EASE_OUT_BACK,
    MGE_EASE_IN_OUT_BACK,
    MGE_EASE_IN_ELASTIC,
    MGE_EASE_OUT_ELASTIC,
    MGE_EASE_IN_BOUNCE,
    MGE_EASE_OUT_BOUNCE,
    MGE_EASE_IN_OUT_BOUNCE
} mge_ease;
/* The curve at t (clamped to [0, 1]). */
MGE_C_API float mge_ease_apply(mge_ease ease, float t);
typedef uint32_t mge_tween_id;
#define MGE_INVALID_TWEEN 0u
typedef struct mge_tween_desc {
    size_t struct_size;
    float from, to;
    float duration; /* Seconds of one play */
    float delay;
    mge_ease ease;
    int32_t plays; /* 1 = once (default; 0 is read as 1), -1 = forever */
    bool yoyo;     /* Every other play runs backwards */
    bool unscaled; /* Keeps running with mge_time_set_scale(0) (menus) */
    void (*on_update)(float value, void* user_data);
    void (*on_complete)(void* user_data);
    void* user_data;
} mge_tween_desc;
/* Starts a tween driven by the app clock (on_update gets the eased value every frame; on_complete runs once,
   after the final on_update with the end value). */
MGE_C_API mge_tween_id mge_tween_play(mge_app* app, const mge_tween_desc* desc);
MGE_C_API bool mge_tween_cancel(mge_app* app, mge_tween_id tween);
MGE_C_API bool mge_tween_is_active(mge_app* app, mge_tween_id tween);
MGE_C_API size_t mge_tween_count(mge_app* app);
/* Sequences: steps run one after another on the app clock (scaled) once played. */
typedef struct mge_sequence mge_sequence;
MGE_C_API mge_sequence* mge_sequence_create(mge_app* app);
MGE_C_API void mge_sequence_destroy(mge_sequence* sequence);
MGE_C_API void mge_sequence_wait(mge_sequence* sequence, float seconds);
MGE_C_API void mge_sequence_call(mge_sequence* sequence, void (*fn)(void* user_data), void* user_data);
/* fn(t) every frame for `seconds`, t from 0 to 1 (exactly 1 on the last call). */
MGE_C_API void mge_sequence_during(mge_sequence* sequence, float seconds,
                                   void (*fn)(float t, void* user_data), void* user_data);
MGE_C_API void mge_sequence_wait_until(mge_sequence* sequence, bool (*condition)(void* user_data),
                                       void* user_data);
MGE_C_API void mge_sequence_set_loop(mge_sequence* sequence, bool loop);
/* Starts (or restarts) it from the first step. */
MGE_C_API void mge_sequence_play(mge_sequence* sequence);
MGE_C_API void mge_sequence_stop(mge_sequence* sequence);
MGE_C_API bool mge_sequence_finished(const mge_sequence* sequence);
/* Event bus: integer event types with a payload copied at emit. Queued events are delivered after on_update;
 * publish delivers at once. Handlers may emit, subscribe and unsubscribe. */
typedef uint64_t mge_subscription;
typedef void (*mge_event_fn)(uint32_t type, const void* payload, size_t size, void* user_data);
MGE_C_API mge_subscription mge_event_subscribe(mge_app* app, uint32_t type, mge_event_fn fn, void* user_data);
MGE_C_API bool mge_event_unsubscribe(mge_app* app, mge_subscription subscription);
MGE_C_API void mge_event_emit(mge_app* app, uint32_t type, const void* payload, size_t size);
MGE_C_API void mge_event_publish(mge_app* app, uint32_t type, const void* payload, size_t size);
/* --- Attributes and modifiers (#513) ---
 * Health, strength, speed... as numbers with a name, and what changes them for a while or until it is taken
 * off. value = (base + every ADD) * (1 + every PERCENT) * each MULTIPLY; an OVERRIDE replaces all of that;
 * then the limits. The app takes time off the modifiers in each fixed step, before on_fixed_update. */
typedef enum mge_modifier_op {
    MGE_MODIFIER_ADD = 0,
    MGE_MODIFIER_PERCENT = 1, /* 0.2 = +20 %. Two of them make +40 % */
    MGE_MODIFIER_MULTIPLY = 2,
    MGE_MODIFIER_OVERRIDE = 3 /* The one with the highest priority wins, and of those the last one added */
} mge_modifier_op;

typedef struct mge_attribute {
    size_t struct_size;
    const char* name;
    float base;
    float min, max;       /* -INFINITY and INFINITY by default */
    const char* max_from; /* The value of this other attribute is also a maximum. NULL = none */
} mge_attribute;

typedef uint32_t mge_modifier_id;
#define MGE_INVALID_MODIFIER 0u

typedef struct mge_modifier {
    size_t struct_size;
    const char* attribute; /* It may be one that is defined later, or never */
    mge_modifier_op op;
    float value;
    float duration;     /* Seconds. 0 = until it is removed */
    const char* source; /* What it comes from, to remove all of its modifiers at once. May be NULL */
    int32_t priority;   /* Between overrides */
    float remaining;    /* Seconds. Only read: mge_attributes_get_modifier */
    mge_modifier_id id; /* Only read, too */
} mge_modifier;

MGE_C_API void mge_attribute_default(mge_attribute* attribute);
MGE_C_API void mge_modifier_default(mge_modifier* modifier);
/* Adds an attribute to the entity, or replaces the one of that name. */
MGE_C_API mge_result mge_attributes_define(mge_app* app, mge_entity entity, const mge_attribute* attribute);
/* One of them, or all of them and their modifiers with name NULL. */
MGE_C_API mge_result mge_attributes_remove(mge_app* app, mge_entity entity, const char* name);
MGE_C_API int32_t mge_attributes_count(mge_app* app, mge_entity entity);
/* By place, in the order in which they were defined. Set out_attribute->struct_size first. Its strings are
 * good until the attributes of any entity change. */
MGE_C_API mge_result mge_attributes_get(mge_app* app, mge_entity entity, int32_t index,
                                        mge_attribute* out_attribute);
/* With the modifiers; `missing` if the entity has no such attribute. */
MGE_C_API float mge_attributes_value(mge_app* app, mge_entity entity, const char* name, float missing);
/* Without them. */
MGE_C_API float mge_attributes_base(mge_app* app, mge_entity entity, const char* name, float missing);
/* Both keep the base within the limits. `change` is for damage, healing, experience...; out_changed (may be
 * NULL) = how much of `by` there was room for. */
MGE_C_API mge_result mge_attributes_set_base(mge_app* app, mge_entity entity, const char* name, float base);
MGE_C_API mge_result mge_attributes_change(mge_app* app, mge_entity entity, const char* name, float by,
                                           float* out_changed);
/* MGE_INVALID_MODIFIER if it can't be: mge_last_error. */
MGE_C_API mge_modifier_id mge_attributes_add_modifier(mge_app* app, mge_entity entity,
                                                      const mge_modifier* modifier);
MGE_C_API mge_result mge_attributes_remove_modifier(mge_app* app, mge_entity entity, mge_modifier_id id);
/* Returns how many came from that source. */
MGE_C_API int32_t mge_attributes_remove_modifiers(mge_app* app, mge_entity entity, const char* source);
/* Its value, and how long it still lasts (0 = until it is removed). */
MGE_C_API mge_result mge_attributes_update_modifier(mge_app* app, mge_entity entity, mge_modifier_id id,
                                                    float value, float remaining);
MGE_C_API int32_t mge_attributes_modifier_count(mge_app* app, mge_entity entity);
/* As mge_attributes_get, in the order in which they were added. */
MGE_C_API mge_result mge_attributes_get_modifier(mge_app* app, mge_entity entity, int32_t index,
                                                 mge_modifier* out_modifier);
/* fn is called after on_update for each value that changed, once however often it did. Stop it with
 * mge_event_unsubscribe. */
typedef void (*mge_attribute_fn)(mge_entity entity, const char* attribute, float before, float after,
                                 void* user_data);
MGE_C_API mge_subscription mge_attributes_on_change(mge_app* app, mge_attribute_fn fn, void* user_data);

/* --- Abilities and effects (#514) ---
 * What they do is data: JSON with "format": "mge-abilities" (docs/schemas/abilities.schema.json, checked by
 * `mge validate`). Costs and changes go to the entity's attributes. The app makes time go by for cooldowns,
 * casts and effects in each fixed step, before on_fixed_update. */
typedef enum mge_ability_check {
    MGE_ABILITY_OK = 0,
    MGE_ABILITY_UNKNOWN = 1,   /* There is no such ability in the data */
    MGE_ABILITY_NOT_KNOWN = 2, /* The entity doesn't have it: mge_ability_grant */
    MGE_ABILITY_CASTING = 3,   /* Something else, or the same */
    MGE_ABILITY_COOLDOWN = 4,  /* No charge left */
    MGE_ABILITY_TAGS = 5,      /* One that it needs isn't there, or one that blocks it is */
    MGE_ABILITY_COST = 6,      /* Not enough of an attribute */
    MGE_ABILITY_NO_TARGET = 7  /* It has effects for a target, and there is none */
} mge_ability_check;

typedef struct mge_ability_status {
    size_t struct_size;
    mge_ability_check check; /* As if there was a target */
    int32_t charges, max_charges;
    float recharge; /* Seconds until the next charge is back, 0 if none is missing */
    float cooldown; /* How long that takes in all */
} mge_ability_status;

typedef struct mge_active_effect {
    size_t struct_size;
    uint32_t id;
    const char* effect; /* Good until the effects of any entity change */
    mge_entity source;  /* Who caused it, or MGE_NULL_ENTITY */
    int32_t stacks;
    float duration; /* Seconds. 0 = until it is removed */
    float remaining;
} mge_active_effect;

typedef enum mge_ability_event_kind {
    MGE_ABILITY_CAST_STARTED = 0,   /* With a cast time */
    MGE_ABILITY_USED = 1,           /* Paid for, and its effects are on */
    MGE_ABILITY_CAST_CANCELLED = 2, /* reason: MGE_ABILITY_OK = by mge_ability_cancel */
    MGE_EFFECT_STARTED = 3,         /* Also instant ones */
    MGE_EFFECT_AGAIN = 4,           /* It came again to somebody who had it */
    MGE_EFFECT_ENDED = 5
} mge_ability_event_kind;

typedef struct mge_ability_event {
    mge_ability_event_kind kind;
    mge_entity entity; /* Who uses the ability, or has the effect */
    mge_entity other;  /* The target of the ability, or who caused the effect. May be MGE_NULL_ENTITY */
    const char* name;  /* Good during the call */
    int32_t stacks;    /* Of the effect */
    mge_ability_check reason;
} mge_ability_event;

/* The file takes the place of the one before; the path is as for the other assets. Loading it again while the
 * game runs changes the effects that are on, too. With mistakes in it nothing changes: mge_last_error. */
MGE_C_API mge_result mge_abilities_load(mge_app* app, const char* path);
/* The same from a string, on top of the file: abilities and effects of the same name replace those. */
MGE_C_API mge_result mge_abilities_add(mge_app* app, const char* json);
/* What an entity can use. */
MGE_C_API mge_result mge_ability_grant(mge_app* app, mge_entity entity, const char* ability);
MGE_C_API mge_result mge_ability_revoke(mge_app* app, mge_entity entity, const char* ability);
MGE_C_API int32_t mge_ability_count(mge_app* app, mge_entity entity);
/* In the order in which they were granted; NULL if there is no such index. Good until that changes. */
MGE_C_API const char* mge_ability_name(mge_app* app, mge_entity entity, int32_t index);
/* Uses it, or starts casting it. target may be MGE_NULL_ENTITY. */
MGE_C_API mge_ability_check mge_ability_cast(mge_app* app, mge_entity entity, const char* ability,
                                             mge_entity target);
/* Whether it could be used now. */
MGE_C_API mge_ability_check mge_ability_can_cast(mge_app* app, mge_entity entity, const char* ability,
                                                 mge_entity target);
/* Stops what it is casting, which costs nothing then. False if it was nothing. */
MGE_C_API bool mge_ability_cancel(mge_app* app, mge_entity entity);
/* What it is casting, or NULL. The pointers may be NULL: seconds in all, seconds left. */
MGE_C_API const char* mge_ability_casting(mge_app* app, mge_entity entity, float* out_time, float* out_left);
/* For the buttons of a HUD. Set out_status->struct_size first. */
MGE_C_API mge_result mge_ability_get_status(mge_app* app, mge_entity entity, const char* ability,
                                            mge_ability_status* out_status);
/* An effect without an ability: a trap, a projectile. False if a tag is missing or blocks it, or it is there
 * and doesn't stack. source (may be MGE_NULL_ENTITY) = who caused it. */
MGE_C_API bool mge_effect_apply(mge_app* app, mge_entity target, const char* effect, mge_entity source);
/* They return how many ended: those of that name, or that give that tag or a kind of it. */
MGE_C_API int32_t mge_effect_remove(mge_app* app, mge_entity entity, const char* effect);
MGE_C_API int32_t mge_effect_remove_tagged(mge_app* app, mge_entity entity, const char* tag);
MGE_C_API bool mge_effect_remove_id(mge_app* app, mge_entity entity, uint32_t id);
MGE_C_API int32_t mge_effect_count(mge_app* app, mge_entity entity);
/* The oldest one first. Set out_effect->struct_size first. */
MGE_C_API mge_result mge_effect_get(mge_app* app, mge_entity entity, int32_t index,
                                    mge_active_effect* out_effect);
/* Tags are words with dots, "immune.fire". These are the entity's own ones, besides those of its effects. */
MGE_C_API mge_result mge_tag_add(mge_app* app, mge_entity entity, const char* tag);
MGE_C_API bool mge_tag_remove(mge_app* app, mge_entity entity, const char* tag);
/* That one or a kind of it, its own or of an effect: "status" with "status.burning". */
MGE_C_API bool mge_tag_has(mge_app* app, mge_entity entity, const char* tag);
/* fn is called after on_update for each event. Stop it with mge_event_unsubscribe. */
typedef void (*mge_ability_fn)(const mge_ability_event* event, void* user_data);
MGE_C_API mge_subscription mge_abilities_on_event(mge_app* app, mge_ability_fn fn, void* user_data);

/* --- Items and inventories (#515) ---
 * What items are is data: JSON with "format": "mge-items" (docs/schemas/items.schema.json, checked by
 * `mge validate`). An inventory is a list of slots; those of equipment put the modifiers of their item on the
 * entity's attributes. Heroes, chests and shops are entities with one. */
#define MGE_ALL_ITEMS INT32_MAX /* As a count: as many as there are */

typedef struct mge_item_info {
    size_t struct_size;
    const char* title; /* For the player. The strings are good until the next call */
    const char* description;
    int32_t max_stack;
    float weight;
    const char* data; /* The "data" that the game wrote in the file, as JSON; "null" if it has none */
} mge_item_info;

typedef struct mge_inventory_slot {
    size_t struct_size;
    const char* item; /* "" = empty. The strings are good until the inventory changes */
    int32_t count;
    mge_entity instance; /* Of one that isn't like the others, or MGE_NULL_ENTITY */
    const char* name;    /* Of an equipment slot */
    const char* accepts; /* The tag that its item must have, "" = anything */
    bool equips;
} mge_inventory_slot;

typedef enum mge_item_event_kind {
    MGE_ITEM_ADDED = 0, /* Also from another inventory */
    MGE_ITEM_REMOVED = 1,
    MGE_ITEM_EQUIPPED = 2,
    MGE_ITEM_UNEQUIPPED = 3,
    MGE_ITEM_USED = 4
} mge_item_event_kind;

typedef struct mge_item_event {
    mge_item_event_kind kind;
    mge_entity entity;
    const char* item; /* Good during the call */
    int32_t count;
    int32_t slot; /* Where it is, or was. The first one of several */
    mge_entity instance;
} mge_item_event;

/* As mge_abilities_load and mge_abilities_add: the file takes the place of the one before, and what is added
 * stays on top of it. */
MGE_C_API mge_result mge_items_load(mge_app* app, const char* path);
MGE_C_API mge_result mge_items_add(mge_app* app, const char* json);
/* Set out_info->struct_size first. */
MGE_C_API mge_result mge_item_get_info(mge_app* app, const char* item, mge_item_info* out_info);
/* Gives the entity an inventory if it has none, and slots. accepts (may be NULL) = a tag that the items must
 * have. They return the place of the (first) new one, or -1. */
MGE_C_API int32_t mge_inventory_add_slots(mge_app* app, mge_entity entity, int32_t count,
                                          const char* accepts);
MGE_C_API int32_t mge_inventory_add_equipment(mge_app* app, mge_entity entity, const char* name,
                                              const char* accepts);
MGE_C_API int32_t mge_inventory_slot_count(mge_app* app, mge_entity entity);
/* Set out_slot->struct_size first. */
MGE_C_API mge_result mge_inventory_get_slot(mge_app* app, mge_entity entity, int32_t slot,
                                            mge_inventory_slot* out_slot);
MGE_C_API int32_t mge_inventory_find(mge_app* app, mge_entity entity,
                                     const char* name); /* Equipment, or -1 */
/* How many there are, and there is room for. Not in equipment slots. */
MGE_C_API int32_t mge_inventory_count(mge_app* app, mge_entity entity, const char* item);
MGE_C_API int32_t mge_inventory_room(mge_app* app, mge_entity entity, const char* item);
/* These return how many it was: as many as fit, or as there were. */
MGE_C_API int32_t mge_inventory_give(mge_app* app, mge_entity entity, const char* item, int32_t count);
MGE_C_API int32_t mge_inventory_take(mge_app* app, mge_entity entity, const char* item, int32_t count);
MGE_C_API int32_t mge_inventory_discard(mge_app* app, mge_entity entity, int32_t slot, int32_t count);
/* One that isn't like the others of its name: `instance` is an entity of the game's with its durability, its
 * enchantments… It doesn't stack. */
MGE_C_API bool mge_inventory_give_instance(mge_app* app, mge_entity entity, const char* item,
                                           mge_entity instance);
/* What a drag & drop does: into an empty slot, onto a stack of the same, or it changes places with something
 * else. `to` may be the same entity. Returns how many moved. */
MGE_C_API int32_t mge_inventory_move(mge_app* app, mge_entity from, int32_t from_slot, mge_entity to,
                                     int32_t to_slot, int32_t count);
/* These return the slot it went to, or -1: a part of a stack to an empty slot; to the first equipment slot
 * that accepts it; and back from there. */
MGE_C_API int32_t mge_inventory_split(mge_app* app, mge_entity entity, int32_t slot, int32_t count);
MGE_C_API int32_t mge_inventory_equip(mge_app* app, mge_entity entity, int32_t slot);
MGE_C_API int32_t mge_inventory_unequip(mge_app* app, mge_entity entity, int32_t slot);
/* Puts the effects of the item on target (MGE_NULL_ENTITY = on whoever uses it). False, and it isn't used up,
 * if none could be put. */
MGE_C_API bool mge_inventory_use(mge_app* app, mge_entity entity, int32_t slot, mge_entity target);
MGE_C_API void mge_inventory_sort(mge_app* app, mge_entity entity); /* Joins stacks, too */
MGE_C_API float mge_inventory_weight(mge_app* app, mge_entity entity);
/* fn is called after on_update for each event. Stop it with mge_event_unsubscribe. */
typedef void (*mge_item_fn)(const mge_item_event* event, void* user_data);
MGE_C_API mge_subscription mge_items_on_event(mge_app* app, mge_item_fn fn, void* user_data);

/* --- Quests (#516) ---
 * What quests there are is data: JSON with "format": "mge-quests" (docs/schemas/quests.schema.json, checked
 * by `mge validate`). The game says what happens (mge_quests_report), how things are (mge_quests_set_*), or
 * that an objective is done; the log finds out what that means and tells it in events. Time limits pass while
 * the app runs. */
typedef enum mge_quest_state {
    MGE_QUEST_INACTIVE = 0, /* Not started, or there is no such quest */
    MGE_QUEST_ACTIVE = 1,
    MGE_QUEST_DONE = 2,
    MGE_QUEST_FAILED = 3,
    MGE_QUEST_SKIPPED = 4 /* Objectives only: another way was taken, or the quest ended without it */
} mge_quest_state;

/* The strings are good until the next call that changes quests, or gets information. data = what the game
 * wrote in the file, as JSON; "null" if there is none. */
typedef struct mge_quest_info {
    size_t struct_size;
    const char* title; /* For the player */
    const char* description;
    const char* data;
    mge_quest_state state;
    int32_t objective_count;
} mge_quest_info;

typedef struct mge_quest_objective {
    size_t struct_size;
    const char* name;
    const char* title; /* For the player */
    const char* description;
    const char* data;
    mge_quest_state state;
    int32_t count; /* Of times; 0 of 0 if it doesn't count */
    int32_t times;
    float left; /* Seconds until it fails, with a time limit */
    bool optional;
} mge_quest_objective;

typedef enum mge_quest_event_kind {
    MGE_QUEST_EVENT_STARTED = 0,
    MGE_QUEST_EVENT_PROGRESS = 1, /* It counted. Objectives only */
    MGE_QUEST_EVENT_DONE = 2,
    MGE_QUEST_EVENT_FAILED = 3,
    MGE_QUEST_EVENT_SKIPPED = 4 /* Objectives only */
} mge_quest_event_kind;

typedef struct mge_quest_event {
    mge_quest_event_kind kind;
    const char* quest;     /* Good during the call */
    const char* objective; /* "" = the quest itself */
    int32_t count;         /* Of times, with a count */
    int32_t times;
} mge_quest_event;

/* As mge_items_load and mge_items_add. Quests that are active go on with the new data. */
MGE_C_API mge_result mge_quests_load(mge_app* app, const char* path);
MGE_C_API mge_result mge_quests_add(mge_app* app, const char* json);
MGE_C_API bool mge_quest_can_start(mge_app* app, const char* quest);
MGE_C_API bool mge_quest_start(mge_app* app, const char* quest); /* False if it can't */
/* An active one, or false. objective NULL = the whole quest, whatever is left of it. */
MGE_C_API bool mge_quest_complete(mge_app* app, const char* quest, const char* objective);
MGE_C_API bool mge_quest_fail(mge_app* app, const char* quest, const char* objective);
MGE_C_API bool mge_quest_reset(mge_app* app, const char* quest); /* As if it had never started */
/* Something happened, so many times: ("killed", "wolf", 1). subject may be NULL. Returns how many objectives
 * counted it. */
MGE_C_API int32_t mge_quests_report(mge_app* app, const char* event, const char* subject, int32_t times);
/* What the "when" and "failWhen" of the data look at. Those that nobody has set are 0, false and "". */
MGE_C_API void mge_quests_set_number(mge_app* app, const char* variable, double value);
MGE_C_API void mge_quests_set_bool(mge_app* app, const char* variable, bool value);
MGE_C_API void mge_quests_set_string(mge_app* app, const char* variable, const char* value);
MGE_C_API double mge_quests_get_number(mge_app* app, const char* variable);
MGE_C_API bool mge_quests_get_bool(mge_app* app, const char* variable);
MGE_C_API const char* mge_quests_get_string(mge_app* app, const char* variable);
/* objective NULL = the quest. */
MGE_C_API mge_quest_state mge_quest_get_state(mge_app* app, const char* quest, const char* objective);
/* For a list on screen: those that have started, in that order, and their objectives, as in the file. Set
 * struct_size first. */
MGE_C_API int32_t mge_quests_count(mge_app* app);
MGE_C_API const char* mge_quests_name(mge_app* app, int32_t index); /* NULL if there is none */
MGE_C_API mge_result mge_quest_get_info(mge_app* app, const char* quest, mge_quest_info* out_info);
MGE_C_API mge_result mge_quest_get_objective(mge_app* app, const char* quest, int32_t index,
                                             mge_quest_objective* out_objective);
/* How far the player is, and the variables, as JSON. NULL without an app that runs. mge_quests_restore
 * returns false, and changes nothing, if it isn't one of those. */
MGE_C_API const char* mge_quests_save(mge_app* app);
MGE_C_API bool mge_quests_restore(mge_app* app, const char* json);
/* fn is called after on_update for each event. Stop it with mge_event_unsubscribe. */
typedef void (*mge_quest_fn)(const mge_quest_event* event, void* user_data);
MGE_C_API mge_subscription mge_quests_on_event(mge_app* app, mge_quest_fn fn, void* user_data);
typedef struct mge_dialogue mge_dialogue; /* See dialogues below */
/* Before a dialogue goes on: the quests get its variables, and it gets "active", "done"… in $quest_wolves and
 * $quest_wolves_hunt, for its <<if>>s. */
MGE_C_API void mge_quests_share_with_dialogue(mge_app* app, mge_dialogue* dialogue);
/* <<quest start wolves>>, <<quest complete wolves [reward]>>, <<quest fail wolves [hunt]>>, <<quest reset
 * wolves>>,
 * <<quest report talked shepherd [3]>>. Call it at MGE_DIALOGUE_COMMAND: false if it's another command. It
 * shares before and after that. */
MGE_C_API bool mge_quests_run_command(mge_app* app, mge_dialogue* dialogue);

/* --- Camera rigs (#379) --- */
typedef struct mge_third_person_camera mge_third_person_camera;
typedef struct mge_camera2d mge_camera2d;
typedef struct mge_third_person_config {
    size_t struct_size;
    float pivot_offset[3]; /* From the target (default 0, 1.5, 0) */
    float distance;        /* default 5 */
    float min_distance, max_distance;
    float min_pitch, max_pitch; /* Degrees */
    float sensitivity;          /* Degrees per look unit (default 0.15) */
    float follow_smoothing;     /* 1/s; <= 0 snaps */
    float rotation_smoothing;
    bool invert_y;
} mge_third_person_config;
MGE_C_API void mge_third_person_config_default(mge_third_person_config* config);
/* config NULL = defaults. yaw -90 looks towards -Z. */
MGE_C_API mge_third_person_camera* mge_third_person_camera_create(const mge_third_person_config* config,
                                                                  float yaw_degrees, float pitch_degrees);
MGE_C_API void mge_third_person_camera_destroy(mge_third_person_camera* camera);
/* Follows target with look deltas (e.g. mouse pixels) and zoom (+ in). dt <= 0 freezes it. */
MGE_C_API void mge_third_person_camera_update(mge_third_person_camera* camera, float dt,
                                              const float target[3], float look_x, float look_y, float zoom);
MGE_C_API void mge_third_person_camera_snap(mge_third_person_camera* camera, const float target[3]);
MGE_C_API void mge_third_person_camera_position(const mge_third_person_camera* camera, float out_position[3]);
/* Horizontal forward / right on XZ (for moving the character relative to the view). */
MGE_C_API void mge_third_person_camera_flat_forward(const mge_third_person_camera* camera, float out[3]);
MGE_C_API void mge_third_person_camera_right(const mge_third_person_camera* camera, float out[3]);
MGE_C_API void mge_third_person_camera_view(const mge_third_person_camera* camera, float out_view[16]);
/* Drives the app camera: sets the view matrix (keeps the projection; if none was set, a 60° perspective
 * matching the window). Optionally also writes an entity's Transform (MGE_NULL_ENTITY = none). */
MGE_C_API void mge_third_person_camera_apply(const mge_third_person_camera* camera, mge_app* app,
                                             mge_entity entity);
/* Camera that follows a vehicle from behind (#511): it turns after it with some delay, and sees farther the
 * faster it goes. */
typedef struct mge_chase_camera mge_chase_camera;
typedef struct mge_chase_config {
    size_t struct_size;
    float distance;         /* Behind the target (default 6) */
    float height;           /* Over it (2.2) */
    float look_height;      /* Of the point it looks at, over the target */
    float look_ahead;       /* And how far in front of it */
    float turn_smoothing;   /* 1/s; <= 0 snaps */
    float height_smoothing; /* 1/s: less = bumps are seen less */
    float follow_velocity;  /* 0 = looks where the target points, 1 = where it goes */
    float slope;            /* How much it goes along with hills, 0..1 */
    float fov, fast_fov;    /* Degrees, standing still and at fast_speed (60, 72) */
    float fast_distance;    /* Farther at fast_speed */
    float fast_speed;       /* m/s */
    float speed_smoothing;
} mge_chase_config;
MGE_C_API void mge_chase_config_default(mge_chase_config* config);
/* config NULL = defaults. */
MGE_C_API mge_chase_camera* mge_chase_camera_create(const mge_chase_config* config);
MGE_C_API void mge_chase_camera_destroy(mge_chase_camera* camera);
/* Follows a target that points to its local -z, with a rotation x, y, z, w. dt <= 0 freezes it. */
MGE_C_API void mge_chase_camera_update(mge_chase_camera* camera, float dt, const float position[3],
                                       const float rotation[4], const float velocity[3]);
/* Behind the target at once. */
MGE_C_API void mge_chase_camera_snap(mge_chase_camera* camera, const float position[3],
                                     const float rotation[4]);
/* Looks at the target from the front, to see what comes behind. */
MGE_C_API void mge_chase_camera_set_look_back(mge_chase_camera* camera, bool look_back);
MGE_C_API void mge_chase_camera_position(const mge_chase_camera* camera, float out_position[3]);
MGE_C_API void mge_chase_camera_view(const mge_chase_camera* camera, float out_view[16]);
MGE_C_API float mge_chase_camera_fov(const mge_chase_camera* camera); /* Degrees, vertical */
/* Drives the app camera: sets the view matrix, and a perspective with its field of view that matches the
 * window. Optionally also writes an entity's Transform (MGE_NULL_ENTITY = none). */
MGE_C_API void mge_chase_camera_apply(const mge_chase_camera* camera, mge_app* app, mge_entity entity);
/* A smooth way through points, for cameras, trains or patrols (#547): measured in metres, so whatever goes
 * along it has the speed that it wants. points: x, y, z of each one. closed: back to the first one. */
typedef struct mge_spline mge_spline;
MGE_C_API mge_spline* mge_spline_create(const float* points, int32_t count, bool closed);
MGE_C_API void mge_spline_destroy(mge_spline* spline);
MGE_C_API float mge_spline_length(const mge_spline* spline);
/* `distance` from the start: beyond the ends, the ends; if it's closed, round and round. */
MGE_C_API void mge_spline_at(const mge_spline* spline, float distance, float out_position[3]);
/* Where it goes there, of length 1. */
MGE_C_API void mge_spline_direction(const mge_spline* spline, float distance, float out_direction[3]);
/* The distance of its place closest to a point. */
MGE_C_API float mge_spline_nearest(const mge_spline* spline, const float point[3]);
/* A camera in the hands of somebody. A function of the time: a replay gives the same picture. */
typedef struct mge_camera_noise {
    float degrees; /* As far as it turns, more or less */
    float metres;  /* As far as it moves */
    float hertz;   /* How often it goes from one side to the other */
    uint32_t seed; /* Each one moves in its own way */
} mge_camera_noise;
/* strength 1: a calm person. 3: somebody who runs. */
MGE_C_API void mge_camera_noise_handheld(float strength, uint32_t seed, mge_camera_noise* out_noise);
/* Moves a camera, given by its position and its rotation x, y, z, w, before it is drawn: don't keep the
 * result for the next frame. */
MGE_C_API mge_result mge_camera_noise_apply(const mge_camera_noise* noise, float seconds, float position[3],
                                            float rotation[4]);
/* After a blow. strength 1: an explosion near by. seconds: since it; it's over after duration (0.6 or so). */
MGE_C_API mge_result mge_camera_shake_apply(float strength, float seconds, float duration, uint32_t seed,
                                            float position[3], float rotation[4]);
/* 2D camera in world units: position at the view centre, zoom = screen pixels per unit, y down. */
MGE_C_API mge_camera2d* mge_camera2d_create(float viewport_width, float viewport_height);
MGE_C_API void mge_camera2d_destroy(mge_camera2d* camera);
MGE_C_API void mge_camera2d_set_viewport(mge_camera2d* camera, float width, float height);
MGE_C_API void mge_camera2d_set_position(mge_camera2d* camera, float x, float y);
MGE_C_API void mge_camera2d_get_position(const mge_camera2d* camera, float* x, float* y);
MGE_C_API void mge_camera2d_set_zoom(mge_camera2d* camera, float zoom);
/* follow(): moves only when the target leaves the deadzone, then catches up (half-life seconds, 0 = snap). */
MGE_C_API void mge_camera2d_set_follow(mge_camera2d* camera, float deadzone_half_width,
                                       float deadzone_half_height, float half_life);
MGE_C_API void mge_camera2d_set_bounds(mge_camera2d* camera, bool enabled, float min_x, float min_y,
                                       float max_x, float max_y);
MGE_C_API void mge_camera2d_follow(mge_camera2d* camera, float target_x, float target_y, float dt);
MGE_C_API void mge_camera2d_shake(mge_camera2d* camera, float intensity, float duration, uint32_t seed);
MGE_C_API void mge_camera2d_update(mge_camera2d* camera, float dt); /* Advances the shake */
MGE_C_API void mge_camera2d_world_to_screen(const mge_camera2d* camera, float x, float y, float* out_x,
                                            float* out_y);
MGE_C_API void mge_camera2d_screen_to_world(const mge_camera2d* camera, float x, float y, float* out_x,
                                            float* out_y);
/* --- 2D lights (#529) ---
 * For games drawn with mge_ui_*: point and spot lights, shadows and normal maps. Each frame: clear, add what
 * is there, mge_ui_set_lighting2d, then draw. In world units with y down, as in mge_camera2d: usually pixels.
 */
typedef struct mge_sprite {
    size_t struct_size;
    float position[2]; /* Of the pivot, in logical pixels */
    float size[2];     /* Below 0: mirrored */
    float pivot[2];    /* In the sprite, 0..1: its middle (default) */
    float rotation;    /* Radians, clockwise */
    float uv_min[2];   /* The part of the texture; v goes up: 0, 0 is its bottom left */
    float uv_max[2];
    float tint[4];
    bool flip_x, flip_y;
    bool nearest;            /* Pixel art */
    mge_texture* normal_map; /* For lights: x to the right of the texture, y to its top. NULL: flat */
} mge_sprite;

MGE_C_API void mge_sprite_default(mge_sprite* sprite); /* The whole texture, 32 x 32 */
/* In on_render, like mge_ui_image */
MGE_C_API mge_result mge_ui_sprite(mge_app* app, mge_texture* texture, const mge_sprite* sprite);
/* The normal map of a picture (RGBA) whose bright parts stand out, strength pixels from black to white */
MGE_C_API mge_texture* mge_texture_create_normal_map(mge_app* app, int width, int height,
                                                     const uint8_t* pixels, float strength);

typedef struct mge_light2d {
    size_t struct_size;
    float color[3];
    float intensity;
    float range;       /* There it ends (default 200) */
    float height;      /* Over the picture (60). Lower: normal maps are seen more. 0: they don't count */
    float inner_angle; /* Spots: degrees from the direction with all the light, and where it ends */
    float outer_angle; /* 180: a point light (default) */
    float softness;    /* Of the edges of its shadows (4) */
    bool casts_shadow; /* Default true */
} mge_light2d;

typedef struct mge_lighting2d mge_lighting2d;

MGE_C_API void mge_light2d_default(mge_light2d* light);
MGE_C_API mge_lighting2d* mge_lighting2d_create(void);
MGE_C_API void mge_lighting2d_destroy(mge_lighting2d* lighting);
/* ambient: everywhere, also in shadows (default 0.15). depth: how deep light gets into what stops it (16) */
MGE_C_API mge_result mge_lighting2d_set_ambient(mge_lighting2d* lighting, const float ambient[3]);
MGE_C_API mge_result mge_lighting2d_set_depth(mge_lighting2d* lighting, float depth);
/* Without lights and shapes, as at first */
MGE_C_API void mge_lighting2d_clear(mge_lighting2d* lighting);
/* direction: of spots, in radians; 0 is to the right, and more is clockwise */
MGE_C_API mge_result mge_lighting2d_add_light(mge_lighting2d* lighting, const mge_light2d* light, float x,
                                              float y, float direction);
/* A shape that light doesn't go through: count corners x, y around it, or along a line if it isn't closed */
MGE_C_API mge_result mge_lighting2d_add_occluder(mge_lighting2d* lighting, const float* points, int32_t count,
                                                 bool closed);
/* width x height tiles, by rows from the top; those that are not 0 stop light. The first one starts at origin
 * (NULL: 0, 0). */
MGE_C_API mge_result mge_lighting2d_add_tiles(mge_lighting2d* lighting, const uint8_t* solid, int32_t width,
                                              int32_t height, const float tile_size[2],
                                              const float origin[2]);
/* For mge_lighting2d_light_at without drawing. mge_ui_set_lighting2d does it too, for what is on screen. */
MGE_C_API mge_result mge_lighting2d_build(mge_lighting2d* lighting, const float min[2], const float max[2]);
/* The light there, as built, for a surface that faces the camera: is the player in the dark? */
MGE_C_API mge_result mge_lighting2d_light_at(const mge_lighting2d* lighting, float x, float y, float out[3]);
/* In on_render, for what mge_ui_* draws in this frame. camera: the one it is drawn through; NULL: the world
 * is the logical pixels of the window. What lighting holds is copied. */
MGE_C_API mge_result mge_ui_set_lighting2d(mge_app* app, mge_lighting2d* lighting,
                                           const mge_camera2d* camera);
/* false: what is drawn from here on isn't lit, like a HUD. Each frame begins with true. */
MGE_C_API void mge_ui_set_lit(mge_app* app, bool lit);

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
