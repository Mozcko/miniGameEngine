# C API (`mge_c`) Reference & Guide

The `mge_c` module exposes a pure C99-compatible Application Binary Interface (ABI) for `miniGameEngine`. It serves as the foundation for creating games in plain C and acts as the low-level interoperability layer for other foreign language bindings (e.g. Zig, Rust, C#, Go).

---

## 1. Design & Core Rules

### C99 ABI & Opaque Handles
- Defined entirely in the single public header `<mge/c/mge_c.h>`.
- Only includes `<stddef.h>`, `<stdint.h>`, and `<stdbool.h>`. No C++ standard library types or templates are exposed.
- All engine handles are opaque pointer types:
  - `mge_app*`: Engine application and subsystem coordinator.
  - `mge_mesh*`: Uploaded procedural or custom 3D mesh.
  - `mge_texture*`: 2D RGBA texture resource.
  - `mge_audio_sample*`: Sound effect or audio sample loaded into memory.
  - `mge_block_registry*`: Voxel block catalog.
  - `mge_voxel_world*`: Voxel grid and world manager.
- Entities are 64-bit scalar identifiers (`mge_entity`). The invalid entity is `MGE_NULL_ENTITY`.

### `main()` Ownership
In C++, games hook into the engine via `mge_main`. In C, your code owns `main()` and drives the engine lifecycle explicitly:
```c
int main(int argc, char* argv[]) {
    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.title = "My C Game";
    config.width = 1280;
    config.height = 720;

    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init;
    callbacks.on_update = on_update;
    callbacks.on_render = on_render;

    return (int)mge_app_run(&config, &callbacks);
}
```

### Memory Ownership Rules
1. **Explicit Destruction**: Any handle created by an `mge_*_create*()` function must be freed with its corresponding `mge_*_destroy(handle)` function (e.g. `mge_mesh_destroy`, `mge_texture_destroy`, `mge_audio_sample_destroy`, `mge_block_registry_destroy`, `mge_voxel_world_destroy`).
2. **Borrowed Strings**: Strings returned by the engine (such as `mge_last_error()` and `mge_version_string()`) are borrowed pointers with thread-local lifetime. They remain valid until the next C API call on the same thread. Do not call `free()` on them.
3. **Copied Buffers**: Input arrays and strings passed to the engine (e.g., vertex arrays, pixel buffers, action names) are copied or processed synchronously by the call. The caller retains ownership and may safely free or reuse them immediately after the function returns.

### Threading Rules
- All C API functions must be called exclusively from the main application thread, mirroring the C++ engine architecture.
- Callbacks (`on_init`, `on_update`, `on_fixed_update`, `on_render`, `on_shutdown`, ECS system callbacks, and each queries) execute synchronously on the main thread.

### GPU Handle Lifetime & Shutdown Safety
Every GPU resource (`mge_mesh`, `mge_texture`) is registered with the engine's `GpuResourceTracker`. When `mge_app` shuts down, all live GPU handles are released *before* the underlying `GpuDevice` is destroyed. If an application exits without destroying a mesh or texture, a warning is logged in Debug builds, but no crash or GPU hang occurs. Destroying a handle after engine shutdown is guaranteed to be a safe no-op.

### Versioning & ABI Extensibility
- **Header Versions**: `MGE_C_API_VERSION_MAJOR` (1) and `MGE_C_API_VERSION_MINOR` (0).
- **Runtime Query**: `mge_c_api_version()` returns `(major << 16) | minor`.
- **Struct Evolution**: All configuration structs passed by pointer carry `size_t struct_size` as their first field. Structs are strictly append-only; existing field offsets and types never change across minor versions.
- **Enums**: Enum values are never renumbered. Deprecated values remain available for at least one minor release cycle before removal.

---

## 2. Minimal Example

Below is a complete standalone C program creating a procedural spinning cube with procedural audio and 2D UI text:

```c
#include <mge/c/mge_c.h>

#include <math.h>
#include <stdbool.h>
#include <string.h>

typedef struct GameState {
    mge_mesh* cube;
    mge_audio_sample* coinSound;
    float rotationY;
} GameState;

static bool on_init(mge_app* app, void* user_data) {
    GameState* state = (GameState*)user_data;

    // Create procedural unit cube
    state->cube = mge_mesh_create_cube(app, 1.0f);
    if (!state->cube) return false;

    // Create procedural retro sound effect
    state->coinSound = mge_audio_sfx_create_preset(app, MGE_SFX_COIN, 0);

    // Bind input actions
    mge_input_bind_action(app, "Quit", "Escape");
    mge_input_bind_action(app, "Coin", "Space");

    // Setup camera view & perspective projection
    float view[16] = {
        1.0f,  0.0f,          0.0f,          0.0f,
        0.0f,  0.89442719f,  -0.44721360f,   0.0f,
        0.0f,  0.44721360f,   0.89442719f,   0.0f,
        0.0f, -0.89442719f,  -4.47213595f,   1.0f
    };
    const float f = 1.0f / tanf(1.04719755f * 0.5f); // 60 deg FOV
    float proj[16] = {0};
    proj[0] = f / (800.0f / 600.0f);
    proj[5] = f;
    proj[10] = 100.0f / (0.1f - 100.0f);
    proj[11] = -1.0f;
    proj[14] = (0.1f * 100.0f) / (0.1f - 100.0f);
    mge_renderer_set_camera(app, view, proj);

    return true;
}

static void on_update(mge_app* app, float dt, void* user_data) {
    GameState* state = (GameState*)user_data;

    if (mge_input_is_action_pressed(app, "Quit")) {
        mge_app_request_stop(app);
    }
    if (mge_input_is_action_pressed(app, "Coin") && state->coinSound) {
        mge_audio_play(app, state->coinSound, 1.0f, 0.0f);
    }

    state->rotationY += dt * 1.5f;
    mge_sky_advance_time(app, dt * 0.1f);
}

static void on_render(mge_app* app, void* user_data) {
    GameState* state = (GameState*)user_data;

    const float c = cosf(state->rotationY);
    const float s = sinf(state->rotationY);
    float model[16] = {
         c,    0.0f,  -s,   0.0f,
        0.0f,  1.0f, 0.0f,  0.0f,
         s,    0.0f,   c,   0.0f,
        0.0f,  0.0f, 0.0f,  1.0f
    };

    float color[4] = {0.2f, 0.7f, 1.0f, 1.0f};
    mge_renderer_draw_mesh(app, state->cube, model, color);

    float textColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    mge_ui_text(app, 20.0f, 20.0f, "Hello from C", 2.0f, textColor);
}

static void on_shutdown(mge_app* app, void* user_data) {
    (void)app;
    GameState* state = (GameState*)user_data;
    if (state->coinSound) mge_audio_sample_destroy(state->coinSound);
    if (state->cube) mge_mesh_destroy(state->cube);
}

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;

    mge_app_config config;
    memset(&config, 0, sizeof(config));
    config.struct_size = sizeof(mge_app_config);
    config.title = "Hello C";
    config.width = 800;
    config.height = 600;

    GameState state;
    memset(&state, 0, sizeof(state));

    mge_app_callbacks callbacks;
    memset(&callbacks, 0, sizeof(callbacks));
    callbacks.struct_size = sizeof(mge_app_callbacks);
    callbacks.on_init = on_init;
    callbacks.on_update = on_update;
    callbacks.on_render = on_render;
    callbacks.on_shutdown = on_shutdown;
    callbacks.user_data = &state;

    return (int)mge_app_run(&config, &callbacks);
}
```

---

## 3. Building Games in C with CMake

Add your C game using the CMake helper `mge_add_c_game()` declared in `MgeGame.cmake`:

```cmake
cmake_minimum_required(VERSION 3.24)
project(my_c_game LANGUAGES C CXX)

find_package(mge 2.0 REQUIRED)

mge_add_c_game(my_c_game
    SOURCES Main.c
    SMOKE_FRAMES 60
)
```

`mge_add_c_game` automatically:
- Enforces the C99 standard (`C_STANDARD 99`).
- Configures warning flags under `-Wall -Wextra -Werror` (`MGE_WERROR`).
- Sets `LINKER_LANGUAGE CXX` so the underlying C++ runtime and engine dependencies link correctly.
- Registers a smoke test target run under CTest (`smoke: my_c_game offscreen 60 frames`).
- Exposes a `run-my_c_game` build target for convenience.

---

## 4. API Reference Summary

### Core & Application
| Function | Description |
| :--- | :--- |
| `mge_c_api_version()` | Returns `(MGE_C_API_VERSION_MAJOR << 16) \| MGE_C_API_VERSION_MINOR`. |
| `mge_version_string()` | Returns the engine semantic version string (e.g. `"1.0.0"`). |
| `mge_last_error()` | Returns thread-local borrowed error message string. |
| `mge_app_run(config, callbacks)` | Starts and runs the application main loop. Returns `mge_result`. |
| `mge_app_request_stop(app)` | Requests application loop exit after the current frame. |
| `mge_time_delta(app)` | Returns scaled delta time for the current frame. |
| `mge_time_elapsed(app)` | Returns total elapsed simulation time. |
| `mge_time_frame_count(app)` | Returns total number of rendered frames. |
| `mge_time_set_scale(app, scale)` | Sets time scale multiplier (1.0 = normal, 0.0 = pause). |
| `mge_parallel_for(app, count, grain, fn, user_data)` | Calls `fn(first, last, user_data)` for blocks of `grain` items on this thread and on workers, and returns when all are done. Each block should only write what belongs to its items, and not call the API. |

### Crash Reports

| Function | Description |
|----------|-------------|
| `mge_crash_reports_install(directory, application, max_reports, signals)` | When the program dies, a text file with the reason, the stack, the last log messages and the notes ([details](../src/mge/core/README.md#crash-reports--mgecorecrashreporth-539), #539). Before `mge_app_run`. |
| `mge_crash_reports_note(key, value)`, `mge_crash_reports_write(reason)` | A line of the report; one that the game writes itself. |
| `mge_crash_reports_newest(directory)`, `mge_crash_reports_remove()` | To tell the player about it; not any more. |
| `mge_user_data_path(organization, application)` | The folder of the player for saves, settings and these reports. |

### Platform services
Achievements, leaderboards and cloud files (#538): of Steam, or in a folder ([how they behave](../src/mge/services/README.md)). They need no
app; main thread only.

| Function | Description |
|----------|-------------|
| `mge_services_params_default(&params)`, `mge_services_create(&params)`, `mge_services_destroy(services)` | `directory` for the local ones, the `achievements` of the game, `steam_app_id` (0: Steam isn't tried). `destroy` saves what is missing. |
| `mge_services_update(services, dt)` | Each frame: collects what has happened and saves what has changed. |
| `mge_services_event_count`, `mge_services_get_event(services, i, &event)`, `mge_services_get_score(services, event, i, &entry)` | Of the last update: `MGE_SERVICE_ACHIEVEMENT_UNLOCKED`, `_SCORE_SUBMITTED`, `_SCORES_RECEIVED`, `_OVERLAY_SHOWN`, `_OVERLAY_HIDDEN`. |
| `mge_services_backend`, `mge_services_has_overlay` | `"local"` or `"steam"`; if it shows achievements itself. |
| `mge_services_player_id`, `mge_services_player_name`, `mge_services_set_player_name`, `mge_services_language` | Who plays. Only the local ones can be told. |
| `mge_services_unlock(services, id)`, `mge_services_unlocked`, `mge_services_reset_progress` | Achievements. |
| `mge_services_stat(services, name)`, `mge_services_set_stat`, `mge_services_add_to_stat` | Numbers; one that reaches the goal of an achievement unlocks it. |
| `mge_services_submit_score(services, board, score, order)`, `mge_services_request_scores(services, board, view, count)` | The number of the event that will come with the answer. |
| `mge_services_write_file`, `mge_services_read_file`, `mge_services_delete_file`, `mge_services_file_count`, `mge_services_file_name` | Small files that follow the player. |
| `mge_services_set_presence(services, key, value)`, `mge_services_open_overlay(services, page)`, `mge_services_open_url` | What friends see; false: there is no overlay. |
| `mge_services_sync(services)` | Saves now. |
| `mge_restart_through_steam(app_id)` | At the start of `main`; true: quit, Steam is starting the game again. |

### Fingers and gestures

| Function | Description |
|----------|-------------|
| `mge_input_touch_count(app)`, `mge_input_touch_get(app, index, &touch)` | The fingers on the screen, in pixels like the mouse ([details](../src/mge/core/README.md#touch-and-gestures--mgecoretouchh-536), #536). |
| `mge_gesture_count(app)`, `mge_gesture_get(app, index, &gesture)` | Taps, long presses and swipes of this frame, of fingers that aren't on the UI. |
| `mge_gesture_get_transform(app, &transform)` | Drag, pinch and turn of this frame. |
| `mge_gesture_get_settings(app, &settings)`, `mge_gesture_set_settings(app, &settings)` | Distances and times. |
| `mge_ui_touch_stick(app, id, x, y, width, height, radius, &out_x, &out_y)`, `mge_ui_touch_button(app, label, x, y, width, height)` | Between `mge_ui_begin` and `mge_ui_end`: controls for the thumbs. |
| `mge_ui_wants_touch(app, &touch)` | This finger landed on a control or a panel. |
| `mge_input_set_mouse_touch(app, on)`, `mge_test_inject_touch(app, id, x, y, down)` | The mouse as a finger (also `MGE_MOUSE_TOUCH=1`), and fingers for tests. |

### 2D characters on skeletons
Files of DragonBones (#534). Pixels with y down, angles in radians, clockwise.

| Function | Description |
|----------|-------------|
| `mge_rig_load(path, armature)`, `mge_rig_parse(skeleton, atlas, armature)`, `mge_rig_destroy(rig)` | The file: one for all who look like it. `NULL` on failure. |
| `mge_rig_texture`, `mge_rig_clip_count/name/duration`, `mge_rig_skin_count/name` | What is in it. |
| `mge_rig_player_create(rig)`, `mge_rig_player_destroy`, `mge_rig_player_update(player, dt)` | One character. It outlives its rig. |
| `mge_rig_player_play(player, clip, &params)`, `mge_rig_play_params_default`, `mge_rig_player_stop(player, layer, fade)` | Blends into a clip; `params.layer` above 0 plays it over the others. `NULL`: the default parameters. |
| `mge_rig_player_set_speed`, `mge_rig_player_set_time`, `mge_rig_player_clip`, `mge_rig_player_time`, `mge_rig_player_finished` | Of a layer. |
| `mge_rig_player_set_skin`, `mge_rig_player_set_piece(player, slot, piece)`, `mge_rig_player_set_color` | `piece`: `""` = nothing, `NULL` = what the clips show. |
| `mge_rig_player_set_goal(player, joint, &goal)`, `mge_rig_goal_default` | A joint turns to a point: a head that looks, an arm that reaches. `NULL`: no more. |
| `mge_rig_player_event_count`, `mge_rig_player_event`, `mge_rig_player_fired(player, event)` | Markers that the clips passed in the last update. |
| `mge_rig_player_joint(player, joint, &place, position, tip)`, `mge_rig_to_local(&place, x, y, &out_x, &out_y)` | Where a joint is, for what it holds, and from pixels to the rig's space, for goals. |

### Video
| Function | Description |
|----------|-------------|
| `mge_video_open(app, path, &params)`, `mge_video_destroy(video)` | An MPEG-1 file ([how to convert](ASSETS.md#video-532)) with its sound (`mge_video_params_default(&params)` first, or `NULL`). `NULL` on failure (#532). |
| `mge_video_update(video, dt)` | Each frame, in `on_update`; true: there is a new picture. |
| `mge_video_texture(video)`, `mge_video_pixels(video)` | The picture, for `mge_ui_image` or materials, and its RGBA8. |
| `mge_video_play`, `mge_video_pause`, `mge_video_seek(video, seconds)`, `mge_video_set_loop`, `mge_video_set_volume` | |
| `mge_video_is_playing`, `mge_video_ended`, `mge_video_time`, `mge_video_get_info(video, &info)` | `mge_video_time` is what subtitles follow. |

### Fonts
| Function | Description |
|----------|-------------|
| `mge_font_load(app, path, pixels)`, `mge_font_destroy(font)` | A `.json` of [`mge font`](CLI.md#mge-font), sharp at any size, or a `.ttf`/`.otf` for texts of about `pixels` (#533). |
| `mge_font_measure(font, text, pixels, &width, &height)` | Also headless; `NULL`: the built-in font. |
| `mge_ui_text_font(app, font, x, y, text, pixels, color, &effects)` | Text with a font, and an outline, a shadow or a glow behind it (`mge_text_effects_default(&effects)` first; `NULL`: none). |
| `mge_ui_set_font(app, font, pixels)`, `mge_ui_set_text_effects(app, &effects)` | For all widgets and subtitles. |

### Accessibility

| Function | Description |
|----------|-------------|
| `mge_set_color_vision(app, &vision)` | A filter over the whole image for the colour-blind, or to see the game as they do; NULL = off ([details](../src/mge/gpu/README.md#colour-blindness-535), #535). |
| `mge_color_vision_apply(&vision, rgb, out_rgb)`, `mge_contrast_ratio(rgb_a, rgb_b)` | To choose and test colours. |
| `mge_ui_set_text_scale(app, scale)`, `mge_ui_set_high_contrast(app, on)` | Larger texts; white, black and yellow. |
| `mge_subtitle_say(app, speaker, text, seconds, delay)`, `mge_subtitle_caption(app, sound, seconds, delay)`, `mge_subtitle_clear(app)` | Subtitles, and sounds in brackets; 0 seconds = as long as it takes to read ([details](../src/mge/ui/README.md)). |
| `mge_subtitle_draw(app, bottom)` | Between `mge_ui_begin` and `mge_ui_end`. |
| `mge_subtitle_settings_default(&settings)`, `mge_subtitle_set_settings(app, &settings)`, `mge_subtitle_set_speaker_color(app, speaker, r, g, b)` | Options for the player, and colours. |
| `mge_subtitle_count(app)`, `mge_subtitle_get(app, index, &subtitle)` | What is shown, to draw it another way. |
| `mge_subtitle_track_load(path)`, `mge_subtitle_track_parse(text)`, `mge_subtitle_track_count(track)`, `mge_subtitle_follow(app, track, seconds)`, `mge_subtitle_track_destroy(track)` | An `.srt` or `.vtt` file, with the time of a video or cutscene. |

### Replays

| Function | Description |
|----------|-------------|
| `mge_replay_record(app, path)`, `mge_replay_play(app, path, real_time)` | In `on_init`: records the input and the time of each frame, or plays them again ([details](../src/mge/core/README.md#replays--mgecorereplayh-537), #537). Without code: `MGE_RECORD=<file>` and `mge replay <file>`. |
| `mge_replay_value(app, name, now)` | A seed, the date: `now`, or what it was when it was recorded. |
| `mge_replay_add_state(app, data, size)` | In the update: what is compared after each frame, for state outside of entities. |
| `mge_replay_get_mode(app)`, `mge_replay_frame(app)`, `mge_replay_frame_count(app)` | What it does, and how far it is. |
| `mge_replay_diverged_at(app)` | The first frame that had another state, or 0. `mge_app_run` returns 1 then. |

### Input
| Function | Description |
| :--- | :--- |
| `mge_input_bind_action(app, action, key)` | Binds an action string to a key or mouse button name: `"Space"`, `"F5"`, `"Left"`, `"MouseLeft"`… (list in the header; any case). Unknown names return `MGE_ERROR_INVALID_ARGUMENT`. |
| `mge_input_bind_axis(app, axis, neg, pos)` | Binds an axis string to two keys in `[-1.0, 1.0]`. |
| `mge_input_is_action_pressed(app, action)` | True if action transitioned down during the current frame. |
| `mge_input_is_action_down(app, action)` | True while the action key is currently held down. |
| `mge_input_is_action_released(app, action)` | True if action transitioned up during the current frame. |
| `mge_input_get_axis(app, axis)` | Returns current value of an axis in `[-1.0, 1.0]`. |
| `mge_input_mouse_delta(app, &dx, &dy)` | Mouse motion of the current frame, also while the cursor is locked. |
| `mge_input_set_cursor_lock(app, locked)` | Captures and hides the OS cursor for FPS-style controls. |
| `mge_test_inject_key(app, key, down)` | Presses or releases a key or mouse button in automated tests (also headless; reaches the UI). Edges last one frame. |
| `mge_input_gamepad_{count,connected,name}` | Connected gamepads (slots `0..MGE_MAX_GAMEPADS-1`, the player index). |
| `mge_input_gamepad_button_{down,pressed,released}(app, pad, "South")` | Gamepad buttons by name (South/East/West/North, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder, Dpad*). |
| `mge_input_gamepad_axis(app, pad, "LeftX")` / `mge_input_gamepad_stick(app, pad, left, &x, &y)` | Sticks (-1..1, radial deadzone) and triggers (0..1). |
| `mge_input_gamepad_rumble(app, pad, low, high, ms)` | Rumble; `false` without a window or when the slot is empty. |
| `mge_input_last_device(app)` / `mge_input_last_gamepad(app)` | `MGE_INPUT_DEVICE_KEYBOARD_MOUSE` or `_GAMEPAD`, for button prompts. |
| `mge_input_bind_action_gamepad(app, action, pad, button)` | Adds a gamepad button to an action (keys keep working). |
| `mge_input_bind_axis_gamepad(app, axis, pad, gamepad_axis, scale)` | Adds a gamepad axis to an axis (summed with keys, clamped). |
| `mge_test_inject_gamepad{,_button,_axis}` | Synthetic gamepad connection, buttons and axes for tests (also headless). |

### Entity Component System (ECS)
| Function | Description |
| :--- | :--- |
| `mge_entity_create(app)` | Creates a new active entity. |
| `mge_entity_destroy(app, entity)` | Destroys an entity and all its attached components. |
| `mge_entity_is_valid(app, entity)` | Checks if an entity exists and is alive. |
| `mge_transform_{set,get,has,remove}` | Built-in 3D transform component (position, quaternion, scale). |
| `mge_camera_{set,get,has,remove}` | Built-in camera component (FOV, planes, orthographic toggle). |
| `mge_character_controller_{set,get,has,remove}` | Built-in kinematic character controller. |
| `mge_rigid_body_{set,get,has,remove}` | Built-in dynamic / kinematic rigid body component (see [Rigid bodies](#rigid-bodies-507) for those that rotate). |
| `mge_component_register(app, name, size, align)` | Registers a custom component type in the runtime pool. |
| `mge_component_add(app, entity, id)` | Allocates and attaches a zero-initialized component. |
| `mge_component_get(app, entity, id)` | Returns pointer to raw component memory, or NULL. |
| `mge_component_has(app, entity, id)` | Checks if entity possesses the component type. |
| `mge_component_remove(app, entity, id)` | Detaches the component. |
| `mge_component_each(app, ids, count, cb, user_data)` | Iterates entities matching all component types simultaneously. |
| `mge_component_group(app, ids, count)` | Keeps the entities with all of these components together in memory, for a faster `mge_component_each` over them (#502). |
| `mge_system_add(app, phase, name, fn, user_data)` | Schedules a system callback in `MGE_PHASE_FIXED/UPDATE/RENDER`. |
| `mge_component_add_field(app, id, name, type, offset)` | Describes a field of a runtime component (`MGE_FIELD_BOOL/I32/U32/I64/F32/F64/VEC2/VEC3/VEC4/QUAT/ENTITY`) so scenes include it (#208). |
| `mge_scene_save(app, path)` | Writes every entity with a reflected component (built-ins + described runtime components) as an mge-scene JSON file (atomic). |
| `mge_scene_load(app, path)` | Adds a scene file's entities to the world, remapping entity references; returns the count or -1. |

> **Runtime Component Pointer Validity & Iteration Safety:** Pointers stay valid across adds. Removing a component or destroying an entity invalidates pointers to that component and to the one that was last in its pool. Inside `mge_component_each`, you may safely create entities, add/remove components, or destroy entities: entities destroyed or missing components are skipped, and entities newly created during iteration are not visited in that pass. The components of a group (`mge_component_group`) change places more often: pointers to them last until any of the group's components is added to an entity that doesn't have it, or removed. Get them again after that, also inside `mge_component_each`.

> **Scenes and saves (#208):** describe a C struct once and it travels through scene files with the built-in
> components. Register the component and its fields in every app that loads the file; the ids may differ between
> apps (components are matched by name, fields by name).
>
> ```c
> typedef struct Health { float current; int32_t armor; mge_entity lastAttacker; } Health;
> mge_component_id health = mge_component_register(app, "Health", sizeof(Health), 8);
> mge_component_add_field(app, health, "current", MGE_FIELD_F32, offsetof(Health, current));
> mge_component_add_field(app, health, "armor", MGE_FIELD_I32, offsetof(Health, armor));
> mge_component_add_field(app, health, "lastAttacker", MGE_FIELD_ENTITY, offsetof(Health, lastAttacker));
> mge_scene_save(app, "save.json");
> ...
> int created = mge_scene_load(app, "save.json");
> ```

### Rendering & UI
| Function | Description |
| :--- | :--- |
| `mge_mesh_create_{cube,sphere,plane,cylinder}` | Generates procedural 3D primitives. |
| `mge_mesh_upload(app, vertices, v_count, indices, i_count)` | A mesh from x y z positions and triangles, white and with smooth normals. |
| `mge_mesh_create_dynamic(app)` | An empty mesh whose shape changes every frame: `mge_soft_body_update_mesh`. |
| `mge_mesh_destroy(mesh)` | Frees GPU and CPU resources for a mesh. |
| `mge_renderer_draw_mesh(app, mesh, model, color)` | Records a mesh draw for this frame's 3D pass (drawn at the end of `on_render`, after the shadow pass; keep the mesh alive until then). `color` is currently unused. |
| `mge_renderer_set_lighting(app, &lighting)` | Configures directional sun, ambient sky/ground, and fog. |
| `mge_renderer_set_camera(app, view, proj)` | Sets active view and projection matrices. |
| `mge_sky_set_time_of_day(app, hour)` | Sets sun angle and atmospheric sky gradient (0.0 to 24.0). |
| `mge_sky_advance_time(app, hours)` | Advances day/night cycle. |
| `mge_ui_rect(app, x, y, w, h, color)` | Draws a filled 2D rectangle in screen pixel space. |
| `mge_ui_rect_outline(app, x, y, w, h, color, thickness)` | Draws a stroked rectangle outline. |
| `mge_ui_line(app, x0, y0, x1, y1, color, thickness)` | Draws a 2D line segment. |
| `mge_ui_text(app, x, y, text, scale, color)` | Renders text using the embedded 8x8 bitmap font. |
| `mge_texture_create_rgba(app, w, h, pixels)` | Uploads 2D RGBA8 pixel buffer to GPU. |
| `mge_texture_destroy(texture)` | Frees texture GPU memory. |
| `mge_ui_image(app, texture, x, y, w, h, color)` | Renders textured 2D sprite. |
| `mge_ui_sprite(app, texture, &sprite)`, `mge_sprite_default` | The same with pivot, rotation, a part of the texture and a normal map (#529). |
| `mge_ui_rig(app, texture, player, &place)`, `mge_rig_place_default` | A [2D character](#2d-characters-on-skeletons), in the same batch as the sprites (#534). |
| `mge_lighting2d_{create,destroy,clear,add_light,add_occluder,add_tiles,set_ambient,set_depth}`, `mge_light2d_default` | Point and spot lights for `mge_ui_*`, and what stops them (#529). |
| `mge_ui_set_lighting2d(app, lighting, camera)`, `mge_ui_set_lit(app, lit)` | Draws this frame's 2D with them; `false` for the HUD. |
| `mge_lighting2d_build(lighting, min, max)`, `mge_lighting2d_light_at` | How much light there is somewhere, also headless. |
| `mge_texture_create_normal_map(app, w, h, pixels, strength)` | Of a picture whose bright parts stand out. |

### UI toolkit, localization and dialogue (#378)
The immediate-mode toolkit (ADR 0008) adds layout, focus and keyboard/gamepad navigation. Build it every frame in
`on_render`; `mge_ui_end` draws it. Headless games pass the screen size to `mge_ui_begin`. Localization and dialogue are
headless and need no app; strings they return stay valid until the next call on the same object.

| `mge_ui_begin(app, w, h)` / `mge_ui_end(app)` | Opens / closes (and draws) a UI frame; `w, h <= 0` = window size. |
| `mge_ui_begin_panel(app, id, x, y, w, h)` / `_anchored(app, id, anchor, w, h)` / `mge_ui_end_panel` | Panels (0 size = fit content). |
| `mge_ui_begin_row` / `mge_ui_begin_column` / `mge_ui_end_layout` / `mge_ui_spacer` | Nested layouts. |
| `mge_ui_label`, `mge_ui_button`, `mge_ui_toggle`, `mge_ui_slider`, `mge_ui_text_field`, `mge_ui_progress_bar` | Widgets (ids = labels, `"Play##menu"`). |
| `mge_ui_action_glyph(app, action, height)`, `mge_ui_draw_action_glyph(app, action, x, y, height, alpha)`, `mge_input_action_label(app, action)` | The control of an action on the device in use, as a picture or a word: "E", "Cross" (#548). |
| `mge_ui_back_pressed`, `mge_ui_wants_mouse`, `mge_ui_wants_text_input`, `mge_ui_set_scale` | Navigation and input state. |
| `mge_localization_create/destroy`, `_load_csv(loc, text)`, `_load_csv_file(loc, path)`, `_set_language` | CSV string tables (`key,en,es…`). |
| `mge_tr(loc, key)` / `mge_tr_plural(loc, key, n)` | Lookup with fallback language; CLDR plural keys, `{n}`. |
| `mge_dialogue_create(script)` / `mge_dialogue_load(path)` / `mge_dialogue_destroy` | Yarn Spinner subset (ADR 0009). |
| `mge_dialogue_start(d, node)` / `mge_dialogue_advance(d)` → `MGE_DIALOGUE_LINE/OPTIONS/COMMAND/END` | Runs the conversation. |
| `mge_dialogue_line_text/speaker/id`, `_option_count/text/available`, `_choose`, `_command_name/arg_count/arg` | Current step. |
| `mge_dialogue_set/get_number/bool/string`, `_visit_count` | Variables shared with the script. |
| `mge_dialogue_set_localization(d, loc)`, `mge_dialogue_save(d)` / `mge_dialogue_restore(d, json)` | `#line:id` lookups; mid-conversation saves. |
### glTF models and animation (#377)
| Function | Description |
| :--- | :--- |
| `mge_model_load(app, path)` / `mge_model_load_memory(app, data, size)` | Loads a `.gltf`/`.glb` (asset root and packs). With a GPU it is uploaded and every instance is drawn by the built-in renderer after `on_render`'s own draws; headless apps get nodes, skins and clips without GPU data. |
| `mge_model_instantiate(app, model)` | Creates the model's entities under a new root entity (returned): move it with `mge_transform_set`. `mge_model_find_node(app, root, name)` finds a node's entity. |
| `mge_model_clip_count/clip_name/clip_duration/find_clip` | The file's animations, in file order. |
| `mge_model_destroy(model)` | Destroys the model and its instances (also safe after the app ended). |
| `mge_animation_play(app, root, clip, loop, speed)` | Plays a clip on every skinned or morphed node of an instance; `mge_animation_stop`, `mge_animation_time`. |
| `mge_animator_controller_create()` | One-layer state machine: `_add_parameter` (float/bool/trigger), `_add_state(name, clip, duration, speed, loop)`, `_add_event`, `_add_transition(from, to, crossfade, exit_time)`, `_add_condition`, `_set_default_state`. |
| `mge_animator_attach(app, root, controller)` | Attaches a copy to an instance; then `mge_animator_set_float/bool/trigger`, `_current_state(_name)`, `_normalized_time`, `_event_count/_event_name` (events of the last step, valid until the next frame). |

### Acting (#541–#550)
What goes over the animation of a character. `entity` is the root of its model; it all moves by itself, before `on_render`. On
each joint or morph target the later ones win: clip or animator, overlay, gestures, emotions, the mouth that speaks, blinks.
```c
mge_face_from_model(app, ana);                                      /* Morph targets of ARKit or Oculus; or mge_face_load */
mge_gestures_basic(app, ana, "head", "shoulder_l", "shoulder_r");
mge_face_feel(app, ana, "angry", 0.6f, 0.35f);
mge_gesture_play(app, ana, "nod", 1.0f, 0.0f);
mge_viseme_track* line = mge_viseme_track_from_text("Who told you that?", 0.0f, "en"); /* Or _load: mge lipsync */
mge_lip_sync_speak(app, ana, line, 0.0f);
mge_viseme_track_destroy(line);                                     /* She goes on */
```

| Function | Description |
|----------|-------------|
| `mge_overlay_play(app, entity, clip, time, loop, weight, joint, blend)` | A clip over the animation, whole or from a joint, instead of it or added. `mge_overlay_set_morph`, `mge_overlay_turn_joint`. They stay until `mge_overlay_clear`: each frame, clear and say again. |
| `mge_gestures_load/parse/basic` | The gestures that a character knows: a `.gestures.json`, or nod, shake, tilt and shrug for any skeleton. |
| `mge_gesture_play(app, entity, name, weight, from)` | A short movement over whatever it is doing; `mge_gesture_stop`, `mge_gesture_playing`. |
| `mge_face_load/parse/from_model` | What its face can do, and the shapes of its mouth: a `.face.json`, or its morph targets. |
| `mge_face_feel(app, entity, emotion, intensity, seconds)` | Goes there from what it feels now; `mge_face_emotion` says how much. `mge_face_blink`, `mge_face_lids`, `mge_face_look`, `mge_face_set_idle`. |
| `mge_attention_setup(app, entity, head)` | It can look at things: the eyes first, then the head, and the back a little. `head` `NULL`: the joint whose name ends in "head". |
| `mge_attention_look(app, entity, name, target, point, priority, weight)` | It looks at the target with the highest priority that it can see: an entity, a point from it, or one in the world. `mge_attention_forget`, `_target`, `_gaze`, `_set_joint`, `_get_settings`, `_set_settings`. |
| `mge_springs_add_chain(app, entity, joint, chain)` | That joint and those below it move by themselves: hair, tails, skirts. `chain` `NULL`: as `mge_spring_chain_default` says. `mge_springs_add_chains` finds the joints by a part of their names. |
| `mge_springs_add_collider(app, entity, joint, a, b, radius)` | A part of the body that they don't go through: a sphere or a capsule. `mge_springs_add_bone_collider`: from a joint to another. `mge_springs_set` (wind, strength), `_reset` at a cut, `_clear`. |
| `mge_model_joint(app, entity, joint, place)` | Where a joint is in the world, as it was last drawn: for what a hand holds. |
| `mge_stage_create()`, `mge_stage_set_mark(stage, name, position, yaw, pose)`, `mge_stage_set_floor(stage, navmesh)` | The marks of a scene and where one can walk. |
| `mge_staging_setup(app, entity, idle, root)`, `mge_staging_set_gait`, `mge_staging_set_pose` | What a character knows how to do, with its clips: walk, run, sit. |
| `mge_staging_walk(app, entity, stage, mark, gait, seconds)` | It goes there without sliding its feet, turns, and takes the pose of the mark. `mge_staging_walk_to`, `_turn`, `_stand`, `_place`, `_finish`, `_stop`, `_seconds_left`, `_pose`. |
| `mge_viseme_track_load/parse/from_text` | What a mouth does during a voice; `_duration`, `_key_count`, `_key`, `_destroy`. |
| `mge_lip_sync_speak(app, entity, track, offset)` | Moves the mouth; `mge_lip_sync_follow` with the time of the audio. Without a track, `mge_lip_sync_set_level` with its loudness. `_stop`, `_speaking`, `_viseme`. |

### Audio & Synthesis
| Function | Description |
| :--- | :--- |
| `mge_audio_sfx_create_preset(app, preset, seed)` | Synthesizes a retro sound (`JUMP`, `COIN`, `HURT`, `EXPLOSION`, `POWER_UP`, `CLICK`). |
| `mge_audio_sfx_create_custom(app, &params)` | Synthesizes custom sfxr sound parameters. |
| `mge_audio_sample_load_wav(app, path)` | Loads and converts a WAV file to mixer format. |
| `mge_audio_sample_destroy(sample)` | Frees sample audio memory. |
| `mge_audio_sample_frame_count(sample)` | Number of audio frames in the sample. |
| `mge_audio_sample_rms(sample)` | Computes root-mean-square amplitude of the sample. |
| `mge_audio_play(app, sample, gain, pan)` | Plays an audio sample through the effects bus. |
| `mge_audio_song_play(app, song_name, fade)` | Plays embedded theme music (`"platformer"`, `"night"`, `"ambient"`). |
| `mge_audio_song_stop(app, fade)` | Stops currently playing music. |
| `mge_audio_set_master_volume(app, volume)` | Sets master volume multiplier in `[0.0, 1.0]`. |
| `mge_audio_set_sfx_volume(app, volume)` | Sets sound effects bus volume. |
| `mge_audio_set_music_volume(app, volume)` | Sets music bus volume. |
| `mge_audio_set_mute(app, mute)` | Mutes or unmutes all audio playback. |

### Particles, tweens, sequences, events and camera rigs (#379)
| Function | Description |
| :--- | :--- |
| `mge_particles_create_preset(app, preset)` | Emitter from a preset (`SPARKS`, `FIRE`, `SMOKE`, `EXPLOSION`, `RAIN`); stepped every frame and drawn as billboards in the scene pass. |
| `mge_particle_params_preset(&params, preset)` + `mge_particles_create(app, &params)` | Tweak a preset's capacity, rate, bursts, shape, ranges, gravity, colour/size over life and blending. |
| `params.gpu`, `params.collide…` | Simulated on the GPU, for tens or hundreds of thousands (#522); there they can collide with what the camera sees (`collide_bounce`, `collide_friction`, `collide_thickness`, `collide_dies`), and `mge_particles_alive` is an upper bound. Without a GPU: on the CPU as usual. |
| `mge_particles_set_position` / `mge_particles_attach(e, entity)` | Emit from a point, or follow an entity's Transform. |
| `mge_particles_burst/play/stop/alive/finished` | Control and query an emitter; `mge_particles_destroy` frees it (also safe after the app ended). |
| `mge_decal_material_set(app, name, &material)` | A material for decals (#524): textures of colour, normal and roughness, all optional, that are copied. |
| `mge_decal_place(app, &decal, point, normal, angle)` | A new entity with a decal on a surface, such as a bullet hole where a ray hit. `lifetime` and `fade` make it go away by itself. |
| `mge_decal_set/get/has/remove(app, entity…)` | The component on an entity of the game, e.g. with a parent that moves. Start from `mge_decal_default`. |
| `mge_terrain_create(app, samples_x, samples_z, spacing, origin)`, `mge_terrain_create_from_png` | Ground as a grid of heights (#525). `app` may be NULL: then it can't be drawn. `mge_terrain_destroy`; bodies made of it keep theirs. |
| `mge_terrain_add_noise`, `mge_terrain_set_heights` | Its shape: hills that add up, or your own numbers. |
| `mge_terrain_raise/flatten/smooth(terrain, x, z, radius, …)` | Round brushes, also while the game runs: the drawing and the collision follow. Wake the bodies that lie there. |
| `mge_terrain_height_at/normal_at/raycast` | Where the ground is, in the world. |
| `mge_terrain_apply_rules`, `mge_terrain_paint`, `mge_terrain_layer_at` | Which of the 8 layers is where, by height and slope or by hand. |
| `mge_terrain_set_layer(terrain, index, &layer)`, `mge_terrain_set_settings` | What a layer looks like (textures are copied), and how much detail is drawn. |
| `mge_renderer_draw_terrain(app, terrain)` | In `on_render`, like `mge_renderer_draw_mesh`. |
| `mge_rigid_body_set_terrain(app, entity, terrain)`, `mge_terrain_move_capsule` | Ground for `mge_physics_world_step`, and for a character that the game moves. |
| `mge_renderer_draw_water(app, mesh, model, &water, time)`, `mge_water_default` | In `on_render`: a surface of water with waves (#526). `mge_mesh_create_grid` makes a mesh for it. Needs `mge_renderer_set_post`, also with every effect off, to show what is under it. |
| `mge_water_height_at/normal_at(&water, x, z, time)` | The same waves, for what floats on them. |
| `mge_reflection_probe_set/get/has/remove`, `mge_renderer_refresh_probes` | Component: the reflections of a room, for glTF models, terrain with `pbr` and water. Its picture is taken by itself. |
| `mge_renderer_set_screen_reflections(app, &settings)` | Reflections of what is in view. `NULL`: off. |
| `mge_renderer_set_volumetric_fog(app, &settings)`, `mge_volumetric_fog_default` | Fog in which the sun, through its shadows, and the local lights are seen (#527); with and without `mge_renderer_set_post`. `NULL`: off. |
| `mge_tween_play(app, &desc)` | Eased float tween on the app clock (delay, plays, yoyo, unscaled); `on_update(value)` every frame, `on_complete` once. `mge_tween_cancel/is_active/count`, `mge_ease_apply`. |
| `mge_sequence_create(app)` | Script of steps: `_call`, `_wait`, `_during(seconds, fn(t))`, `_wait_until(cond)`; `_set_loop`, `_play`, `_stop`, `_finished`. |
| `mge_event_subscribe(app, type, fn, user)` | Integer-typed events with a copied payload: `mge_event_emit` (queued, delivered after `on_update`) or `mge_event_publish` (immediate); `mge_event_unsubscribe`. |
| `mge_third_person_camera_create(&config, yaw, pitch)` | Orbit camera: `_update(dt, target, look_x, look_y, zoom)`, `_snap`, `_position`, `_flat_forward`, `_right`, `_view`; `_apply(rig, app, entity)` drives the app camera. |
| `mge_spline_create(points, count, closed)` | A smooth way through points, by metres (#547): `_length`, `_at(distance, position)`, `_direction`, `_nearest(point)`, `_destroy`. |
| `mge_camera_noise_handheld(strength, seed, &noise)`, `mge_camera_noise_apply(&noise, seconds, position, rotation)` | A camera in somebody's hands: moves its position and rotation just before drawing. |
| `mge_camera_shake_apply(strength, seconds, duration, seed, position, rotation)` | The same, `seconds` after a blow. |
| `mge_camera2d_create(w, h)` | 2D camera: position, zoom, deadzone follow, bounds, shake, `world_to_screen` / `screen_to_world`. |

### Rendering setup: assets, post-processing, lights, shadows and sky (#381)
| Function | Description |
| :--- | :--- |
| `mge_asset_pack_mount(path)` / `mge_asset_packs_unmount_all()` / `mge_asset_exists(path)` | Mount `mge pack` archives; every loader reads them first, with the same relative paths. |
| `mge_texture_load(app, path)` | Loads an image file (asset root relative) now; `NULL` + `mge_last_error` on failure. |
| `mge_texture_load_async(app, path)` | Returns a handle at once; the file is decoded on a worker and uploaded in a later frame. `mge_texture_state` → `LOADING` / `READY` / `FAILED`, `mge_texture_size`. |
| `mge_assets_progress(app)` / `mge_assets_reset_progress` / `mge_assets_finish_all` | Loading-screen progress (`requested`, `completed`, `failed`, `fraction`); block until all are uploaded. |
| `mge_renderer_draw_textured(app, mesh, model, texture)` | Like `draw_mesh`, sampling a texture with the mesh UVs. |
| `mge_post_settings_default/modern(&s)` + `mge_renderer_set_post(app, &s)` | Bloom, tonemap (`NONE`/`ACES`/`AGX`), exposure, FXAA/SMAA/TAA, vignette, saturation/contrast, render scale, motion blur (#523). The 3D pass then renders into an HDR target and the effects write it to the screen before the 2D UI; `NULL` turns every effect off. |
| `mge_renderer_reset_history(app)` | For a cut to another camera or place: TAA forgets the frames before it, and the jump isn't blurred as motion (#523). A camera that turns more than 30° at once does it by itself. |
| `mge_point_light_*` / `mge_spot_light_*` (`_default`, `_set`, `_get`, `_has`, `_remove`) | Light components at the entity's Transform (spots shine along its −Z); `cast_shadow` puts them in the shadow atlas. |
| `mge_shadow_settings_default(&s)` + `mge_renderer_set_shadows(app, &s)` | Cascaded sun shadows (resolution, cascades, distance, biases, shadowed local lights) for the recorded draws; needs a perspective camera from `mge_renderer_set_camera`. `NULL` turns them off. |
| `mge_renderer_set_gpu_driven(app, enabled)` | Lets the GPU decide which recorded meshes and models each camera sees, without those behind others, and draw them with few commands (#521). Same image, for thousands of draws per frame; draw the same things in the same order each frame, as only what changed is sent. |
| `mge_sky_set_enabled`, `mge_sky_get_time_of_day`, `mge_sky_set_day_length(seconds)`, `mge_sky_set_auto_lighting` | Sky on/off; a day length > 0 advances the clock every frame; auto lighting drives sun, ambient and fog from the time of day. `mge_renderer_get_lighting` returns this frame's lighting. |

Settings structs carry `struct_size` (fill them with the `_default` functions first). Headless apps accept every
call and store lights and settings, but have nothing to load textures into: loads fail (`FAILED`) and are counted.

### Views: split screen, minimaps, mirrors (#528)
What `on_render` draws is drawn once for every view added in it. Without any for the window, the camera of
`mge_renderer_set_camera` fills the window as always, so a minimap only needs the view of its texture.

| Function | Description |
| :--- | :--- |
| `mge_view_default(&view)` | The whole window, all layers, with sky and shadows. Fields: `target`, `rect`, `view`, `proj`, `layers`, `mirrored`, `sky`, `shadows`. |
| `mge_view_set_split(&view, count, index, rows)` | The part of one player. |
| `mge_view_set_entity(app, &view, camera)` / `mge_view_size(app, &view, &w, &h)` | The camera component of an entity, with the aspect of the view; its size in pixels for your own matrices. |
| `mge_view_set_mirror(&view, eye, center, right, up, far_plane)` | What an eye sees in a mirror; put the texture on a flat box of that size. |
| `mge_render_texture_create(app, w, h, mipmaps)` | A texture for `view.target`, `mge_renderer_draw_textured` and `mge_ui_image`. |
| `mge_renderer_add_view(app, &view)` | Adds it to this frame. |
| `mge_renderer_set_draw_layers(app, layers)` | Bits of the next draws of this frame; a view shows those that share one with its `layers`. |

```c
mge_view view;
for (int i = 0; i < 2; i++) {
    mge_view_default(&view);
    mge_view_set_split(&view, 2, i, false);
    mge_view_set_entity(app, &view, cameras[i]);
    mge_renderer_add_view(app, &view);
}
```

### Voxel World & Physics
| Function | Description |
| :--- | :--- |
| `mge_block_registry_create(app)` | Creates a new block definition catalog. |
| `mge_block_register(reg, &desc)` | Registers a block type (solid, opaque, color). Returns `block_id`. |
| `mge_block_registry_destroy(reg)` | Frees a block registry. |
| `mge_voxel_world_create(app, reg, gen_fn, user_data)` | Creates a chunked 3D voxel world with optional procedural callback. |
| `mge_voxel_world_destroy(world)` | Destroys the voxel world. |
| `mge_voxel_world_get_block(world, x, y, z)` | Gets block ID at world integer coordinates (auto-loads chunk if generator exists). |
| `mge_voxel_world_set_block(world, x, y, z, id)` | Sets block ID at world integer coordinates (auto-loads chunk). |
| `mge_voxel_world_raycast(world, origin, dir, max_dist, &hit)` | Casts ray through voxel world using fast DDA; returns hit coordinates and normal. |

### Navigation (#380)
Headless: no app needed. Option structs may be `NULL` (defaults) or filled with `mge_*_options_default`. Functions that fill a
caller buffer return the total count (call again with a bigger buffer when it exceeds the capacity), 0 for no path, -1 on
invalid arguments.

| Function | Description |
| :--- | :--- |
| `mge_navmesh_build(positions, vertex_count, indices, index_count, max_slope)` | Navmesh from a triangle list (Y up, CCW). |
| `mge_navmesh_destroy(mesh)` / `mge_navmesh_triangle_count` / `mge_navmesh_region_count` | Lifetime and stats. |
| `mge_navmesh_add_link(mesh, start, end, bidirectional, cost, user_id, max_snap)` | Off-mesh link (jump, ladder); returns its index or -1. |
| `mge_navmesh_find_path(mesh, start, end, &options, out_points, out_links, capacity)` | Path corners (xyz) and the link taken to reach each. |
| `mge_navmesh_raycast(mesh, start, end, max_snap, &fraction, position)` | True when the line leaves the walkable surface. |
| `mge_navmesh_find_nearest(mesh, point, max_distance, out)` | Closest walkable point. |
| `mge_grid_find_path(w, h, costs, sx, sy, gx, gy, &options, out_cells, capacity)` | A* over a row-major cost grid (<= 0 blocked). `options.uniform_cost`: free cells all cost 1 (Jump Point Search, much faster around large obstacles). |
| `mge_flow_field_build(w, h, costs, goals, goal_count, &options)` | Flow field towards the nearest goal (NULL if none is usable). |
| `mge_flow_field_distance/next/direction/sample(field, …)` | Cost to the goal, next cell, unit direction per cell or smoothly at a position. |
| `mge_grid_hierarchy_create(w, h, costs, &options)` / `_destroy` | A large grid that many paths are searched on (#518): 1024 × 1024 cells in a fraction of the time, at most a few percent longer. |
| `mge_grid_hierarchy_find_path(map, sx, sy, gx, gy, out_cells, capacity)` | As `mge_grid_find_path`. |
| `mge_grid_hierarchy_connected(map, ax, ay, bx, by)` | Whether there is a way, at once. |
| `mge_grid_hierarchy_set_cost(map, x, y, cost)` + `_update(map)` | Something was built or torn down; only the chunks around it are looked at again. |
| `mge_nav_volume_create(sx, sy, sz, solid, &settings)` / `_create_from_triangles` / `_destroy` | The free space of a box of cells, for what flies or swims (#518). `settings`: origin, cell size, agent radius. |
| `mge_nav_volume_find_path(volume, start, end, &options, out_points, capacity)` | The points of the way (xyz). |
| `mge_nav_volume_raycast(volume, start, end, &fraction, position)` / `_is_free(volume, point)` | Whether something is in the way of a straight flight; whether an agent can be there. |
| `mge_nav_volume_set_solid(volume, x, y, z, solid)` + `_update(volume)` | Changes the map. |

### Rigid bodies (#507, #509)
Boxes, spheres, capsules and static triangle meshes that rotate, on the engine's own solver: always present and headless.
Bodies are the entities with a `Transform` (their center) and a rigid body. Step the world from `on_fixed_update`:

```c
mge_physics_world* physics = mge_physics_world_create(NULL); /* NULL = gravity (0, -28, 0) */

mge_rigid_body_desc box;
mge_rigid_body_desc_default(&box, MGE_BODY_BOX); /* 1 kg, 1 m, rotates */
box.mass = 20.0f;
mge_rigid_body_set_desc(app, crate, &box);
mge_rigid_body_apply_impulse(app, crate, impulse, hit_point);

mge_physics_world_step(physics, app, voxels, fixed_dt); /* voxels may be NULL */
```

| Function | Description |
| :--- | :--- |
| `mge_rigid_body_desc_default(desc, shape)` | Fills a descriptor for `MGE_BODY_BOX/SPHERE/CAPSULE/MESH` and sets its `struct_size`. |
| `mge_rigid_body_{set,get}_desc(app, entity, desc)` | Adds or replaces the body; reads it back with its velocities and `grounded`. |
| `mge_rigid_body_set_velocity(app, entity, linear, angular)` | Either may be NULL. |
| `mge_rigid_body_apply_impulse(app, entity, impulse, point)` | A hit at a point in world space; NULL = at the center. |
| `mge_collision_mesh_{create,destroy}` | Triangles for static mesh bodies, which keep them after the destroy. |
| `mge_physics_world_{create,destroy,step}` | Steps every body of the app; blocks of `voxels` are solid ground. |
| `mge_physics_world_set_substeps(world, n)` | 4 by default; more for tall stacks and fast spins. |
| `mge_physics_world_set_sleep(world, velocity, delay)` | Bodies that rotate sleep after `delay` s (0.5) without going anywhere faster than `velocity` m/s (0.05; 0 = never), and then cost almost nothing. |
| `mge_physics_world_sleeping_count(world)` | How many sleep. In the descriptor: `can_sleep`, and `sleeping` to read. |
| `mge_rigid_body_wake(app, entity)` | Rarely needed: hits, velocities, contacts and new positions wake bodies by themselves. |

`rotates = false` in the descriptor, or `mge_rigid_body_set`, makes the cheaper bodies that only move.

**Joints** hold two bodies together where they are, or one to the world (`MGE_NULL_ENTITY`). Anchors are in world space:

```c
mge_joint_desc hinge;
mge_joint_desc_default(&hinge, MGE_JOINT_HINGE); /* Also FIXED, SLIDER, BALL, CONE, DISTANCE */
hinge.axis[0] = 0.0f; hinge.axis[1] = 1.0f; hinge.axis[2] = 0.0f;
hinge.min_limit = 0.0f; hinge.max_limit = 1.6f; /* Radians from where the bodies are now */
mge_joint joint = mge_joint_add(physics, app, door, MGE_NULL_ENTITY, &hinge);
```

| Function | Description |
| :--- | :--- |
| `mge_joint_desc_default(desc, type)` | Fills a descriptor and sets its `struct_size`. |
| `mge_joint_{add,remove,exists}` | `add` returns `MGE_JOINT_INVALID` if an entity has no body or no `Transform`. |
| `mge_joint_set_motor(world, joint, enabled, speed)` | Hinges (rad/s) and sliders (m/s). |
| `mge_joint_position(world, joint)` | Angle of a hinge or position of a slider since it was made. |
| `mge_physics_world_broken_joints(world, out, capacity)` | Those whose `break_force` was exceeded in the last step; returns how many. |
| `mge_physics_world_shift_origin(world, shift)` | After a rebase of a floating origin: moves the joints held to the world. |

### Vehicles (#511)
A vehicle is an entity with a `Transform`, a rigid body that rotates and a list of wheels. `mge_physics_world_step` drives it:

```c
mge_vehicle_desc desc;
mge_vehicle_desc_default(&desc);
desc.top_speed = 50.0f;
mge_vehicle_wheel wheels[4];
mge_vehicle_car_wheels(1.6f, 2.6f, -0.1f, 0.35f, MGE_DRIVE_REAR, wheels); /* Track, wheelbase, height, radius */
mge_vehicle_set(app, car, &desc, wheels, 4);

mge_vehicle_set_input(app, car, throttle, brake, steer, handbrake); /* In on_fixed_update */
```

| Function | Description |
| :--- | :--- |
| `mge_vehicle_{desc,wheel}_default`, `mge_vehicle_car_wheels` | Defaults, and the four wheels of a car. |
| `mge_vehicle_{set,has,remove}` | `wheels = NULL` keeps the ones it has, to change the rest while it drives. |
| `mge_vehicle_set_input(app, entity, throttle, brake, steer, handbrake)` | Stays until the next call. |
| `mge_vehicle_set_grip(app, entity, wheel, grip)` | What it drives on: 1.2 asphalt, 0.6 grass, 0.15 ice. `wheel = -1` for all. |
| `mge_vehicle_get_state`, `mge_vehicle_get_wheel` | Speed and wheels on the ground; where to draw a wheel, how much it slides, what it is on. |
| `mge_chase_camera_{create,destroy,update,snap,set_look_back,position,view,fov,apply}` | A camera that follows it from behind (`mge_chase_config`). It doesn't look for walls. |
| `mge_rigid_body_add_force(app, entity, force, point)` | For the next step only; any rigid body. |
| `mge_physics_world_raycast(world, app, voxels, origin, direction, max, ignore, &hit)` | The first body or block. |

### Ropes and cloths (#512)
A soft body is a grid of particles in world space, one row for a rope, on an entity that needs nothing else.
`mge_physics_world_step` moves it:

```c
mge_soft_body_set_cloth(app, flag, corner, right, down, 25, 17, NULL); /* Columns, rows; NULL = defaults */
for (uint32_t row = 0; row < 17; ++row) mge_soft_body_pin(app, flag, row * 25, MGE_NULL_ENTITY); /* To the world */
mge_physics_world_set_wind(world, wind);

mge_mesh* sheet = mge_mesh_create_dynamic(app);
mge_soft_body_update_mesh(app, flag, sheet, mge_time_alpha(app), NULL); /* Each frame, then */
mge_renderer_draw_mesh(app, sheet, identity, color);
```

| Function | Description |
| :--- | :--- |
| `mge_soft_body_set_rope(app, entity, from, to, particles, length, desc)` | `length` 0 = straight between its ends; longer hangs down. |
| `mge_soft_body_set_cloth(app, entity, corner, right, down, columns, rows, desc)` | A rectangle. |
| `mge_soft_body_{desc_default,set_desc,has,remove}` | Radius, mass, friction, damping, drag, stretch, shear, stiffness. |
| `mge_soft_body_{pin,unpin}` | Particle `row * columns + column`, to the world or to an entity with a Transform. |
| `mge_soft_body_{shift,wake}` | Teleports it; wakes it after a change that it can't see. |
| `mge_soft_body_{get_state,positions}` | Its size, pins and sleep; where its particles are. |
| `mge_soft_body_update_mesh`, `mge_soft_mesh_options_default` | Its shape as a mesh; sides and smoothing of a rope, color, UVs. |
| `mge_physics_world_set_wind`, `mge_physics_world_set_soft_substeps` | Air speed in m/s; more small steps for large ones. |

They collide with voxels, bodies and characters but don't push them.

### Attributes and modifiers (#513)
Health, strength, speed… as numbers with a name, and what changes them for a while or until it is taken off:

```c
mge_attribute strength;
mge_attribute_default(&strength); /* No limits */
strength.name = "strength";
strength.base = 10.0f;
mge_attributes_define(app, hero, &strength);

mge_modifier potion;
mge_modifier_default(&potion);
potion.attribute = "strength";
potion.op = MGE_MODIFIER_PERCENT;
potion.value = 0.2f;    /* +20 % */
potion.duration = 10.0f; /* Seconds. 0 = until it is removed */
potion.source = "potion";
mge_attributes_add_modifier(app, hero, &potion);
float now = mge_attributes_value(app, hero, "strength", 0.0f); /* 12 */
```

A value is (base + every `ADD`) × (1 + every `PERCENT`) × each `MULTIPLY`. An `OVERRIDE` replaces it, and the limits come last.

| Function | Description |
| :--- | :--- |
| `mge_attributes_{define,remove,count,get}` | The attributes of an entity. `max_from` names another one whose value is also a maximum. |
| `mge_attributes_{value,base}(app, entity, name, missing)` | With the modifiers, or without them. |
| `mge_attributes_{set_base,change}` | `change` is for damage and healing, and tells how much there was room for. |
| `mge_attributes_{add_modifier,remove_modifier,update_modifier}` | One of them, by its id. |
| `mge_attributes_remove_modifiers(app, entity, source)` | All that come from a sword, a potion… |
| `mge_attributes_{modifier_count,get_modifier}` | Those that an entity has, with the time left. |
| `mge_attributes_on_change(app, fn, user_data)` | `fn(entity, attribute, before, after, user_data)` after `on_update` for each value that changed. |

The app takes time off the modifiers in each fixed step, before `on_fixed_update`. Scenes save all of it.

### Abilities and effects (#514)
What they cost and do is JSON (`"format": "mge-abilities"`, see [the module](../src/mge/gameplay/README.md) and `mge validate`):

```c
mge_abilities_load(app, "spells.abilities.json");
mge_ability_grant(app, hero, "fireball");
if (mge_ability_cast(app, hero, "fireball", enemy) == MGE_ABILITY_COOLDOWN) { /* Not yet */ }
mge_effect_apply(app, enemy, "burning", hero); /* Without an ability: a trap, a projectile */
bool burning = mge_tag_has(app, enemy, "status.burning");
```

| Function | Description |
| :--- | :--- |
| `mge_abilities_load(app, path)` | The file. Loading it again changes the effects that are on, too. With mistakes, nothing changes (`mge_last_error`). |
| `mge_abilities_add(app, json)` | From a string, on top of the file. |
| `mge_ability_{grant,revoke,count,name}` | What an entity can use. |
| `mge_ability_{cast,can_cast}` | `MGE_ABILITY_OK`, or why not. `cast` starts the cast time if there is one. |
| `mge_ability_{casting,cancel}` | What it is casting, with the time in all and left; stopping costs nothing. |
| `mge_ability_get_status` | Charges and the seconds until the next one, for a HUD. |
| `mge_effect_{apply,remove,remove_tagged,remove_id}` | Puts an effect on an entity, or ends some. |
| `mge_effect_{count,get}` | Those that are on, with stacks and time left. |
| `mge_tag_{add,remove,has}` | An entity's own tags; `has` also looks at those of its effects. |
| `mge_abilities_on_event(app, fn, user_data)` | `fn(event, user_data)` after `on_update`: casts that start, end or stop, effects that start, come again or end. |

The app makes time go by for them in each fixed step, before `on_fixed_update`.

### Items and inventories (#515)
What items are is JSON (`"format": "mge-items"`, see [the module](../src/mge/gameplay/README.md) and `mge validate`):

```c
mge_items_load(app, "game.items.json");
mge_inventory_add_slots(app, hero, 20, NULL);
mge_inventory_add_equipment(app, hero, "hand", "weapon");
mge_inventory_give(app, hero, "potion", 3);
mge_inventory_equip(app, hero, slot);                                /* Its modifiers are on while it is there */
mge_inventory_use(app, hero, slot, MGE_NULL_ENTITY);                 /* Its effects, on itself */
mge_inventory_move(app, chest, 0, hero, 5, MGE_ALL_ITEMS);           /* What a drag & drop does */
```

| Function | Description |
| :--- | :--- |
| `mge_items_load(app, path)`, `mge_items_add(app, json)` | The file, and more on top of it. With mistakes, nothing changes (`mge_last_error`). |
| `mge_item_get_info` | Title, description, stack, weight, and the game's own `data` as JSON. |
| `mge_inventory_{add_slots,add_equipment}` | Give the entity an inventory if it has none. They return the place of the (first) new slot. |
| `mge_inventory_{slot_count,get_slot,find}` | What is in each slot, and where an equipment slot is. |
| `mge_inventory_{count,room,weight}` | How many it has of an item, or could be given; and what everything weighs. |
| `mge_inventory_{give,take,discard,move}` | They return how many it was. |
| `mge_inventory_give_instance` | One that isn't like the others, with an entity of the game's for its durability and so on. |
| `mge_inventory_{split,equip,unequip}` | They return the slot it went to, or -1. |
| `mge_inventory_{use,sort}` | Puts the effects of an item on somebody; joins stacks and puts them in order. |
| `mge_items_on_event(app, fn, user_data)` | `fn(event, user_data)` after `on_update`: added, removed, equipped, unequipped, used. |

There is no inventory screen in C: `ui::InventoryUi` needs the drag & drop of the C++ toolkit, which `mge_ui_*` doesn't have.

### Quests (#516)
What quests there are is JSON (`"format": "mge-quests"`, see [the module](../src/mge/gameplay/README.md) and `mge validate`):

```c
mge_quests_load(app, "game.quests.json");
mge_quest_start(app, "wolves");
mge_quests_report(app, "killed", "wolf", 1);           /* Something happened */
mge_quests_set_bool(app, "shepherd_dead", true);       /* How something is */
mge_quest_complete(app, "wolves", "revenge");          /* What only the game knows */
```

| Function | Description |
| :--- | :--- |
| `mge_quests_load(app, path)`, `mge_quests_add(app, json)` | The file, and more on top of it. With mistakes, nothing changes (`mge_last_error`). |
| `mge_quest_{can_start,start,reset}` | `false` if it can't. |
| `mge_quest_{complete,fail}(app, quest, objective)` | An active one, or `false`. `NULL` = the whole quest. |
| `mge_quests_report(app, event, subject, times)` | Returns how many objectives counted it. |
| `mge_quests_{set,get}_{number,bool,string}` | The variables that `when` and `failWhen` look at. |
| `mge_quest_get_state(app, quest, objective)` | Inactive, active, done, failed or skipped. |
| `mge_quests_{count,name}`, `mge_quest_{get_info,get_objective}` | For a list on screen: what has started, titles, counts, the time left and the game's own `data`. |
| `mge_quests_{save,restore}` | As JSON. |
| `mge_quests_{share_with_dialogue,run_command}` | `<<quest start wolves>>` and `$quest_wolves` in the script of an `mge_dialogue`. |
| `mge_quests_on_event(app, fn, user_data)` | `fn(event, user_data)` after `on_update`: started, progress, done, failed, skipped. |

### Strategy toolkit (#517)
Fog of war, choosing units on the screen, and orders for groups. See [the module](../src/mge/gameplay/README.md#strategy-games).
The handles don't belong to an app: destroy them when they aren't needed any more.

```c
mge_grid_mapping mapping = {-32.0f, -32.0f, 0.5f};     /* Origin x, z, and the size of a cell */
mge_group_orders* orders = mge_group_orders_create(128, 128, costs, &mapping);
mge_selection* selection = mge_selection_create(0);    /* Of team 0 */

mge_screen_view view;
mge_screen_view_get(app, &view);
mge_selection_box(selection, app, &view, corner, mouse, MGE_SELECT_REPLACE);
int32_t count = mge_selection_entities(selection, app, units, 64);
float target[3];
if (mge_screen_view_ground(&view, mouse, 0.0f, target)) {
    mge_group_orders_move(orders, app, units, (size_t)(count < 64 ? count : 64), target, NULL);
}
mge_group_orders_step(orders, app, dt);                /* In on_fixed_update */
```

| Function | Description |
| :--- | :--- |
| `mge_fog_{create,destroy}`, `mge_fog_{set_height,share_sight}` | A map of cells. `MGE_FOG_WALL`: nobody sees over it. |
| `mge_fog_viewer_set(app, entity, viewer)`, `mge_fog_update(fog, app, mapping)` | Entities that see. `mge_fog_{look,forget}`: viewers of the game's own. |
| `mge_fog_get_state(fog, x, y, team)` | Hidden, explored or visible. `mge_fog_{explore,explore_all,save,load}`. |
| `mge_fog_{update_picture,pixels}` | As RGBA pixels with an alpha that fades, to draw over the map. |
| `mge_selectable_{set,get}` | Radius, team, kind, priority. |
| `mge_screen_view_{get,project,ground,entity_at}` | From the world to the screen and back. |
| `mge_selection_{create,destroy,click,box,kind_at,set,entities,store,recall}` | What a player has chosen, and groups 0 to 9. |
| `mge_nav_agent_{default,set,get}` | How a unit moves. |
| `mge_group_orders_{create,destroy,set_cost,move,stop,step}`, `mge_formation_offsets` | Walks units around obstacles to their places in a formation. |
| `mge_unit_{moves,set_hold}` | Where it still has to go; makes it stand still. |

### 2D rigid bodies (#510)
Boxes, circles, capsules and convex polygons in the xy plane, y down, that roll, stack and hang from joints. Angles are around z,
clockwise on screen:

```c
mge_physics2d_world* physics = mge_physics2d_world_create(NULL); /* NULL = gravity (0, 35) */
mge_physics2d_world_set_tiles(physics, tiles, width, height, tile_size); /* mge_tile2d values, rows from the top */

mge_body2d_desc ball;
mge_body2d_desc_default(&ball, MGE_SHAPE2D_CIRCLE); /* Also BOX, CAPSULE, POLYGON (corners) */
ball.radius = 0.5f;
mge_body2d_set_desc(app, entity, &ball);

mge_physics2d_world_step(physics, app, fixed_dt);
```

| Function | Description |
| :--- | :--- |
| `mge_body2d_{desc_default,set_desc,get_desc,remove}` | The collider and the body together. `is_trigger`, `one_way` (platforms), `layer` and `mask`; `mass = 0` for what only the game moves; `rotates = false` keeps it straight. |
| `mge_body2d_{set_velocity,apply_impulse,wake}` | As in 3D. The point of an impulse is in world space. |
| `mge_physics2d_world_{create,destroy,step}` | Steps every 2D body of the app. |
| `mge_physics2d_world_set_tiles(world, tiles, w, h, tile_size)` | Solid ground, one-way platforms and slopes. NULL removes it. |
| `mge_physics2d_world_set_{unit,substeps,sleep}` | `unit`: size of a common body, 32 or so if the world is in pixels. |
| `mge_physics2d_world_raycast(world, origin, direction, max, mask, &hit)` | The nearest shape, or tile (`hit.entity` is `MGE_NULL_ENTITY`). |
| `mge_physics2d_world_trigger_events(world, out, capacity)` | What entered or left a trigger in the last step; returns how many. |
| `mge_joint2d_{desc_default,add,remove,exists,set_motor,angle}` | `MGE_JOINT2D_WELD`, `REVOLUTE` (limits, motor) and `DISTANCE` (rod, rope, spring). |
| `mge_physics2d_world_broken_joints(world, out, capacity)` | Those whose `break_force` was exceeded in the last step. |

### Jolt physics, networking and large worlds (#382)
**Jolt** is optional: `mge_jolt_available()` is true only in in-tree builds with `-DMGE_WITH_JOLT=ON` (Jolt is not part of the
installed package). Otherwise every `mge_jolt_*` call returns `MGE_ERROR_UNSUPPORTED` / `NULL` / `MGE_JOLT_INVALID`.
Bodies and joints are `uint32_t` ids; positions are `float[3]`, rotations `float[4]` quaternions (x, y, z, w).

| Function | Description |
| :--- | :--- |
| `mge_jolt_world_create(gravity)` / `_destroy` / `_step(world, dt)` / `_body_count` | A deterministic single-threaded world (`gravity` NULL = -9.81 on Y). |
| `mge_jolt_body_desc_default(&d)` → `mge_jolt_body_add(world, &d, pos, rot)` / `_remove` | Box, sphere, capsule or cylinder; static, kinematic or dynamic. |
| `mge_jolt_body_get/set_transform`, `_get/set_velocity`, `_add_impulse`, `_add_force` | Body state (set_transform teleports). |
| `mge_jolt_joint_desc_default(&d, type)` → `mge_jolt_joint_add(world, a, b, &d)` | Fixed, hinge, slider, ball or distance joint; `b = MGE_JOLT_INVALID` = the world; `break_force`. |
| `mge_jolt_joint_position` / `_is_broken` / `_remove` | Hinge angle or slider offset; true once a breakable joint broke. |
| `mge_jolt_raycast(world, origin, dir, max, &hit)` | Closest body along a ray. |
| `mge_jolt_component_set(app, e, &d)` + `mge_jolt_world_step_app(world, app, dt)` | ECS bodies: created on the next step and synced to the entity's Transform. |

**Networking** (headless, polled with explicit time in seconds): transports are a UDP socket (`mge_net_udp_open(port)`, 0 = any)
or a deterministic in-memory simulator (`mge_net_simulator_create(seed)` → `_endpoint(sim, port)`, `_set_conditions` for
latency/jitter/loss/duplicates, `_advance(sim, dt)`, `_now`). Destroy sessions before their transports, and transports
before their simulator.

| Function | Description |
| :--- | :--- |
| `mge_net_server_create(transport, &config)` / `_update(now)` / `_poll(&event)` | Accepts clients; `poll` hands out connect, disconnect and message events (message data valid until the next poll). |
| `mge_net_server_send(client, channel, data, size)` / `_broadcast` / `_kick` / `_client_count` | Reliable ordered or unreliable messages (≤ 1024 bytes). |
| `mge_net_client_create(transport, &config)` / `_connect(addr, now)` / `_update` / `_poll` / `_send` | `addr` is `"a.b.c.d:port"` or `"localhost:port"`. |
| `mge_net_client_get_state` / `_get_id` / `_rtt_ms` / `_disconnect` | Session state and stats. |
| `mge_replication_server_create(app, server, components, count)` | Replicates reflected components (NULL = `Transform`) of `replicate`d entities. |
| `mge_replication_server_replicate(r, e, owner)` / `_set_input(r, fn, user)` / `_update(r, now, dt)` | `owner` controls the entity through its inputs; `update` also updates the session (don't call `mge_net_server_update`). |
| `mge_replication_client_create(app, client, components, count)` / `_update(r, now, dt, input, size)` | Sends this step's input, applies snapshots, predicts the owned entity with the same input function. |
| `mge_replication_client_interpolate(r, now)` / `_owned_entity` / `_entity_count` | Interpolates remote entities before drawing. |

**Large worlds**: the world position is `origin (double) + local (float)`.

| Function | Description |
| :--- | :--- |
| `mge_floating_origin_create(threshold, granularity)` / `_destroy` | |
| `mge_floating_origin_update(origin, app, focus, out_shift)` | Rebases the app's root Transforms when `focus` passes the threshold (true + the shift to apply to your own positions). `app` may be NULL. |
| `mge_floating_origin_get` / `_to_world` / `_to_local` / `_rebase_count` | Double-precision origin and conversions. |
| `mge_partition_settings_default(&s)` → `mge_cell_streamer_create(app, origin, &s, loader, user)` | `loader(x, y, z, user)` returns a cell's mge-scene JSON (positions relative to the cell corner) or NULL; it runs on the main thread. |
| `mge_cell_streamer_update(s, focus)` / `_flush(s, focus)` | Unload distant cells and load near ones (shown on the next update) / load everything wanted now. |
| `mge_cell_streamer_resident_count` / `_entity_count` / `_cell_entities(s, x, y, z)` | Stats; -1 for a cell that isn't resident. |

Replication servers and clients and cell streamers belong to their app: when it shuts down they become inert (calls do
nothing), and destroying them afterwards is still safe.

---

## 5. Using `mge_c` from Other Languages (Zig & Odin)

Any language with a C FFI can link against `mge_c` as a shared library (`-DMGE_BUILD_C_SHARED=ON`),
which bundles the C++ engine modules behind the pure C99 ABI in `<mge/c/mge_c.h>`:

```bash
cmake --preset dev -DMGE_BUILD_C_SHARED=ON
cmake --build --preset dev --target mge_c_shared
```

This repository includes working examples for both **Zig** and **Odin**:

- **Zig** ([`examples/zig/`](../examples/zig/README.md)): imports `<mge/c/mge_c.h>` directly with `@cImport` and builds via `zig build run`.
- **Odin** ([`examples/odin/`](../examples/odin/README.md)): provides foreign bindings in `examples/odin/mge/mge_c.odin` and builds via `odin build`.

To build `libmge_c` and smoke-test both examples in one step (skips any toolchain not installed unless `--require-zig` / `--require-odin` is passed):

```bash
scripts/check-c-api-examples.sh
```

---

## 6. Bindings Parity Report

New C API functions must reach every binding, and nothing else tracks which
ones are missing. `scripts/bindings-parity.py` (standard library only)
compares the `MGE_C_API` declarations in `src/mge/c/mge_c.h` with what each
binding uses and prints a Markdown table (function × binding, ✅/❌) plus a
coverage summary:

```bash
python3 scripts/bindings-parity.py
python3 scripts/bindings-parity.py --json | python3 -m json.tool
```

How each binding is checked:

- **Rust:** names referenced in `bindings/rust/mge/src/*.rs`.
- **C#:** `EntryPoint = "mge_..."` values in `bindings/csharp/Mge/*.cs`.
- **Python:** methods listed in `bindings/python/mge/_mge.pyi`, mapped from
  the C names with the explicit `PYTHON_MAP` table in the script, because the
  Python binding wraps the engine with idiomatic method names (for example
  `mge_app_run` → `Application.run`, `mge_input_set_cursor_lock` →
  `Input.set_relative_mouse`). The generic `World.add`/`get`/`has`/`remove`
  API covers every component type (`Transform`, `Camera`,
  `CharacterController`, `RigidBody`, runtime-registered components).
  Creating/destroying a `BlockRegistry` or `VoxelWorld` is the class
  constructor / garbage collection in Python, so there is no `destroy`
  method to map.

The report exits 0 unless `--fail-under <percent>` is given and a binding's
coverage drops below the threshold; `--binding <name>` (repeatable) limits that
check to some bindings. `scripts/bindings-parity-ignore.txt` lists functions
that are intentionally C-only (C-level version queries and log functions)
and excludes them from the table and the coverage numbers.

CI runs the report in the `lint` job with `--fail-under 100`: Rust, C# and
Python cover the whole C API, so a new C function must reach all three in the
same PR (Python: also its line in `PYTHON_MAP`).
