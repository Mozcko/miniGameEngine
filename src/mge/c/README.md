# mge_c: C API for miniGameEngine

The `mge_c` module exposes a stable, C99-compliant interface to `miniGameEngine` for plain C games and foreign language bindings (ADR 0006).

For the complete API reference, architecture rules, and guides, see [docs/C_API.md](../../../docs/C_API.md).

## Source Structure

| File | Purpose |
| :--- | :--- |
| `mge_c.h` | Pure C99 public header defining the stable ABI, opaque handles, and function signatures. |
| `mge_c_internal.h` | Internal C++ translation definitions, bridging `mge_app` to `Application`, `World`, and engine modules. |
| `App.cpp` | Application lifecycle, configuration, time queries, and error handling (`mge_app_run`, `mge_last_error`). |
| `Errors.cpp` | Thread-local error string storage and retrieval. |
| `Input.cpp` | Action and axis bindings, key queries, mouse delta, and test key injection. |
| `Ecs.cpp` | Entity lifecycle, built-in components (Transform, Camera, CharacterController, RigidBody), runtime component registration, and systems. |
| `Render.cpp` | Procedural meshes, GPU mesh uploads, drawing, lighting, camera matrices, sky day/night, and 2D UI drawing. |
| `RenderSetup.cpp` | Post-processing, lights, shadows, sky and asset loads (#381). |
| `Views.cpp` | Views and render textures (#528), and the end of a frame's 3D side: draws the recorded scene from every view. |
| `Audio.cpp` | Procedural sfxr sound synthesis, WAV loading, playback, music songs, buses, and volume controls. |
| `VoxelPhysics.cpp` | Block registration, voxel world management with C callbacks, and raycasting. |
| `Abilities.cpp` | Abilities, effects, tags and their events (#514). |
| `Acting.cpp` | Overlays, gestures, faces, mouths, attention and springs of characters (#541–#550). |
| `Staging.cpp` | Characters that go to their marks (#546). |
| `CameraMotion.cpp` | Splines, and cameras in the hand or shaken (#547). |
| `InputGlyph.cpp` | The control of an action, as a word or a picture (#548). |
| `Items.cpp` | Items, inventories, equipment and their events (#515). |
| `Nav.cpp` | Navmeshes, grid paths, flow fields (#380), large grids and volumes for flying (#518). |
| `Strategy.cpp` | Fog of war, selection on the screen, and group orders (#517). |
| `Quests.cpp` | Quests, their variables and events, and their commands in dialogues (#516). |
| `Attributes.cpp` | Attributes, modifiers and their changes (#513). |
| `Terrain.cpp` | Terrain: heights, layers, drawing and collision (#525). |
| `Water.cpp` | Water, reflection probes and reflections of what is in view (#526). |
| `VolumetricFog.cpp` | Volumetric fog (#527). |
| `Lighting2D.cpp` | Sprites, 2D lights and their shadows, normal maps (#529). |
| `Rigs.cpp` | 2D characters on skeletons (#534). |
| `CrashReports.cpp` | Crash reports, the folder of the player (#539). |
| `Services.cpp` | Platform services (#538). |
| `Replays.cpp` | Records and plays the input (#537). |
| `Touch.cpp` | Fingers, gestures and controls on the screen (#536). |
| `Accessibility.cpp` | Colour vision, contrast and subtitles (#535). |
| `Fonts.cpp` | Fonts, and outlines and shadows of texts (#533). |
| `Videos.cpp` | Video files (#532); without `mge_video`, `mge_video_open` fails. |
| `Physics.cpp`, `Physics2D.cpp`, `Vehicles.cpp`, `SoftBodies.cpp` | Rigid bodies, joints and rays (#507, #509), 2D bodies (#510), vehicles (#511), ropes and cloths (#512). |

## Quick Start

```cmake
# In your CMakeLists.txt
find_package(mge 1.0 REQUIRED)

mge_add_c_game(my_c_game
    SOURCES Main.c
    SMOKE_FRAMES 60
)
```

```c
// In Main.c
#include <mge/c/mge_c.h>

static bool on_init(mge_app* app, void* user_data) {
    mge_log_info("Game", "Running in pure C!");
    return true;
}

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    mge_app_config config = {
        .struct_size = sizeof(mge_app_config),
        .title = "C Game",
        .width = 800,
        .height = 600
    };
    mge_app_callbacks callbacks = {
        .struct_size = sizeof(mge_app_callbacks),
        .on_init = on_init
    };
    return (int)mge_app_run(&config, &callbacks);
}
```
