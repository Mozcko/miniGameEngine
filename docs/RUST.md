# Rust

`bindings/rust` holds two crates, both on the engine's stable C API (`mge_c`, ADR 0006):

| Crate | What |
|---|---|
| `mge-sys` | Raw FFI. `bindgen` generates it from `src/mge/c/mge_c.h` at build time, and it links the shared `mge_c` library. |
| `mge` | The safe API, so user code needs no `unsafe`:<br>• `run(&Config, impl Game)`, with trait callbacks `init`, `fixed_update`, `update`, `render` and `shutdown`.<br>• `App` methods for input (actions, axes, mouse delta, cursor lock, gamepads: buttons, axes, sticks, rumble, gamepad bindings, last device, test injection), entities, `Transform`, typed runtime components, scenes, rendering (`set_lighting`, sky time of day), 2D text, rects, outlines and lines, and audio (sounds, songs, master/SFX/music volume, mute).<br>• `Mesh::cube/sphere/plane/cylinder`.<br>• glTF models (#383): `Model::load/load_memory`, clips, `instantiate`, `App::find_node`; animation players (`play_animation`, `stop_animation`, `animation_time`) and `AnimatorController` (parameters, states, events, transitions, conditions) with `App::attach_animator`, parameter setters, current state and events.<br>• Rendering setup (#383): `Texture` (`load`, `load_async`, `from_rgba`, `state`, `size`), `App::draw_textured` / `image`, `PostSettings` (+ `modern()`) with `set_post` and `reset_history` (#523), `PointLight` / `SpotLight` components, `ShadowSettings` with `set_shadows`, `set_gpu_driven` (#521), decals (#524: `set_decal_material`, `place_decal`, `set_decal`, `DecalMaterial`, `Decal`), terrain (#525: `terrain::Terrain`, `Rule`, `Layer`), water and reflections (#526: `draw_water`, `water::Water`, `ReflectionProbe`, `ScreenReflections`), volumetric fog (#527: `set_volumetric_fog`, `fog::VolumetricFog`), 2D lights (#529: `lighting2d::Lighting2D`, `set_lighting_2d`, `sprite`), crash reports (#539: `crash::install`, panics too), replays (#537: `replay::record`, `play`, `value`), fingers and gestures (#536: `touch::touches`, `gestures`, `stick`, `button`), subtitles and colour vision (#535: `accessibility::say`, `set_color_vision`), sky (`set_sky_enabled`, `time_of_day`, `set_day_length`, `set_sky_auto_lighting`, `lighting`), asset packs and load progress.<br>• Dialogue (#383): `Localization` (`load_csv`, `set_language`, `tr`, `tr_plural`) and `Dialogue` (Yarn subset: `advance` → `DialogueStep`, lines, options, commands, variables, visits, `save`/`restore`, borrowed localization).<br>• UI toolkit (#383): `ui_begin`/`ui_end`, panels (positioned or `UiAnchor`), rows, columns, spacers, labels, buttons, toggles, sliders, text fields, progress bars, back/mouse/text-input queries.<br>• Cameras and effects (#383): `Camera` component (`set_camera_component`…), `ParticleEmitter` (presets or `ParticleParams`, attach, burst, play/stop, alive/finished), `ThirdPersonCamera` (+ `ThirdPersonConfig`, `apply`) and `Camera2D` (follow deadzone, bounds, shake, world ↔ screen).<br>• Basics (#383): time (`fixed_delta`, `alpha`, `elapsed`, `frame_count`, `set_time_scale`), `action_released`, `inject_key`, `CharacterController` / `RigidBody` components, `has/remove_transform`, `Mesh::upload`, `Ease::apply`, `Sound::custom(SfxParams)` / `load_wav` / `rms`, and `BlockRegistry` + `VoxelWorld` (closure generator, edits, raycasts).<br>• Rigid bodies that rotate (`mge::physics`, #507): `PhysicsWorld::step`, `BodyDesc::cuboid/sphere/capsule/static_mesh`, `CollisionMesh`, `set_body`, `body`, `set_velocity`, `apply_impulse`; joints (#509): `JointDesc::new(JointType)`, `add_joint`, `set_motor`, `joint_position`, `broken_joints`.<br>• 2D rigid bodies (`mge::physics2d`, #510): `PhysicsWorld2D` (`set_tiles`, `step`, `raycast`, `trigger_events`, joints), `BodyDesc2D::new(Shape2D)`, `set_body`, `apply_impulse`, `JointDesc2D`.<br>• Vehicles (`mge::vehicle`, #511): `set_vehicle`, `car_wheels`, `set_input`, `set_grip`, `state`, `wheel`, `VehicleDesc`, `Wheel`, `ChaseCamera`; `physics::add_force` and `PhysicsWorld::raycast`.<br>• Ropes and cloths (`mge::soft_body`, #512): `set_rope`, `set_cloth`, `pin`, `positions`, `SoftBodyDesc`, `update_mesh` into a `Mesh::dynamic`; `PhysicsWorld::set_wind`.<br>• Attributes and modifiers (`mge::attributes`, #513): `define`, `value`, `change`, `add_modifier`, `remove_modifiers`, `on_change`.<br>• Abilities and effects (`mge::abilities`, #514): `load`, `add`, `grant`, `cast`, `cancel`, `status`, `apply`, `remove`, `effects`, `has_tag`, `on_event`.<br>• Items and inventories (`mge::items`, #515): `load`, `add`, `info`, `add_slots`, `add_equipment`, `slots`, `give`, `take`, `transfer`, `split`, `equip`, `use_item`, `sort`, `weight`, `on_event`.<br>• Quests (`mge::quests`, #516): `load`, `add`, `start`, `report`, `set`, `complete`, `fail`, `state`, `quest`, `save`, `restore`, `run_command`, `on_event`.<br>• Strategy (`mge::strategy`, #517): `FogOfWar`, `FogViewer`, `ScreenView`, `Selection`, `Selectable`, `GroupOrders`, `MoveOptions`, `NavAgent`.<br>• Navigation (#383): `NavMesh` (`build`, `find_path` → `NavPath`, `raycast`, `find_nearest`, `add_link`), `grid_find_path`, `FlowField` (distance, next, direction, sample) with `NavQueryOptions` / `GridPathOptions`; large grids and flying (`mge::navigation`, #518): `GridHierarchy`, `NavVolume`.<br>• Split screen, minimaps and mirrors (`mge::views`, #528): `View`, `Texture::render`, `App::add_view`, `App::set_draw_layers`.<br>• Fonts, outlines and shadows (`mge::fonts`, #533): `Font`, `TextEffects`, `draw_text`, `set_ui_font`.<br>• 2D characters on skeletons (`mge::rigs`, #534): `Rig`, `RigPlayer`, `App::rig`.<br>• Characters that act (`mge::acting`, #541–#545): `App::actor(entity)` → `feel`, `gesture`, `speak`, `look_at`, `overlay_clip`…; `VisemeTrack`; `add_springs` and `joint` (#550); and go to their marks (`mge::staging`, #546): `StageSet`, `walk_to_mark`, `turn_to`…; `mge::camera_motion` (#547): `Spline`, `CameraNoise`, `shake`; which control to press (#548): `App::action_label`, `ui_action_glyph`, `ui_draw_action_glyph`<br>• Platform services (`mge::services`, #538): `Services`, `ServicesConfig`, `ServiceEvent`.<br>• Video files (`mge::video`, #532): `Video`, `VideoOptions`.<br>• RAII `Mesh` / `Sound`, `Result` errors, and small matrix helpers in `math`. |

## Build and run

You need:
- a Rust toolchain;
- libclang, for bindgen. Set `LIBCLANG_PATH` if it isn't found, e.g. `/usr/lib/llvm-18/lib`.

`libmge_c` can come from two places:

- **Built by cargo.** `mge-sys/build.rs` configures and builds the engine with CMake from this repository. This needs a C++17 compiler, CMake, and the engine's dependencies (SDL3 development packages, see `docs/BUILDING.md`).
- **Prebuilt.** Point `MGE_C_LIB_DIR` at a directory containing `libmge_c`:

  ```bash
  cmake --preset release -DMGE_BUILD_C_SHARED=ON -DMGE_PIC=ON
  ```

  ```bash
  cmake --build --preset release --target mge_c_shared
  ```

  ```bash
  export MGE_C_LIB_DIR=$PWD/build-release/src/mge/c
  ```

Then:

```bash
cd bindings/rust
```

```bash
cargo run --example hello
```

```bash
cargo test
```

`hello` opens a window with a spinning cube and text. Space plays a coin sound and Esc quits; `MGE_MAX_FRAMES=n` stops it after n frames. The tests run headless.

## Rules

- **Main thread only.** `App` and every handle are `!Send`, and the app must run on the thread that calls `mge::run`. The engine keeps per-process state, so run one app at a time; the tests share a mutex for this.
- **Callbacks must not unwind into C.** A panic inside a callback stops the app; `mge::run` re-panics once the engine has shut down cleanly.
- **Drop GPU and audio resources in `Game::shutdown`.** After the app ends they are inert, so dropping them is still safe, but the engine warns.
- **Tween and event closures live until they end, are cancelled or unsubscribed, or the app shuts down.** A `Sequence` owns its step closures; dropping it stops the sequence first.
- **Networking borrows encode the destruction order** (`mge::net`): a `NetSimulator` outlives its transports, a transport its `NetServer`/`NetClient`, a session its replication.
- **Components are plain data.** Use `#[derive(Clone, Copy)] #[repr(C)]` structs. `component` returns a copy; `update_component` gives a temporary `&mut`.

## CI

The `rust` job builds `mge_c` as a shared library and runs:
- `cargo build`;
- `cargo test`;
- `cargo clippy -D warnings`;
- `cargo fmt --check`;
- the `hello` example for 60 frames offscreen.
