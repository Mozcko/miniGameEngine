# Changelog

All notable changes to miniGameEngine will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Fixed
- Buffers rewritten every frame (instances, joints, particles, 2D) keep their staging memory: `updateBuffer` allocated and
  freed GPU memory on every call (#641).

## [2.1.1] - 2026-12-29

### Fixed
- SSAO drew thin stripes on flat walls seen at a slant (#637).
- `GpuModule::setVsync` during a frame crashed: the new mode now waits for the end of the frame (#639).
- Warnings of GCC 16 in Release builds (#635).

## [2.1.0] - 2026-12-27

The end of M14 (#341), whose C API, bindings and asset tools were in 1.6.0:
- **Phones:** `mge android` makes an app of a game, with a gamepad on the screen; there are builds for iOS, too.
- **WebAssembly:** the headless part of the engine, for simulation and tests.

### Added
- WebAssembly for the headless part of the engine: presets `wasm` and `wasm-threads`, tests in Node.js (a CI job that only warns), and
  `run.html` to try a program in a browser. `JobSystem` works without workers, which any platform can ask for with
  `JobSystem::kNoThreads`. Graphics wait for SDL 3.6: [ADR 0016](docs/adr/0016-webassembly.md) (#386).
- Games on phones: `mge android` writes a Gradle project that makes an Android app of a game, and CMake with Xcode, an iOS one
  (which compiles, but hasn't run on a phone yet). Assets are read from inside of the app, the log goes to logcat, and GPUs without depth clamping,
  anisotropic filtering or indirect instances work, too. `ui::TouchGamepad` draws a gamepad on the screen that the actions
  of a game take for a real one (the sandbox and the 3D template have it); `PlatformModule::safeArea`, `setBackgroundCallback` and
  `setTouchMovesMouse`; `setAssetSource`. [docs/MOBILE.md](docs/MOBILE.md) (#387).
  Its downloads are tried again when the server refuses for a moment.

## [2.0.0] - 2026-12-27

All of M20 (#540): tools for interactive films, in the style of adventures that are told in episodes.
- **Cutscenes as data:** cameras, animation, voices, dialogues and events in a `*.cutscene.json`, which end the same whether they are played or skipped.
- **Characters that act:** lip sync, faces with emotions, gestures, eyes and heads that follow what matters, marks to walk to, and hair and clothes that move by themselves.
- **Cameras:** moving shots, automatic cuts in conversations, focus and handheld shake.
- **Play:** quick time events with accessibility settings, choices with a time limit that the game remembers, and a summary at the end of a chapter.
- **Example:** `examples/last_train`, a whole scene with three endings and no asset files.

This version closes the milestones M16 to M20 (1.6.0 to 2.0.0). **To update from 1.x:** write `find_package(mge 2.0)` where a game has
`find_package(mge 1.0)`, because the CMake package accepts versions of its own major only.

### Added
- Cutscenes as data: `mge_narrative` `Cutscene` (`*.cutscene.json`, checked by `mge validate`) with tracks for cameras,
  animation, transforms, morph targets, values, lines, sounds, dialogues and events, and `CutscenePlayer`, which waits at
  dialogues, goes on with the section that a choice names (`<<section x>>`), and ends the same when it is skipped, moved in
  time or played; core `AnimationOverlay`, clips and faces over the animator of a character. Example `examples/last_train`
  (#541).
- Gestures and additive animation: a layer of an `AnimatorController` can add its clip to those below (`LayerBlend::Additive`,
  `subtractPose`, `addPose`), and the core component `BodyGestures` plays short movements over whatever a character does: clips,
  or turns of joints from a `*.gestures.json`, with nods, shakes and shrugs for any skeleton (`GestureLibrary::basic`). Cutscenes
  have a track `gesture`; dialogues, the tag `#gesture:nod` and the command `<<gesture Ana nod>>`. `mge validate` checks
  `.gestures.json`. The overlay, gestures, faces and lip sync are also in C (`mge_overlay_*`, `mge_gesture_*`, `mge_face_*`,
  `mge_lip_sync_*`), Python, Rust and C# (#544).
- Characters that look at things: the core component `Attention` has targets with priorities (a hotspot, who speaks, what a
  dialogue or a cutscene says) and turns the eyes first, then the head, and the back a little, each joint up to its limit and
  over any animation. `Attention::forSkeleton` finds the joints; faces without joints for the eyes use morph targets
  (`FaceRig::look`). Characters of a dialogue look at whoever speaks (`narrative::DialogueStage`), with the tag `#look:door` and the
  command `<<look Ana door>>`; cutscenes have a track `look`. In C `mge_attention_*`, and in Python, Rust and C# (#545).
- Characters that go to their marks: the core component `Staging` makes them walk to a named mark of a `StageSet` (over its
  `NavMesh`, without sliding their feet), turn, and take a pose there, such as sitting down exactly on the bench, and leave it
  again. Marks come from code or from `MARK_<name>` nodes of a glTF file (`narrative::addConventionMarks`). Cutscenes have a track
  `stage`; dialogues, the commands `<<walk Ana door>>`, `<<turn Ana Ben>>`, `<<stand Ana>>`, `<<place Ben bench>>` and `<<wait>>`,
  and the tags `#walk:door`, `#turn:Ben` and `#stand`. In C `mge_stage_*` and `mge_staging_*`, and in Python, Rust and C# (#546).
- Cinematic cameras: shots of `ShotDirector` and of cutscenes move (dolly, truck, crane, orbit, a path, FOV), are held in
  somebody's hands, shake, look at people or are framed from where they are (`"frame": {"size": "over", "of": "Ana", "with":
  "Ben"}`, always on the same side of the line between them), and focus on them, with focus pulls (tracks `focus` and `shake`,
  commands `<<focus Ben 0.8>>` and `<<shake>>`). `DialogueCamera` cuts by itself to whoever speaks, over the shoulder of the other
  one; in a cutscene it is the shot `"speaker"`. `ShotLook.h` takes grade, focus and black bars to the screen. In the core,
  `Spline` (through points, by metres), `cameraNoise` and `cameraShake`, also in C (`mge_spline_*`, `mge_camera_noise_*`,
  `mge_camera_shake_apply`), Python, Rust and C# (#547).
- Hair, tails, ears and skirts that move by themselves: the core component `SpringBones` puts chains of joints on springs
  (stiffness, damping, gravity, air, wind) that go around spheres and capsules of the body, after the animation. They don't explode
  at any frame rate, and take about 3 µs per character. `jointPlace` says where a joint of a model is in the world, for what a hand
  holds. In C `mge_springs_*` and `mge_model_joint`, and in Python, Rust and C# (#550).
- Quick time events (#548): `narrative::QuickTime` plays presses, holds, mashing, directions (stick, D-pad, arrows) and sequences of
  them, with retries and strict ones. In a cutscene they are the `"qtes"` of the file and a track `qte`, with slow motion and a
  section for each result; in a dialogue, `<<qte dodge>>` and `$qte`. Options for the player: more time or no limit, fewer
  presses, hold instead of mash, press instead of hold, or automatic. `QteUi.h` draws them, also for the fingers.
- Choices that matter (#549): `<<choice tell_ana truth>>` in a dialogue records them in `narrative::ChoiceLog`, part of the saves
  (`ChapterState::choices`), and `<<remember Ana>>` shows "Ana will remember that.". Chapters list theirs (`"choices"` in
  `*.chapter.json`), and `ChoiceUi.h` draws the end of a chapter with what the other players chose (`ChoiceStats`). Older saves
  get them from their flags. `mge validate` finds choices that no chapter has.
- Which control to press (#548): `inputGlyph(actions, input, "Jump")` gives its name and shape on the device in use (keys, mouse,
  Xbox, PlayStation, Nintendo), and `ui.glyph(…)` draws it. In C `mge_input_action_label`, `mge_ui_action_glyph` and
  `mge_ui_draw_action_glyph`, also in Python, Rust and C#.
- `examples/last_train` is a whole scene of an interactive film: an intro, a conversation with lips, faces, gestures and looks, a
  choice against the clock, a quick time event with its two results, a notice of what Ana will remember, and the summary of the
  chapter; with a walkthrough in `docs/GUIDE.md`. Scripts give one choice a limit of time with `-> Say nothing. #timeout:7`
  (`DialogueBox::choiceTimeScale` for the options of the game) (#551).
- Faces that act: the core component `Face` blends emotions (`feel("angry", 0.8f)`: morph targets and turns of joints, from a
  `*.face.json` or for ARKit faces), blinks and moves its eyes a little by itself, always the same with the same seed. On each
  target, emotions go over the animation, the words of `LipSync` over emotions, and blinks over everything. Cutscenes have a
  track `emotion`; in dialogues, `narrative::DialogueStage` reads tags as `#emotion:angry:0.6` and the command `<<emotion>>`,
  and moves the mouths. `mge validate` checks `.face.json` (#543).
- Lip sync: `mge lipsync voice.ogg [--text …]` writes what the mouth does during a recorded voice (`*.visemes.json`; tracks of
  Rhubarb and Amazon Polly load too), and the core component `LipSync` plays it on the morph targets of a character (Oculus,
  ARKit or its own) or on a jaw joint, with coarticulation. Without a recording, `visemesFromText` goes by the letters, in
  English or Spanish; with only its loudness, `setLevel` opens the mouth. Cutscenes have a track `visemes`, and their actors say
  their lines by themselves. `mge_synth` has the analysis, `analyseSpeech`. JSON numbers are written with the digits that they
  need: 0.1 and not 0.10000000000000001 (#542).

## [1.9.0] - 2026-12-27

All of M19 (#531):
- **Content:** video files, fonts that are sharp at any size, and 2D characters on skeletons.
- **Accessibility and input:** subtitles, text scale, high contrast, color vision filters, and touch with gestures.
- **Platform:** achievements, statistics and cloud files (Steam or local), replays, and crash reports.

### Added
- Platform services: the new module `mge_services` has achievements (which can unlock by themselves when a statistic reaches a
  goal), leaderboards, cloud files, presence and overlay behind one interface. `createPlatformServices` gives those of Steam if the
  engine was built with `-DMGE_STEAMWORKS_SDK=<folder>` and Steam is running, and otherwise JSON files in a folder, with the same
  behaviour. In C with `mge_services_*`, also in Python, Rust and C# (#538).
- Crash reports: `installCrashReports({userDataPath("Studio", "Game") / "crashes", "Game 1.0"})`, or `MGE_CRASH_DIR=<folder>`
  for any game. When it dies (invalid memory, `abort()`, an exception that nobody caught, a stack overflow) or at the first
  `MGE_LOG_FATAL`, a text file has the reason, the stack, the last 64 log messages, the build, the graphics card and the notes
  of the game (`setCrashNote`). `mge crash <file>` adds functions and lines to the stack. Linux, macOS and Windows; in C with
  `mge_crash_reports_*`, also in Python, Rust and C# with their own exceptions (#539).
- Replays: `MGE_RECORD=<file>` records the input, the time of each frame and the seeds of any game, and `mge replay <file>`
  (or `MGE_REPLAY=<file>`) plays it again, offscreen and as fast as it goes, or with `--show` to watch it. A hash of the state
  tells the first frame where something else happened. For bugs that are hard to repeat (the file has everything up to a crash),
  tests of whole games and ghosts. `app.replay()`: `record`, `play`, `value("seed", now)`, `setStateHash`. In C with
  `mge_replay_*`, also in Python, Rust and C# (#537).
- Touch input: `input.touches()` with several fingers at once, `Gestures` (tap, double tap, long press, swipe, pinch and turn),
  and a stick and buttons for the thumbs in the UI toolkit (`touchStick`, `touchButton`). At the desk, `MGE_MOUSE_TOUCH=1` makes
  a finger of the mouse, and two with Ctrl. `lastUsedDevice()` can now be `InputDevice::Touch`. Replays record it. In C with
  `mge_input_touch_*`, `mge_gesture_*` and `mge_ui_touch_*`, also in Python, Rust and C# (#536).
- Accessibility: `ui::Subtitles` (who says what, for as long as the voice speaks or it takes to read, with sounds in brackets,
  from a dialogue or an `.srt`/`.vtt` file), a filter for or like the colour-blind over the whole image
  (`GpuModule::setColorVision`, `MGE_COLOR_VISION=deutan`), `Context::setTextScale`, `Style::highContrast()` and `contrastRatio`.
  `AudioModule::voiceStreamSeconds()` tells how long a voice line is. In C with `mge_subtitle_*`, `mge_set_color_vision` and
  `mge_ui_set_text_scale`, also in Python, Rust and C# (#535).
- Fonts that are sharp at any size, with outlines, soft shadows and glows: `mge font Title.ttf` makes an atlas of distances
  (MTSDF, with kerning; files of msdf-atlas-gen work, too), `loadFontAtlas("fonts/title.json")` reads it, and
  `Batch2D::text` takes `TextEffects` (also with the other fonts). For the whole UI, dialogues and subtitles:
  `Context::setFont` and `Style::textEffects`. `mge pack --compress-textures` leaves those atlases alone. In C with
  `mge_font_*`, `mge_ui_text_font` and `mge_ui_set_font`, also in Python, Rust and C# (#533).
- 2D characters on skeletons, drawn in DragonBones (a free editor with an open JSON format): `loadRig2D` reads bones, pictures,
  meshes that bend, skins and clips. `RigPlayer2D` (a component or a member) blends clips, plays others over them in layers, turns
  joints to a goal (a head that looks, feet on the ground), changes pieces and colours, and tells events; `drawRig2D` draws it in
  the same batch as sprites, with 2D lights. It reuses `Skeleton`, `AnimationClip` and `AnimatorController`. Example
  `examples/paper_stage`. In C with `mge_rig_*`, also in Python, Rust and C# (#534).
- Video files: the optional module `mge_video` (`-DMGE_VIDEO`, on by default; games that don't link it don't grow) plays
  MPEG-1 with MP2 sound. `VideoPlayer` decodes on the job system and follows its sound, which goes through the mixer;
  `VideoTexture` is its picture, for the UI, sprites or materials. New in `mge_synth`: `Mixer::attachStream` for streams
  with their own volume, pause and clock. Example `examples/drive_in`. In C with `mge_video_*`, also in Python, Rust and
  C# (#532).

## [1.8.0] - 2026-12-27

All of M18 (#519):
- **Large scenes:** any number of local lights, GPU-driven drawing, terrain of 4 km², and particles on the GPU.
- **Image:** temporal antialiasing and motion blur, decals, water and reflections, and volumetric fog.
- **Cameras and 2D:** split screen, mirrors and render textures, and lights with soft shadows for 2D games.
- **Tools:** GPU times for each pass with `mge inspect --gpu`.

### Added
- GPU times for each pass: `mge inspect --gpu` or `MGE_GPU_TIMING=1` adds `gpu.shadows`, `gpu.scene`, `gpu.post.bloom`… to the
  profiler and the performance overlay, in every language; `GpuModule::setTiming` does it while playing. `GpuScope` names a
  game's own passes, here and in RenderDoc, Nsight and the like (#530).
- Several cameras in one frame: `SceneViews` draws a scene for split screen, minimaps, mirrors and security cameras, with
  shadows for each; `RenderTexture` is a texture to draw into, for meshes and the UI; `splitScreen`, `mirrorCamera` and
  `viewCamera` (core). In C (`mge_view_*`, `mge_render_texture_create`), Python (`View`), Rust, C# and Odin, and in
  `examples/split_screen`, for up to four players (#528).
- GPU-driven drawing for scenes with thousands of meshes: `GpuScene` keeps them on the GPU, where compute shaders leave out
  what a camera doesn't see or what is behind other objects, and write the draw commands. `renderer.setGpuScene(&scene)` and
  a `RenderQueue` goes through it, for shadows too, with the same image: a fifth of the CPU time with 10,000 meshes. In C
  `mge_renderer_set_gpu_driven`, and in Python, Rust, C# and Odin (#521).
- Particles on the GPU (`GpuParticleEmitter`, `GpuParticleRenderer`), for effects of hundreds of thousands. They take the
  settings of `ParticleEmitter`, are sorted for each camera, and can bounce off, slide along or end at what the camera sees
  (`ParticleCollision`). In C with `mge_particle_params.gpu` and `.collide`, also in Python, Rust and C#. Example
  `examples/blizzard` (#522).
- Any number of local lights: the view is cut into clusters and a compute shader lists the point and spot lights that reach
  each one, so a pixel only adds up its neighbours. A mesh or an instanced batch is no longer limited to 32 lights, the CPU
  doesn't pick lights per draw, and pictures with few lights stay the same. `LightGrid` (core), `LightClusters`,
  `stats().localLights`, `CommandBuffer::submitBefore` (#520).
- Temporal antialiasing (`Antialiasing::Taa`), which averages the last frames and so also quiets what flickers, and motion
  blur (`PostSettings::motionBlur`). Both follow the camera and the meshes that move, are skinned or morph
  (`MotionVectors`, filled by `renderer.setMotion(post.motion())`); `SceneFrame::post` does all of it for `SceneViews`. In
  C with `MGE_AA_TAA`, `motion_blur` and `mge_renderer_reset_history` for cuts, also in Python, Rust and C#. Key 5 in
  `examples/postfx` (#523).
- Decals: pictures on whatever surfaces are inside a box, such as bullet holes, blood or signs. They change the colour, the
  normal and the roughness before the lighting, on meshes that rest or move, and thousands are fine. `Decal` component,
  `placeDecal`, `addDecalSystem` (lifetimes), `DecalSet` (materials), `renderer.setDecals`, `MeshMaterial::receivesDecals`.
  In C with `mge_decal_*`, also in Python, Rust and C#. Example `examples/target_range` (#524).
- Terrain from a grid of heights: 4 km² with a sample every metre in one or two draw calls, with less detail in the distance and
  without cracks or jumps. `Heightfield` (from noise, a function or a picture; `raise`, `flatten` and `smooth` while the game
  runs), `SplatMap` with rules by height and slope, `Terrain` with 8 blended materials (`renderer.draw(terrain)`), and
  `MeshCollider::setHeightfield` for bodies, vehicles and characters. In C with `mge_terrain_*`, also in Python, Rust and C#.
  Example `examples/highlands` (#525).
- Water and reflections. `renderer.drawWater(mesh, model, WaterMaterial, time)` bends and dims what is under it, with waves that
  `waterHeight` knows for what floats on them, and foam at the shore. A `ReflectionProbe` component gives PBR materials, terrain
  and water the reflections of the room they are in (`ReflectionProbes`), and `setScreenReflections` those of what is in view.
  In C with `mge_renderer_draw_water`, `mge_reflection_probe_*` and `mge_renderer_set_screen_reflections`, also in Python, Rust
  and C#. Example `examples/lagoon_hall` (#526).
- Volumetric fog: the sun, through its shadows, and the local lights are seen in it as shafts and halos, on everything that is
  drawn in 3D: meshes, terrain, water, particles, SDF scenes and the sky. Even, on the ground or in banks that the wind moves
  (`renderer.setVolumetricFog`). In C with `mge_renderer_set_volumetric_fog`, also in Python, Rust and C#. Example
  `examples/misty_chapel` (#527).
- Lights for 2D games: point and spot lights over the ambient light, soft shadows of shapes and tiles, and normal maps for
  sprites and tilemaps, also made of a picture by code (`Lighting2D`, `renderer2D.setLighting`, `texgen::normalMap`; components
  `Light2D` and `Occluder2D`). `lightAt` tells the game if somebody is in the dark. In C with `mge_lighting2d_*` and
  `mge_ui_sprite`, also in Python, Rust and C#. In `examples/platformer2d`, L makes it night (#529).

### Fixed
- Python: a mesh, texture or terrain made after `Application.run()` returned no longer crashes; it is inert (#526).
- `CapsuleCharacterController` and `moveCapsule` no longer get stuck between two slopes that can be walked on (#525).
- `Frustum::fromViewProjection` culled everything for a projection without a far plane (#520).
- `mge_ui_image` (C, Rust, C#) and `draw_image` (Python) took the colour for a part of the image, so that a white one showed a
  single pixel all over (#528).
- Meshes, debug lines and particles are cut off at the near and far planes of the camera. They were drawn at their depth instead,
  so that what is behind a mirror covered its image (#528).
- Shaders on Metal got their uniforms and textures in the order of first use, not in SDL GPU's: a mesh was drawn with the
  shadow map as its texture. The slots now follow the bindings of the GLSL, with a test that needs no Mac.
- The scene's depth is kept after its pass, as SSAO and depth of field read it: on GPUs that render in tiles (Apple, mobile) it
  could be lost (#530).

## [1.7.0] - 2026-12-27

All of M17 (#505):
- **Physics:** rigid bodies that rotate on the engine's own solver, in 3D and 2D, with sleeping, joints, vehicles, ropes and cloths.
- **Gameplay as data:** the module `mge_gameplay` with attributes, abilities and effects, items and inventories, and quests.
- **Strategy and navigation:** fog of war, selection and group orders, hierarchical paths on large grids, and flying agents.

### Added
- Rigid bodies that rotate, on the engine's own solver: `RigidBody::box`, `sphere`, `capsule` and `staticMesh` stack, roll and
  topple against voxels, triangle meshes and each other, deterministically and without going through walls. Also
  `applyImpulse` at a point, moving platforms and `PhysicsSettings::substeps`. Bodies made as before don't rotate and
  behave exactly the same. In C (`mge_rigid_body_set_desc`, `mge_physics_world_step`), Python (`PhysicsWorld`), Rust
  (`mge::physics`) and C# (`PhysicsWorld`) (#507).
- Rotating bodies at rest fall asleep in islands and cost almost nothing (500 in a heap: about 200 times less) until a push,
  a contact, a new position or the loss of what they rest on wakes them: `PhysicsSettings::sleepVelocity` and `sleepDelay`,
  `RigidBody::canSleep`, `sleeping` and `wake()`, `PhysicsWorld::sleepingCount()`, and the same in C, Python, Rust and C#.
  Tall boxes no longer tremble on their corners, and capsules on others come to rest (#508).
- Joints for rigid bodies on the engine's own solver: fixed, hinge and slider (limits, motor), ball, cone (ragdolls) and
  distance (rod, rope or spring), with `breakForce`. `PhysicsWorld::addHingeJoint` and the rest, the same descriptors as
  `mge_jolt`, and C, Python, Rust and C#. `examples/joints` has a rope bridge, a wrecking ball and ragdolls (#509).
- 2D bodies that rotate: with `Collider2D::rotating()` boxes, circles, capsules and the new convex polygons roll, topple, stack and
  sleep, against tiles, slopes, one-way platforms and each other, with revolute (limits, motor), distance and weld joints
  (`PhysicsWorld2D::addRevoluteJoint` and the rest). Worlds without them behave exactly as before. `PhysicsWorld2D::step` is no
  longer `const`. In C (`mge_physics2d_*`), Python, Rust and C#. Also `Batch2D::polygon` and `circle`, and
  `examples/golden_drop`, a puzzle of ropes, ramps and seesaws (#510).
- Vehicles on the engine's own physics: a `Vehicle` component with any number of wheels (springs, tires that slide, engine,
  brakes, traction control, ABS, handbrake), driven by `PhysicsWorld::step` on voxels, meshes and other bodies; `ChaseCamera`
  follows them. `examples/racing` is a race with three rivals. Also `RigidBody::addForce` and `PhysicsWorld::raycast`. All of it
  in C (`mge_vehicle_*`, `mge_chase_camera_*`), Python, Rust and C# (#511).
- Ropes and cloths: a `SoftBody` component that `PhysicsWorld::step` moves, with pins to the world or to entities, wind, bending,
  friction and sleep, on voxels, bodies and characters. `buildSoftBodyMesh` and the new `DynamicMesh` draw them, and
  `examples/windy_yard` shows them. In C (`mge_soft_body_*`), Python, Rust and C# (#512).
- Abilities and effects as data: `*.abilities.json` files with costs, cooldowns, charges, cast times, tags, damage and healing
  over time and stacks, that an `AbilitySystem` runs on the attributes. Hot reload, also of the effects that are on, a JSON
  Schema and `mge validate`, events for the HUD and sounds, scenes and saves, and C (`mge_ability_*`, `mge_effect_*`,
  `mge_tag_*`), Python, Rust and C#. `examples/spell_arena` is a small game made of them (#514).
- Items as data and inventories: `*.items.json` files with stacks, weight, tags, effects when used and modifiers when worn; an
  `Inventory` component with slots and equipment slots, and an `ItemSystem` that gives, takes, moves, splits, equips, uses and
  sorts without losing anything. Hot reload, a JSON Schema and `mge validate`, events, scenes and saves,
  `ui::InventoryUi` with drag & drop, and C (`mge_items_*`, `mge_inventory_*`), Python, Rust and C#. `examples/spell_arena` has loot
  and a bag (#515).
- Quests as data: `*.quests.json` files with objectives that count what happens or look at variables, come after others, have time
  limits, are optional or cancel each other, and other ways to go on after a failure. `QuestLog` follows them, with events, saves
  and hot reload; dialogues drive them with `<<quest start wolves>>` and ask with `$quest_wolves`. A JSON Schema and `mge validate`,
  and C (`mge_quests_*`), Python, Rust and C#. The conversation of `examples/dialogue` has a quest (#516).
- Tools for strategy games: `FogOfWar` (what each of 8 teams sees and has seen, with walls and heights, shared sight, saves and a
  picture that fades), `Selection` (click, box, all of a kind, groups 0 to 9) with `ScreenView` for what is under the mouse, and
  `GroupOrders` (groups that walk around obstacles to their places in a formation, queued orders, maps that change). Also in C
  (`mge_fog_*`, `mge_selection_*`, `mge_group_orders_*`), Python, Rust and C#. `NavAgent` is saved with scenes. New example
  `examples/outpost` (#517).
- Navigation on large maps and in the air: `GridHierarchy` finds paths on grids of 1024 × 1024 cells 3 to 27 times faster than
  A*, at most 5 % longer, tells at once whether there is a way, and looks again only at what changes; `NavVolume` finds
  ways through the free space of a voxel world or a mesh for what flies or swims, with an agent radius and raycasts. In C
  (`mge_grid_hierarchy_*`, `mge_nav_volume_*`), Python, Rust, C# and Odin (#518).
- Attributes and modifiers in the new headless module `mge_gameplay`: an `Attributes` component with health, strength, speed…,
  their limits, and modifiers that add, multiply or override for a while or until their source is removed, in a documented
  order. `AttributeChanged` events, scenes and saves, and C (`mge_attributes_*`), Python, Rust and C# (#513).

### Changed
- ADR 0015: rigid bodies that rotate and joints go in the engine's own `mge_physics`; Jolt stays optional (#506).

### Fixed
- Bodies that rotate: fast boxes no longer stop dead at the seams of a mesh or at edges that they pass over, and two hinges
  between the same two bodies hold as one instead of fighting each other (#511).
- `mge_mesh_upload` and `Mesh.upload` (Python, Rust, C#) crashed with a GPU: they now make a white mesh with smooth normals. A
  `MeshData` that lacks attributes is refused with an error instead of read out of bounds (#512).

## [1.6.0] - 2026-12-27

All of M16 (#492), with what M14 (#341) had ready and all of M15 (#405):
- **Performance (M16):** benchmarks of whole frames, a counter of heap allocations, a job system with a queue for each thread, systems and engine loops in parallel, ECS groups, noise four times as fast, block meshes ten times as fast, grid paths five times as fast, and builds with LTO and profile-guided optimization.
- **C API and bindings (M14):** models, animation, UI, dialogue, navigation, cameras, particles, physics, networking and large worlds in C, Python, Rust and C#.
- **Asset pipeline (M14):** KTX2 textures and `mge mesh optimize` / `mge mesh lod`.
- **Narrative games (M15):** the module `mge_narrative`, depth of field, texture samplers and mipmaps, streamed voice-over, and the example `noir_room`.

### Added
- Python bindings: `Localization` (CSV tables, plurals) and `Dialogue` (Yarn subset runner with options, commands,
  variables, localization, save/restore), with pytest tests; parity 96 → 131 of 367 (#383).
- Python bindings: tweens (`Application.tween`, `cancel_tween`, …), `Ease` + `ease()`, `Sequence`, and the event bus
  (`subscribe`/`emit`/`publish`); callback exceptions stop the app and are raised by `run()`; parity 131 → 150 of 367 (#383).
- Python bindings: `ThirdPersonCamera` + `ThirdPersonConfig` (with `apply(app, entity)`) and `Camera2D` (follow deadzone,
  bounds, shake, screen/world conversions); parity 150 → 173 of 367 (#383).
- Python bindings: navigation (`NavMesh` with off-mesh links, raycast and nearest point; `find_grid_path`; `FlowField`);
  parity 173 → 190 of 367 (#383).
- Python bindings: scenes (`World.save_scene`/`load_scene`, `scene_to_json`/`scene_from_json`, and
  `register_component` to save Python component classes), `FloatingOrigin` and `CellStreamer`; core
  `Reflection::reflectCustom` for components stored outside the registry; parity 190 → 210 of 367 (#383).
- `examples/noir_room`: zero-asset detective vertical slice for the narrative module – hotspots with framed camera cuts,
  ShotDirector cutscenes (grade + letterbox), a lamp bug found by close-up inspection while the holoscreen masks the
  search (acoustic stealth), a notebook page clue, a deduction and a timed choice, StorySave checkpoints; headless
  ManualClock walkthrough tests and 16:9 / 16:10 snapshots (#417).
- Python bindings: rendering setup – `PointLight`/`SpotLight` components, `set_shadows`, `set_post`, sky and day/night
  properties, `Texture2D.load`/`load_async`, textured `draw_mesh`, asset packs and load progress; parity 210 → 241 of
  367 (#383). `draw_mesh`'s `tint` now works, and `advance_time` takes hours as documented.
- Python bindings: glTF models (`Model`, `ModelInstance` with clips and node lookup) and `AnimatorController`; parity
  241 → 272 of 367 (#383).
- Python bindings: particles (`ParticleEmitter`, `ParticleEmitterDesc`, presets) and the UI toolkit (`Application.ui`, with
  `with ui.frame()/panel()/row()/column()`); parity 272 → 304 of 367 (#383).
- Python bindings: networking (`NetServer`/`NetClient` over UDP or a `NetSimulator`, `ReplicationServer`/`ReplicationClient`
  with prediction and interpolation) and Jolt Physics (`JoltWorld`, joints, raycast; `mge.jolt_available()`); parity
  304 → 367 of 367, now enforced in CI like Rust and C# (#383).
- `PointLight` and `SpotLight` are saved in scenes and prefabs (`registerCoreComponents`, scene schema) (#383).
- Heap allocation counter: `-DMGE_COUNT_ALLOCATIONS=ON` (on in the `dev` and `ci` presets, free when off) counts them per
  frame and per profiler scope, shown by the overlay and `mge inspect`. A frame of core systems, physics (3D and 2D),
  navigation, animation, particles, tweens and events now makes none after warm-up; `ScratchVector<T>` gives games the
  same reusable temporary lists (#494).
- `JobSystem::parallelFor`, `JobGroup` and `TaskGraph` spread the work of a frame over the worker threads: a loop in
  blocks, different things at once, or things that wait for others. Whoever waits takes part, so they can be nested, and
  the blocks don't depend on the number of threads. `JobSystem::run` starts a background job without a future. None of
  them allocates for callables of up to 64 bytes. C games have `mge_parallel_for` (#495).
- Engine loops share out their work among threads, with the same result: the systems of `NavAgent`, particles,
  `PhysicsWorld` and `CollisionWorld` (the search for pairs) by themselves, and `updateSkinnedModels`, `updateLodGroups`
  and `RenderQueue::cull` with their new last parameter, `jobs`. Also `World::jobs()` for the loops of your own systems,
  `OcclusionBuffer::findVisible` and `parallelSort` (#497).
- Faster builds, all optional: `MGE_LTO` (preset `release-lto`), profile-guided optimization with `scripts/pgo.sh` (frames take
  15 % less with Clang) and `MGE_NATIVE` for this machine's CPU only (#504).
- `Registry::group<A, B>()` keeps the entities that have all of those components together in memory: `each<A, B>` takes 0.3 ns
  per entity instead of 4. For runtime components `groupRaw`, `mge_component_group` in C, and the same in Rust and C# (#502).
- Systems can run at the same time: `addSystem` takes a `SystemAccess` with what the system reads and writes, and those of
  a phase that don't touch the same share the worker threads, with the same result as in order. The others run as before.
  Debug builds assert on components that a system uses without declaring them. `World::setDeterministic`, on with
  `MGE_DETERMINISTIC=1`, keeps everything in order on one thread (#496).
- `mge_bench` measures whole frames too: voxel streaming, 1k skinned characters, a 2D level with 2k sprites and 10k
  bodies, with the time of every phase and system and the allocations per frame. CI compares them with main (#493).
- Rust and C# bindings: rendering setup – textures (sync/async/RGBA), textured draws and UI images, post-processing,
  point/spot lights, shadows, sky and day/night, asset packs and load progress, with headless tests; parity 94 → 128 (Rust)
  and 93 → 127 (C#) of 367 (#383).
- Rust and C# bindings: localization (CSV tables, plurals) and dialogue (Yarn subset runner with options, commands,
  variables, save/restore and localized lines), with tests; parity 128 → 163 (Rust) and 127 → 162 (C#) of 367 (#383).
- Rust and C# bindings: the immediate-mode UI toolkit (panels, layouts, buttons, toggles, sliders, text fields, progress
  bars), tested with an injected gamepad; parity 163 → 183 (Rust) and 162 → 182 (C#) of 367 (#383).
- Rust and C# bindings: the camera component, particle emitters, the third-person camera rig and `Camera2D`, with
  tests; parity 183 → 221 (Rust) and 182 → 220 (C#) of 367 (#383).
- Rust and C# bindings: time and input helpers, character controller and rigid body components, mesh upload, easing,
  custom/WAV sounds and voxel worlds with closure generators, with tests; parity 221 → 251 (Rust) and 220 → 250 (C#) (#383).
- Rust and C# bindings: navmeshes (paths with off-mesh links, raycasts, nearest point), grid A* and flow fields, with
  tests; parity 251 → 268 (Rust) and 250 → 267 (C#) of 367 (#383).
- Rust and C# bindings: tweens, sequences and events (`App::tween`, `Sequence`, `subscribe`/`emit`/`publish`) with
  owned closures released when the app ends; parity 268 → 286 (Rust) and 267 → 285 (C#) of 367 (#383).
- Rust and C# bindings: networking (simulator and UDP transports, client/server sessions) and ECS replication
  with input callbacks, with tests; parity 286 → 326 (Rust) and 285 → 325 (C#) of 367 (#383).
- Rust and C# bindings: large worlds (`FloatingOrigin`, `CellStreamer` with a closure loader), with tests; parity
  326 → 341 (Rust) and 325 → 340 (C#) of 367 (#383).
- Rust and C# bindings: runtime component iteration (`each`, `each2` / `Each`), reflected fields for scenes and
  closure systems per phase, with tests; parity 341 → 344 (Rust) and 340 → 343 (C#) of 367 (#383).
- Rust and C# bindings: Jolt worlds, bodies, joints, raycasts and the ECS component, with tests (stubs only
  without Jolt); Rust and C# now cover all 367 C API functions, and the CI parity report fails below 100 % for
  them (`--binding`) (#383).
- Rust and C# bindings: glTF models, animation players and the Animator (`Model`, `AnimatorController`), with
  headless tests on a shared `bindings/testdata/skinned.gltf`; parity 63 → 94 (Rust) and 62 → 93 (C#) of 367 (#383).
- Rust and C# wrappers for more C API functions (#354): gamepads (queries, bindings, rumble, last device, test injection), mouse delta and cursor lock, lighting, sky time of day, UI outlines and lines, songs and audio volumes/mute, plane (C#) and cylinder meshes.
- glTF node conventions and a shot dumper for narrative rooms (#416): `narrative::parseSceneConvention` reads `CAM_`, `ZONE_CAM_`, `ZONE_REVERB_`, `HS_`, `LIGHT_` and `SPAWN_` nodes (options such as `__fov35`, `__p2`, `__blend0.5`, `__r1.2`, `__spot`), `instantiateSceneConvention` creates the camera zones, hotspots and lights, `addConventionShots` fills a shot manifest; `DevShotDumper` (free camera from the current shot, zone/frustum/hotspot line-of-sight overlays, copyable shot, node-name and sub-hotspot snippets).
- Room hotspots and close-up prop inspection (#414): `narrative::selectHotspot` (player proximity + facing cone, then the framed camera's line of sight via `CollisionWorld::raycast`; rejection reasons per candidate), `projectToScreen` for prompt anchors, `PropInspect` (clamped orbit/zoom, pages, sub-hotspots picked on the rotated prop's exact `MeshCollider` surface), `InspectRenderer` + `MeshRenderer::beginOverlay` (prop drawn over the frame with cleared depth and a key/fill/rim light rig).
- `mge_narrative`: `ShotDirector` – JSON shot manifests (camera, FOV, easing, letterbox, grade presets, light cues, timelines) with live reload, a Yarn command bridge (`<<shot>>`, `<<cut>>`, `<<grade>>`, `<<wait>>`, `<<sfx>>`, `<<voice>>`) and `mge validate` support (`docs/schemas/shots.schema.json`, `--print-schema shots`) (#413).
- `mge_narrative`: framed room cameras – `CameraZone` + `CameraZoneDirector` (priorities, exit-margin hysteresis, cut or blend) and `MovementLatch` (camera-relative movement that survives cuts) (#411).
- `mge_narrative`: `ChapterManifest` + `checkContinuity`, `StorySave` (semantic checkpoints with default backfill, content-hashed quicksaves that fall back to their beat) and `NarrativeTrace` (bounded JSON-lines playtest trace); `mge validate` checks chapter continuity and `#line:id` parity across Yarn, localization CSV and voice-over manifests (#415).
- `mge_narrative`: `ClueJournal` (clues, protagonist filters, deductions, JSON progress), `AcousticStealth` (noise vs masking at sensors, suspicion events) and `ActionPrompt` (press/hold/mash QTEs with retries) (#412).
- `mge_narrative` (#406, ADR 0014): an opt-in headless module for 3D narrative games (links core, physics and glTF
  only; `MODULES narrative` in `mge_add_game`, `MGE_HAS_NARRATIVE` in `<mge/mge.h>`), exempt from M14 binding parity.
  Scaffold only; the systems arrive with #411–#416.
- `ui::DialogueBox` (#410): lines are rich text (`{#rrggbb}`, `{b}`) and the typewriter never cuts a tag or a UTF-8
  character; `{p=0.3}` pauses it (`typewriterReveal`). Optional timed choices (`choiceTimeoutSeconds`, countdown bar,
  `onChoiceTimeout` or the option tagged `#timeout`/`#silence`), speaker portraits, a bounded `transcript()` and
  `keepLineWithOptions`. `DialogueRunner::stepCount()`.
- Voice-over streaming (#409): `AudioModule::playVoiceStream(path)` streams OGG lines on the Voice bus in their own
  replaceable slot (music keeps playing; no sample or stream slots are used, so thousands of `#line:id` files are fine),
  `stopVoiceStream`, `voiceStreamPlaying`, `voiceLevel()` for lip sync. Music ducking under voices
  (`Mixer::setDucking(DuckingSettings)`, smoothed, independent of bus volumes), `Mixer::busLevel`,
  `analysis::amplitudeEnvelope`.
- C API rendering setup (#381): asset packs (`mge_asset_pack_mount`, `mge_asset_exists`), texture loading
  (`mge_texture_load`, `mge_texture_load_async` + `mge_texture_state`, `mge_assets_progress/finish_all`) and
  `mge_renderer_draw_textured`; post-processing (`mge_post_settings`, `mge_renderer_set_post`: bloom, tonemap,
  exposure, FXAA/SMAA, vignette, grade, render scale); point/spot light components (`mge_point_light_*`,
  `mge_spot_light_*`); sun shadows (`mge_shadow_settings`, `mge_renderer_set_shadows`); sky and day/night control
  (`mge_sky_set_enabled/set_day_length/set_auto_lighting`, `mge_renderer_get_lighting`). 3D draws are now
  recorded during `on_render` and drawn at its end, after the shadow pass.
- Texture sampling: `TextureSampler` per material (nearest/linear, trilinear mipmaps, anisotropy, clamp/repeat/mirrored wrap; cached in `MeshRenderer`), generated mip chains (`TextureOptions::mipmaps`, `GraphicsAssetOptions::textureMipmaps`, `TextureCache`), and glTF samplers mapped by `uploadModel` (#407).
- Depth of field in `PostProcess` (`PostSettings::dof`, focal distance/region/falloff, max blur radius) and HDR game passes with optional scene depth (`addPass(fragment, {PostStage::Hdr, true})`, `mgeLinearDepth` in `mge/post.glsl`) (#408).
- C API effects and camera rigs (#379): particle emitters (presets or `mge_particle_params`, positioned or attached
  to an entity, drawn as billboards in the scene pass), eased tweens, sequences, integer-typed events with copied
  payloads, the third-person orbit camera and the 2D camera. Headless apps step them too.
- C API navigation (#380): `mge_navmesh_*` (build from triangles, off-mesh links, `find_path` into a caller buffer,
  `raycast`, `find_nearest`), `mge_grid_find_path` and `mge_flow_field_*` over a caller-provided cost grid. Headless, with
  extensible option structs (`mge_nav_query_options`, `mge_grid_path_options`).
- C API UI toolkit, dialogue and localization (#378): `mge_ui_begin/end` with panels, rows/columns, label, button, toggle,
  slider, text field and progress bar (focus and gamepad/keyboard navigation from `mge::ui::Context`);
  `mge_localization_*` + `mge_tr`/`mge_tr_plural`; `mge_dialogue_*` (Yarn subset: lines, options, commands, variables,
  `#line:id` localization, save/restore).
- KTX2 textures (#385): `Texture2D` loads BC7 / ASTC 4×4 / RGBA8 KTX2 files with their mip chains (detected by
  content in `fromFile`/`fromMemory`, so packs and glTF models pick them up), uploading the blocks when the GPU
  samples the format and decoding BC7 to RGBA8 otherwise; `Texture2D::fromKtx2`, `decodeKtx2Level`,
  `GpuDevice::uploadTextureLevel`/`supportsSampledFormat`; headless `parseKtx2`/`writeKtx2` (`<mge/procgen/Ktx2.h>`).
  New CLI `mge texture compress|info` (bc7enc + astcenc, CLI only) and `mge pack --compress-textures`. Material
  samplers now use mip levels. The runtime loader adds about 20 KiB to games using `Texture2D`.
- `mge mesh optimize` and `mge mesh lod` (#384): meshoptimizer in the CLI only. `optimize` reorders glTF primitives for
  the vertex cache, overdraw and vertex fetch (optional `--quantize`: `KHR_mesh_quantization`) and reports
  vertices, triangles, ACMR/ATVR and overdraw before and after (`--json`); `lod` adds simplified levels as `MSFT_lod`
  with `MSFT_screencoverage` hints, which the loader turns into `LodGroup`s.
- C API physics, networking and large worlds (#382): optional Jolt worlds (`mge_jolt_*`: bodies, five joint types with
  break forces, raycasts, ECS bodies; `MGE_ERROR_UNSUPPORTED` without `-DMGE_WITH_JOLT=ON`), UDP and simulated
  transports with server/client sessions (`mge_net_*`), replication with client prediction (`mge_replication_*`), the
  floating origin and cell streaming through a C scene loader (`mge_floating_origin_*`, `mge_cell_streamer_*`).
- C API glTF models and animation (#377): `mge_model_load` / `_load_memory`, `mge_model_instantiate` (a root entity
  parenting the model's nodes, drawn by the built-in renderer), clips by name, `mge_animation_play`, and an
  Animator controller (parameters, states, transitions, events) attached to instances. Headless apps load the
  node tree, skins and clips without GPU data: `modelStructure(gltf)` (mge_graphics) and `GpuModelMesh::skinned`.
- Zig and Odin examples use a feature from the new C API groups: the Zig cube pops with a tween on `Space`, and the
  Odin example solves a maze with grid A* (`mge.grid_find_path`, new foreign declarations) (#383).

### Changed
- Noise for many points at once is about four times as fast with the same results bit by bit: `Noise::sample` for arrays uses
  the SIMD instructions of the CPU (SSE2, NEON; AVX2 where the build allows it; `-DMGE_SIMD=OFF` for none), and so do the
  new `fbmBatch`, `ridgedBatch` and `billowBatch`. The sandbox's chunks take half the time, with the same world (#501).
- Skinned characters no longer allocate memory every frame: with 1000 of them, that was 4000 allocations (#497).
- Profiler scopes cost less than half: each `MGE_PROFILE_SCOPE` looks its name up once and reads the CPU's counter instead
  of `steady_clock`. For a name built at run time there is `MGE_PROFILE_SCOPE_AT(profiler, name, site)` (#500).
- The Zig and Odin examples show scenes (#355): a runtime `Spin` component described with `mge_component_add_field`,
  saved with `S` (or at the end of a headless run) and loaded at start. The Odin bindings gain `Field_Type`,
  `component_add_field`, `scene_save` and `scene_load`; `scripts/check-c-api-examples.sh` checks the round trip.
- `uploadModel` packs a model's primitives into one vertex buffer and one index buffer (plus one skin buffer for
  the skinned ones) instead of a pair per primitive: fewer GPU allocations (each may hold a file descriptor on
  NVIDIA/Linux, #447) and fewer binds. New `GpuDevice::uploadMeshesPacked`; `GpuMesh` gains `shared`,
  `firstIndex`, `vertexOffset` and `vertexBuffer()/indexBuffer()/skinBuffer()`; `GpuModelPrimitive::skinned()`.
  Primitives with morph targets keep their own buffers (#448).
- `findGridPath` is about five times as fast, with the same paths: 256×256 cells from corner to corner in 0.8 ms instead of
  3.9 ms. It keeps its working memory between searches (`GridPathScratch`, or one per thread by default) and takes the
  costs from an array as well. `GridPathOptions::uniformCost` finds paths with Jump Point Search on maps where every free
  cell costs 1, about 50 times faster around large obstacles; `uniform_cost` in the C API and the bindings (#498).
- `JobSystem` has a queue for each thread instead of one for all, and idle workers look for work a little before they
  sleep: starting a small job takes about 1 µs instead of 15. `waitIdle()` runs jobs while it waits (#495).
- `buildChunkMesh` is about ten times as fast, with the same meshes: it finds the visible faces of 16 blocks at a time,
  as bits, instead of looking at every block. New `BlockRegistry::traits` and `ChunkSnapshot::blocks` (#499).
- `ChunkStreamer` costs the main thread about a third of what it did per frame, and keeps the threads busy: each one takes
  the nearest chunk when it is about to start, meshes included, and lets the jobs of other systems through between two
  chunks. Moving away drops what is still waiting. `maxJobsInFlight` is now 0 by default: twice `maxResultsPerUpdate`. New
  `VoxelWorld::revision` and `eachDirty`; `ChunkSnapshot::capture` is four times as fast and can reuse memory (#503).

### Fixed
- `-DMGE_TRACY=ON` didn't compile: the names of World systems aren't literals. CI builds it now (#500).
- C API: `mge_renderer_draw_mesh` ignored its `color`, so every mesh drew in its vertex colours (grey for the
  procedural cubes of the C, Zig and Odin examples); the colour now tints the draw through a cached 1×1 texture.
- C API: a tween's `on_complete` now runs after its final `on_update` (the end value); the C# binding released its
  callbacks in `on_complete` and dropped that value, so `TweenTests` failed when a frame overshot the end.
- Python bindings: the 2D UI (`draw_rect`, `draw_text`, …) was never drawn: the flush waited for vertices of a previous
  flush (#383).
- Damaged BC7 blocks in KTX2 textures were decoded to whatever was on the stack (where the GPU can't sample BC7); they
  are now transparent black, as GPUs draw them (#493).
- C API: `mge_texture_load_async` crashed on KTX2 files (it uploaded an empty pixel buffer); new
  `Texture2D::fromDecoded` uploads whatever `decodeImageFile` read. `mge_sky_advance_time` took its hours as seconds,
  so the sun barely moved. glTF models now cast shadows, and destroying an instance's root entity removes its nodes
  (they stayed, drawn at the origin).
- C API (and Rust, C#): `mge_ui_text_field` never received typed text, because nobody turned SDL's text input on; it now
  follows the field's focus (`PlatformModule::setTextInputActive`). Particle emitters attached to an entity also ignored
  its rotation once the hierarchy had run (new `worldPose` in `Transform.h`) (#383).
- C API and all bindings: every key and mouse button can be bound and queried by name (`F1`–`F12`, `Backspace`,
  `RightShift`, `Alt`… were silently ignored), and an unknown name is now an error. `mge_test_inject_key` /
  `Input.inject_key` work headless like the gamepad ones: they reach the UI, and `pressed`/`released` last one frame.
- C API and all bindings: the mouse delta stopped at the window's edges while the cursor was locked, because it compared
  positions; it now uses the mouse's own motion.
- Python bindings: `key_down(mge.Key.ENTER)` and most other `Key` values were always `False`, `"Left"`/`"Right"` meant the
  mouse buttons instead of the arrows, and `mouse_down` rejected `mge.MouseButton`. `mge.Key` now has every key.
- Networking: on a fast link, a replicated entity that stopped moving never quite reached its final place on the clients:
  snapshots without its Transform sampled the interpolated one (#383).
- 52 test cases with a `;` in their name never ran: CTest received each as two names that match nothing, which counts
  as a pass. They run now (one had wrong expectations), and test programs reject such names.
- `ui::DialogueBox` restarts the typewriter on two identical lines in a row and keeps the last line on screen while
  the game runs `<<commands>>` instead of drawing nothing for those frames (#410).
- `examples/c_hello`'s view matrix put the camera below the cube looking up; it now looks at the origin from
  (0, 2, 4) as its comment says.
- A game whose `onInit` fails now gets `onShutdown` (after in-flight jobs finish) before the modules shut down,
  so GPU resources created during start-up are released while the device still exists instead of in the game's
  destructor after it, which corrupted the heap at exit (#449).
- C games never showed their 2D layer (`mge_ui_rect/text/image`): the flush was gated on the previous flush's vertex count,
  which starts at 0. `examples/c_hello` now shows its text and a UI slider.

## [1.5.0] - 2026-12-21

### Added
- A frame rate cap: `ApplicationConfig::maxFps` (0 = unlimited), `Application::setMaxFps` at run time and
  `MGE_MAX_FPS` in the environment. `FrameLimiter` spaces frames from the previous target (no drift, no bursts
  after a late frame) and `waitUntil` sleeps, then yields the last 2 ms for a precise wake-up. Works with or
  without vsync.

## [1.4.0] - 2026-12-19

### Added
- `ThirdPersonCameraConfig::obstructionLift` / `obstructionLiftSpeed`: in open-topped levels the camera rises over
  a wall that blocks its arm (looks down more steeply, up to that many degrees) instead of pulling in against the
  target; it settles back once the way is clear, keeping the chosen pitch. `lift()` and `viewPitch()` report it.

## [1.3.2] - 2026-12-19

### Fixed
- A draw takes up to 32 local lights instead of 8 (`kMaxLightsPerDraw`, `MGE_MAX_LOCAL_LIGHTS`): in a room with more than 8 lights, neighbouring batches kept different sets of lights and the lighting stopped at straight seams along mesh edges (#457).

## [1.3.1] - 2026-12-19

### Fixed
- `mge_add_shaders` works in a game that pulls the engine with FetchContent: the glslang command, the embed script and the include folder were empty outside the engine's directory (#455). The consumer sample compiles a shader of its own, so CI covers it.
- `batchQueue` takes an optional `cellSize`: groups are split by world-space grid cell, so an instanced batch no longer spans a whole level and picks its local lights among every light in it (#452).

## [1.3.0] - 2026-12-18

All of M13 (#340):
- **AI-first workflow:** deterministic frame capture, `mge snapshot` visual regression, `mge validate` with JSON Schemas, `mge inspect` / `MGE_INSPECT`, and hot reload for shaders, scenes and dialogue.
- **Rendering:** PBR materials with image-based lighting, a shadow atlas for point and spot lights, SSAO, SMAA, LOD groups with occlusion culling, and mesh flash.
- **Animation:** glTF morph targets, 2D blend spaces, root motion and procedural IK.
- **Audio:** a mixer bus graph, Doppler and reverb zones.
- **Networking at scale:** interest management, compact quantized snapshots and lag compensation, with a dedicated-server example.
- **Assets:** a `TextureCache` shares glTF textures between models (breaking: `GpuModel::textures` holds `shared_ptr`s).
- **Fixes:** the open-file limit is raised at startup, and long UI labels are wrapped or truncated.

### Added
- **Frame capture** (#357): `MGE_CAPTURE=<frame>[,<frame>…]:<dir>` makes `GpuModule` render those frames into a
  readable offscreen copy of the swapchain and write `frame_<n>.png` + `.json`; `MGE_CAPTURE_EXIT=1` stops after the
  last one, `MGE_DETERMINISTIC=1` runs on `ManualClock(1/60)`. `mge capture [--frames 60,120]` builds, runs offscreen and
  lists the files. `downloadImage` (`mge/gpu/FrameCapture.h`). The examples' own `ACTION2D_CAPTURE`,
  `ACTION3D_CAPTURE` and `CATAPULT_CAPTURE` variables are replaced by it.
- **`mge validate`** (#359): checks scenes/prefabs (generated JSON Schema `docs/schemas/scene.schema.json`, unknown or
  misspelled components, field types, duplicate ids, dangling entity references), Yarn dialogue, localization CSVs
  (duplicate keys, missing translations, broken or mismatched placeholders) and asset packs; JSON-lines output with
  file, line, column and JSON pointer (`--human` for text). Small built-in schema validator, no new dependency.
- **Shadow atlas for local lights** (#365): `PointLight`/`SpotLight::castsShadow`; `ShadowMap::render(cmd, cascades,
  casters, lights, camera)` shadows up to `ShadowSettings::localLights` lights (default 4) in one extra array layer split
  into `atlasTiles`² tiles (default 4×4 = 16): a spot takes one tile, a point light six (cube faces, picked by the major
  axis in the shader). `ShadowAtlasAllocator` ranks lights by range / distance with hysteresis and keeps tiles stable
  across frames; PCF is clamped to the tile. The single-spot overload (#212) still works. Golden `local_shadow_atlas`.
- **Hot reload for scenes and dialogue** (#362): `SceneInstance` (re)loads a scene by file id (edited entries update in
  place, new ones are created, removed ones destroyed, game-created entities untouched), `LiveScene` + `SceneAsset`
  re-apply it when `AssetManager` reloads the file, `DialogueRunner::reload(program)` keeps variables and visits and
  restarts the current node, and `DialogueAsset` loads Yarn scripts. `examples/dialogue` plays and live-reloads
  `DIALOGUE_FILE=path`.
- **PBR materials** (#363, ADR 0013): `MeshMaterial` gains `Shading::Pbr` (Cook-Torrance GGX for the sun and local
  lights, hemisphere ambient with a split-sum BRDF fit), metallic/roughness, emissive, and optional metallic-roughness,
  normal (derivative tangent frames, no vertex tangents), occlusion and emissive maps, plus `doubleSided` (cull-none
  pipelines, flipped back faces). `MeshMaterial::pbr(...)` for procedural meshes; Lambert stays the default.
  `uploadModel` maps glTF materials (now with occlusion) onto it, so glTF models render with PBR shading
  (`useModelMaterial = false` keeps the old look). Goldens: `pbr_spheres`, `pbr_material_maps`.
- **Image-based lighting** (#364): `EnvironmentMap` bakes the procedural sky (`bake`, or `update` once per frame:
  rebakes when the sky changes, a few compute steps per call) or an equirectangular image (`bakeEquirect`, `loadHdr`
  for Radiance `.hdr` through `readAssetFile`) into an environment cubemap, a diffuse irradiance cubemap, a
  GGX-prefiltered specular mip chain and a BRDF LUT computed on the GPU (tested against `integrateBrdf`). Set
  `Lighting::environment` (+ `environmentIntensity`): MeshRenderer's Lambert and PBR ambient then come from it
  instead of the hemisphere. The sky shader lives in `mge/sky.glsl`; `GpuDevice::uploadTextureLayer`,
  `downloadTexture(…, bytesPerPixel, layer, mip)` and `ComputePass::bindSamplers` are new. Golden: `ibl_spheres`.
- **SSAO** (#366): `PostSettings::ssao` (+ radius, intensity, bias, samples, blur sharpness; on in `modern()`) with
  `PostProcess::setDepth(renderer.depthTexture(), projection)` per frame: hemisphere-sampled ambient occlusion from the
  scene depth (normals reconstructed from depth) at half resolution, a depth-aware blur, applied in linear light in
  the composite. `MeshRenderer::depthTexture()` (now sampleable, `createDepthTarget(w, h, sampled)`),
  `PostProcess::ambientOcclusion()`. `examples/postfx` uses it. Golden: `ssao_contact`.
- **LOD groups and occlusion culling** (#367): `LodGroup` (core, reflected) picks a detail level by screen size
  (`lodScreenSize`, `selectLod` with hysteresis, `cullScreenSize`; `updateLodGroups(registry, camera, fovY, bias)`);
  `ModelMeshComponent::lodMeshes` draws the coarser meshes, and `instantiateModel` builds both from glTF `MSFT_lod` +
  `MSFT_screencoverage`. `OcclusionBuffer` (core): occluders rasterized on the CPU into a 256×128 depth buffer with a
  max-depth pyramid, `isVisible(box)`; used by `RenderQueue::cull(frustum, occlusion)` and
  `InstanceBuffer::addCulled(frustum, occlusion, …)`. CPU instead of a previous-frame GPU Hi-Z: SDL GPU has no indirect
  draw count, so GPU culling would still need a read-back. Bench: a 32×32 procedural city (864 buildings in the frustum,
  20 after occlusion).
- **Visual snapshot tests** (#358): `mge snapshot` captures the frames listed in `snapshots.json` (`name`, `frame`,
  `tolerance`, `maxDifferentFraction`, optional `env`), compares them with `snapshots/<name>.png` via `diffImages`,
  writes the captures and red diff images, prints a JSON report and exits 1 on a mismatch; `--update` /
  `MGE_UPDATE_GOLDEN=1` rewrites the goldens. Specs for `sdf_scene`, `action2d`, `action3d` and `catapult` run as
  CTest `snapshot: <example>` on lavapipe; CI uploads the diffs on failure. Dependency-free PNG reader and compressing
  writer (`readPng`/`decodePng`, `encodePng`, `PngCompression::Deflate`, `mge/procgen/Deflate.h`); captures and the
  render-test goldens now use them (render tests no longer need stb).
- **Morph targets** (#368): glTF primitives load their POSITION/NORMAL/TANGENT target deltas, the mesh's default
  weights and `extras.targetNames`; weight animation channels become `MorphClip`s (`buildMorphClip(s)`,
  `GpuModel::morphClips`). GPU blending of the 8 largest weights per draw from a storage buffer of deltas
  (`uploadMorphTargets`, `MorphDraw::select`, `MeshRenderer::drawMorphed` / `drawSkinnedMorphed`; new
  `mesh_morph.vert` and `mesh_skinned_morph.vert`, morph before skinning). Core: `MorphWeights` component,
  `setMorphWeight(registry, entity, name, value)`, `sampleMorphChannel`, `evaluateMorphAnimator`, CPU reference
  `applyMorphTargets`. `instantiateModel` adds `MorphWeights`; `updateSkinnedModels` drives them from an
  `AnimationPlayer` or the Animator's base layer; `enqueueModelEntities`, `RenderQueue` (`DrawItem::morph`),
  `batchQueue` and `drawSkinnedModels` draw them. Golden `morph_bulge`. Shadows use the base shape.
- **`mge inspect` and `MGE_INSPECT`** (#360): `MGE_INSPECT=<frame>:<file.json>` makes any game write its world
  (`dumpWorld` with `Application::setReflection`), profiler scopes and extra sections (`addInspectSection`; `gpu` from
  `GpuModule`, `render` via `renderStatsJson`) after that frame. `mge inspect [--frame N] [--out f] [--json]` builds,
  runs and summarizes it. Format in `docs/CLI.md`.
- `computeTangents(mesh)` (procgen `MeshOps.h`): per-vertex tangents with glTF handedness for normal mapping,
  from per-triangle UV derivatives, orthogonalized against the normals; no NaN for missing or degenerate UVs (#346).
- Per-joint layer masks (#350): `AnimatorLayer::jointWeights` (empty = whole skeleton) and `maskFromJoint(skeleton,
  joint)`; `evaluateAnimator` blends every layer over the ones below by layer weight × joint weight, so upper-body
  actions can play over locomotion.
- 2D blend spaces (#370): `AnimatorState::blendSpace2D` places clips on two float parameters (strafing), Delaunay-
  triangulated in `AnimatorLayer::addState`; barycentric weights inside, nearest hull edge outside, collinear points
  fall back to 1D; phase-matched like 1D blend spaces.
- 1D blend spaces for Animator states (#349): `AnimatorState::blendSpace` places clips on a float parameter (walk →
  run by speed); the two neighbours are blended phase-matched. `evaluateAnimatorLayer` (`anim/AnimatorPose.h`) turns
  a layer into a skeletal pose, and glTF models driven by an `Animator` play blend spaces.
- **Audio bus graph, Doppler and reverb zones** (#373): `Mixer::addBus(name, parent)` with per-bus volume, mute and an
  insert effect (`setBusEffect`: reverb, low-pass or delay); sample voices get a playback rate (`pitch`), which
  `SpatialAudio` drives with Doppler from listener and source velocities; `ReverbZone` components (sphere or box,
  `reverbs::` presets, blend distance) ease `SpatialAudio::reverbBus`'s reverb as the listener moves between them.
- `Reverb` (`mge/synth/Reverb.h`): Freeverb-style stereo reverb with `roomSize`, `damping`, `wet`, `dry` and `width`;
  buffers are allocated up front, so `process` is safe on the audio thread (#352).
- Root motion (#371): a `RootMotion` component next to an `Animator` extracts the root joint's movement every fixed
  step, and `addRootMotionSystem` (mge_physics) feeds it to `CharacterController` / `CapsuleCharacterController`
  through the new `CharacterInput::rootMotion`, so collisions still apply; `TranslationAndRotation` also turns the
  character. glTF models with root motion keep their root joint in place horizontally.
- `mge doctor --json`: the same checks as one JSON object (`ok`, `checks[{name, ok, required, detail, hint}]`) and
  nothing else on stdout, with the usual exit code (#345).
- Procedural IK (`mge/core/anim/Ik.h`, #372): `applyLookAt` with angle limits, FABRIK chains (`solveFabrik`,
  `applyFabrik`) with a bend limit, `applyFootPlacement` (feet probed through a game `GroundProbe`, pelvis lowered,
  two-bone legs, ankles aligned to the slope) and an `IkConstraints` component that `updateSkinnedModels` applies
  after animation sampling and before skinning.
- **Shader hot reload** (#361): with `MGE_SHADER_HOT_RELOAD=ON` (dev/ci/asan presets) embedded shaders keep their GLSL
  path; `GpuModule` polls them every 0.5 s and `GpuDevice::reloadChangedShaders()` recompiles edited files (and files
  whose `#include`s changed) with the build's glslang, swapping every dependent pipeline in place
  (`GpuGraphicsPipeline` is now a slot that hot reload can update). Errors are logged with file:line and the old
  pipeline keeps running. `compileShaderFile` (`mge/gpu/ShaderHotReload.h`). Off in release/minsize builds.
- **Mesh flash:** `MeshMaterial::flash` (rgb colour, a amount) mixes a mesh's lit colour toward a solid colour,
  ignoring lighting and fog. It is for hit flashes and highlights, works for static, skinned and instanced draws
  (instanced batches keep different flashes apart), and is off by default (#399).
- Two-bone IK (`mge/core/anim/Ik.h`): `solveTwoBoneIk` (analytic, pole-driven bend plane, unreachable targets
  stretch straight towards the target) and `applyTwoBoneIk` to write it into a `Pose` with a blend weight (#348).
- **`TextureCache`** (`mge/graphics/TextureCache.h`): decodes and uploads each image file, or each embedded image
  (keyed by its bytes), once, and shares the texture between every model loaded through it:
  `uploadModel(device, model, baseDir, &cache)`. A game that loads many models from one pack (outfits, props) now
  uploads a shared texture once instead of once per model. On NVIDIA every upload buffer costs the process a file
  descriptor, so without the cache a large pack could exceed the default limit of 1024
  ("Failed to bind memory for buffer").
- Compact replication snapshots (#375): `ReplicationConfig::compactTransforms` sends Transforms as a quantized
  position inside a world cell (`compactCellSize`, `compactPositionBits`), a smallest-three rotation and no scale when
  1 (`encodeCompactTransform`/`decodeCompactTransform`, 17 bytes); snapshot headers are binary and deltas omit the
  unchanged owner. `ReplicationServer::stats()` reports per-client bytes/s down and up and per component. The
  two-player walk sends 57 % fewer snapshot bytes than binary JSON (66 % fewer than before).
- `dumpWorld(registry, reflection, {maxEntities, includeComponents})` (`serial/Scene.h`): a deterministic, read-only
  JSON dump of every alive entity (also those without reflected components) with per-type component counts, for
  inspection tools; `Registry::aliveEntities()` lists alive entities by index (#343).
- Interest management and per-client bandwidth budgets for replication (#374): `ReplicationConfig::interestRadius`
  (spatial grid, `interestCellSize`) and `snapshotByteBudget`; `NetworkId::alwaysRelevant` / `relevanceRadius`;
  `ReplicationServer::setFocus/clearFocus` and `clientStats(client)` (relevant, changed, sent, bytes). Changed
  entities are sent by accumulated priority (closer = faster), so far ones are throttled instead of dropped;
  entities leaving the area are destroyed on the client.
- Lag compensation (#376): every replication input carries the client's interpolation time;
  `ReplicationServer` keeps `ReplicationConfig::historySeconds` of Transform history and `rewind(viewTime(client),
  client)` / `restore()` check a shot against what the shooter saw. `examples/net_arena`: a headless dedicated server
  and bot clients (`NET_ARENA=local|server|bot`, UDP or in-process `NetSimulator`) plus `net_arena_view`, a
  first-person window client; the smoke test plays 20 s at 100 ms and fails without confirmed hits. A networking
  section in `docs/GUIDE.md`.
- `ui::Context::textOverflows()`: the texts truncated or clipped in the current frame, with their rects, so games
  can catch strings that outgrow their panels in tests (#403).
- SMAA 1x antialiasing (#369): `PostSettings::antialiasing = Antialiasing::None | Fxaa | Smaa` (+ `smaaThreshold`);
  luma edges with local contrast adaptation, blending weights from an area texture generated in code
  (`buildSmaaAreaTexture`, the orthogonal patterns of SMAA's AreaTex; no diagonal or corner detection) and
  neighbourhood blending. Against 4×4 supersampling the test scene's mean edge error drops from 30 to 11 (FXAA: 30).
  `PostSettings::fxaa` still works.
- `integrateBrdf(nDotV, roughness)` and `brdfLut(size)` (procgen `Brdf.h`): CPU reference of the split-sum GGX BRDF
  integral for image-based lighting (Karis 2013); `examples/procgen_gallery` writes `gallery/brdf_lut.png` (#347).

### Changed
- `updateSkinnedModels` now plays every Animator layer (through `evaluateAnimator`), not only layer 0. Give extra
  layers `weight = 0` to keep the old result.
- The CI binary size check is now a report: binaries over `cmake/size-budget.txt` raise warnings and show in the job
  summary, but no longer fail CI. `scripts/check-size.sh --strict` (or `MGE_SIZE_STRICT=1`) restores the hard limit.
- **Breaking:** `GpuModel::textures` is now `std::vector<std::shared_ptr<const Texture2D>>`, so models can share
  textures; an entry is null when its image could not be loaded. Use `model.textures[i].get()` where a
  `const Texture2D*` was taken before.

### Fixed
- On Linux and macOS, `Application::run` raises the soft open-file limit to the hard one before the modules
  start (`mge::raiseOpenFileLimit`, `mge/core/System.h`). The NVIDIA driver keeps a descriptor per GPU allocation, so
  a game with a few hundred models passed the usual 1024 and failed to open files (#447).
- `ui::label` without wrap, `toggle` and `slider` truncate text that doesn't fit with an ellipsis instead of
  drawing past their container; a slider label no longer squeezes the track below half its width (#403).

## [1.2.0] - 2026-12-10

The rest of M11 (#199) and most of M12 (#190):
- **Engine features:** a UI toolkit, scenes/prefabs/save games, post-processing, an asset manager with packs, Yarn-style dialogue, sun shadows in the sandbox, a shadowed spot light and skinned instancing.
- **Vertical slices:** a 3D third-person action game and a 2D action platformer.
- **Optional modules:** full rigid-body dynamics on Jolt and Lua scripting.
- **Large worlds:** a floating origin and world partition streaming.
- **Networking:** transport, replication with prediction, rollback and a lobby.
- **Bindings and packaging:** Rust and C# bindings, and prebuilt Python wheels.

### Added
- **Prebuilt Python wheels** (#184): `.github/workflows/wheels.yml` builds the wheels with cibuildwheel.
  - Targets: manylinux_2_28, x86_64 and aarch64; CPython 3.10 and 3.11, plus one abi3 wheel for 3.12 and newer.
  - SDL3 is linked into the extension, and every wheel is tested with pytest inside the build container.
  - On a `v*` tag the sdist and wheels are published to PyPI through trusted publishing.
  - The distribution name is `minigameengine`, because `mge` is taken on PyPI; `import mge` is unchanged.
- **C# bindings** (#187): `bindings/csharp` (.NET 8), using source-generated `[LibraryImport]` on the shared `mge_c`.
  - A safe API: `App.Run(Config, Game)`, `App` methods, typed runtime components, scenes, rendering, text and
    audio, plus `SafeHandle` resources and `MgeException` errors.
  - The callbacks are static `[UnmanagedCallersOnly]` functions and the game is pinned by a `GCHandle`, so
    nothing can be garbage-collected while the app runs. Exceptions are rethrown after a clean shutdown.
  - `Hello` example, xunit tests, a `csharp` CI job, and the guide `docs/CSHARP.md`.
- **Rust bindings** (#185): `bindings/rust`, on the stable C API.
  - `mge-sys`: FFI generated by bindgen; links the shared `mge_c` (prebuilt through `MGE_C_LIB_DIR`, or built
    with CMake).
  - `mge`: a safe API with `run(config, impl Game)`, `App` (input, entities, Transform, typed runtime components,
    scenes, rendering, text, audio), RAII `Mesh` / `Sound` and `Result` errors. A panic in a callback stops the
    app cleanly.
  - `cargo run --example hello` shows a spinning cube with text and sound. The headless tests run in a new
    `rust` CI job, which also runs clippy and fmt. Guide: `docs/RUST.md`.
- **Lua scripting** (#188, ADR 0012): a new optional module, `mge_lua` (`-DMGE_LUA=ON`), running Lua 5.4.7.
  - Scripts are modules with `on_start` / `on_update`, attached to entities through the `LuaScript` component.
    They are loaded from strings (zero-asset) or from files, and files are hot reloaded.
  - `mge.get` / `mge.set` read and write any reflected component as a Lua table. Scripts can also query input
    actions, play sounds, read the time and create entities.
  - Errors are logged with a traceback, and the game keeps running.
  - Scripts run in a sandbox: no io, os, package, debug or bytecode.
  - Example: `examples/lua_spin`.
- **Networking, part 3: rollback and lobby** (#223).
  - `RollbackSession` (GGPO-style) handles input delay, predicts remote inputs, and resimulates from saved states
    when a prediction was wrong. Two peers at 100 ms and 5 % loss stay bit-identical to a reference run.
  - `LobbyHost` / `LobbyClient` let players join by address with a name and set ready flags; the host then starts
    the match with settings.
- **Networking, part 2: replication** (#223): `ReplicationServer` / `ReplicationClient` on top of the sessions.
  - Entities with a `NetworkId` replicate their reflected components in snapshots. Snapshots are delta-compressed
    against each client's last ack and split to fit in messages.
  - Remote entities are interpolated on a smooth playback clock.
  - The local player is predicted on the client and reconciled. The server applies inputs from a jitter buffer.
  - Named JSON events (RPCs) go both ways.
  - Tested with two clients at 150 ms and 5 % loss: no snapping and no prediction corrections.
- **Networking, part 1** (#223, ADR 0011): a new headless module, `mge_net`.
  - `UdpTransport` (POSIX / Winsock).
  - `NetSimulator`: a deterministic in-process network with latency, jitter, loss, duplication and partitions,
    for tests.
  - `Connection`: reliable, ordered messages and unreliable messages over datagrams, with RTT and loss
    estimates.
  - `NetServer` / `NetClient` sessions: handshake, session keys, keep-alives, timeouts, kicks and server-full
    rejection.
- **Runtime components in scenes and saves** (#208, last part): `Reflection::reflectRuntime(name).field(name,
  RuntimeFieldType, offset)` describes components registered at runtime (C and other languages through the C API) by
  their raw layout. Scenes find them by name in each registry, remap `Entity` fields, and skip components that are
  too small or missing, with a warning. C API: `mge_component_add_field`, `mge_scene_save` (atomic) and
  `mge_scene_load`.
- **Large worlds** (#224): `FloatingOrigin` keeps everything in float coordinates near the focus and the true
  position in doubles (`origin() + local`); past a threshold it rebases root Transforms and notifies listeners
  (`rebasePhysics`, `ParticleEmitter::shiftOrigin`, game data). `WorldPartition` / `partitionScene` /
  `CellStreamer` split a scene into cells that load on `app.jobs()` and unload with hysteresis. Tests: steps stay
  exact to < 1 mm 100 km from the origin (plain floats: 1.6 mm), and a 50 km walk streams cells with bounded memory.
- **Rotational rigid bodies and joints** (#222, ADR 0010): optional module `mge_jolt` (`-DMGE_WITH_JOLT=ON`) on Jolt
  Physics v5.7.0, deterministic by default and headless:
  - Bodies: `JoltWorld` (box, sphere, capsule, cylinder, convex hull and mesh shapes; static, kinematic and dynamic
    bodies; forces, impulses, raycasts, overlaps, contact events).
  - Joints: fixed, hinge and slider (with motors), ball, cone and distance (spring); any joint can break at a force
    threshold.
  - ECS: the `JoltBody` component and `addJoltSystem`.
  - Ragdolls: `createRagdoll` / `ragdollPose` from a `Skeleton`.
  - Example: `examples/catapult` throws a stone at a crate tower.
  - CI: a new `jolt` job builds and tests the module.
- **Shadowed spot light** (#212): `ShadowMap::render(cmd, cascades, casters, &spot)` also renders one spot light
  (a flashlight, a lamp) into the shadow map's last layer (`kSpotShadowLayer`; the sun keeps up to 3 cascades, or
  none). MeshRenderer shadows the light in `setLocalLights` equal to it, with 3×3 PCF
  (`ShadowSettings::spotDepthBias` / `spotNormalOffset`). Render golden `local_spot_shadow`.
- **Skinned instancing** (#214): `MeshRenderer::drawSkinnedInstanced` / `ShadowPass::drawSkinnedInstanced` draw a
  crowd of skinned meshes in one draw call, each instance with its own pose (palette joints `firstJoint + i ×
  jointCount`), model matrix and tint (`mesh_skinned_instanced.vert`). Benchmark: 1000 skinned figures in one draw are
  about 11× faster per frame than 1000 `drawSkinned` calls (lavapipe).
- **3D vertical slice, playable** (#225, part 2): the `action3d` game – procedural skinned characters built in code as
  glTF models (`Humanoid`: one box per bone, idle / run / roll / light / heavy / hit / death clips timed to the rules),
  a third-person camera with lock-on and a spring arm against the collision mesh, sun shadows from the characters, a
  flickering bonfire point light, fire / soul / spark particles, camera shake, synthesized sounds, HUD (health,
  stamina, souls, enemy bars, lock-on marker, rest prompt), death screen, pause and settings menus (sensitivity,
  invert Y, shadows, volume), keyboard + mouse and gamepad. Guide: `docs/GUIDE_3D_ACTION.md`. The umbrella header
  now also includes `InstanceBuffer`, `JointPalette`, `ParticleDraw` and `TilemapDraw`.
- **3D vertical slice, rules** (#225, part 1): `examples/action3d` game logic, headless and tested – a dungeon room
  (mesh collision for capsule movement, navmesh around the pillars), stamina-gated light / heavy attacks with hit
  windows, a dodge roll with i-frames, hit stun, skeletons that patrol, notice (sight cone), chase along the navmesh
  and attack in windup / strike / recover windows, heavy hits that stagger, souls, a bonfire that heals, respawns the
  skeletons and saves, and the corpse run (souls dropped at the death spot, recovered on touch, lost on a second
  death). Procedural content: no KayKit assets.
- **2D vertical slice** (#226): `examples/action2d` – five connected rooms, a dash pickup that opens a previously
  blocked gate, two enemy types and a jumping mini-boss, save points with Continue, procedural animated sprites
  (optional Aseprite sprite pack through the asset path), hit particles, screen shake, hit-stop, room fades, HUD, map
  and pause screens, gamepad controls. The game logic is a headless library with tests (room transitions, ability
  gating, combat, the boss, save/load, determinism).
- **Dialogue** (#221, part 2, ADR 0009): `DialogueProgram` / `DialogueRunner` (core) run a subset of the Yarn Spinner
  script language parsed at runtime – speakers, options with conditions and indented bodies, `if/elseif/else`,
  variables shared with the game, expressions, `{interpolation}`, `<<jump>>`, `<<stop>>`, custom commands for the game,
  `visited()`, `#line:id` lines translated through `Localization`, save/restore mid-conversation, and syntax errors
  with line numbers. `ui::DialogueBox` draws it with a typewriter effect and option buttons. The built-in 8×8 font
  gains Latin-1 letters (accents, ñ, ç, ¡, ¿). Example `examples/dialogue` (English / Spanish). The umbrella header
  now includes every public core header.
- **UI toolkit** (#207, part 1, ADR 0008): new headless `mge_ui` module – an immediate-mode `ui::Context` with
  panels, rows and columns (auto, fixed, percent and fill sizes, padding, spacing, anchors in the safe area, UI
  scale), labels with word wrap and alignment, buttons, toggles, sliders, progress bars, images and image buttons,
  mouse hit testing, keyboard / D-pad spatial focus navigation with confirm and back (`uiInputFrom(InputState)`), a
  `Style` with nine-slice panel and button images, and a `DrawList` drawn by `drawUi` (mge_graphics) through
  Renderer2D. Render golden of a pause menu.
- **UI toolkit, part 2** (#207): text fields (text input, UTF-8 backspace, length limit), scroll lists (clipping,
  wheel, focus kept visible, scrollbar), grids, drag & drop with the mouse or by confirm-pick / confirm-drop on a
  gamepad, tooltips, modal dialogs that take input and focus, rich text (`{#rrggbb}`, `{b}`), and world-space
  helpers (`worldToScreen`, `healthBar`, `DamageNumbers`). Example `examples/ui_demo` (pause menu, settings with
  volume sliders and key rebinding, inventory) with smoke tests per screen; second render golden.
- **Scenes, prefabs and save files** (#208, part 1, ADR 0007): opt-in component reflection (`Reflection`,
  `MGE_REFLECT`, `FieldCodec<T>` for numbers, enums, strings, glm types, quaternions, entity references and vectors;
  `registerCoreComponents`), JSON scenes with entity references remapped on load and tolerant of unknown data
  (`saveScene` / `loadScene`), prefabs with per-instance overrides (`instantiatePrefab`), and save files: a compact
  binary encoding of the same values with a CRC-32, written atomically, versioned with migrations
  (`writeSaveFile` / `readSaveFile`; corrupt or newer files are errors, never crashes).
- **Sandbox save games** (#208, part 2): F6 / F9 quick save and load of the player, thrown bodies, block edits, time
  of day and hotbar slot (`game/SandboxSave`, smoke test). Engine pieces: `BlockEdits` (mge_voxel: player edits per
  chunk re-applied on regeneration, saved as chunk deltas by block name, `regenerateLoaded` reverts newer edits),
  `registerPhysicsComponents` (RigidBody, CharacterController), `userDataPath` (mge_platform, `SDL_GetPrefPath`,
  `MGE_USER_DATA_DIR`), and `saveComponents` / `loadComponents` for restoring an existing entity.
- **Asset manager** (#219, part 1): `AssetManager` (core, `app.assets()`) with typed `Handle<T>`s de-duplicated by
  type and path and freed with their last handle; asynchronous loading (`AssetLoader` read on the JobSystem, create
  on the main thread in request order within a per-frame budget), `loadNow`/`finishAll`, progress for loading
  screens, and hot reload (`setHotReload`, `reloadChanged`: same handle, new `version()`, failed reloads keep the
  old value). Loaders: `registerGraphicsAssetLoaders` (Texture2D via the new `decodeImageFile`, GpuModel) and
  `registerTextAssetLoader` (`TextAsset`).
- **Asset packs** (#219, part 2): `mge pack [<assets-dir>] [-o file]` (and `--list`) writes one uncompressed archive
  (`writeAssetPack`/`AssetPack`); the engine mounts `MGE_ASSET_PACK` or `<exe dir>/assets.pak` automatically
  (`mountAssetPack` for more), and every loader – textures, glTF with external buffers, WAV/OGG and music streams,
  fonts, localization, text assets, the platformer levels – now reads through `readAssetFile` (packs first, then
  disk). Smoke test: platformer2d running from a pack with an empty asset folder.
- **Post-processing** (#215): `PostProcess` renders the scene into an RGBA16F target (optionally at a lower
  `renderScale`, upscaled with nearest filtering) and runs a chain of fullscreen passes into the swapchain:
  bloom (13-tap downsample with a soft-knee threshold, tent upsample), exposure + ACES or AgX tonemapping, colour
  grading through a LUT generated in code (`ColorGrade`: contrast, saturation, temperature, tint, lift/gamma/gain),
  vignette, palette quantization with 4×4 Bayer dithering, FXAA, and game passes (`addPass` with a fragment
  shader including `mge/post.glsl`). Presets `PostSettings::modern()` and `ps1()`. Example `examples/postfx`
  (presets + a custom CRT pass, profiler scope `postfx`); render goldens for every pass.
- **Shadows in the sandbox** (#211, part 2): the voxel sandbox renders cascaded sun shadows from its chunks (opaque
  and cutout layers cast, water doesn't; off at night), F5 toggles them, `SANDBOX_SHADOWS=0` starts without them;
  profiler scope `shadows`. `drawSkinnedModels(registry, shadowPass, palette)` makes skinned glTF models cast.
  New render tests: voxel chunks and a skinned glTF model casting. `<mge/mge.h>` includes
  `ShadowMap.h`.

## [1.1.0] - 2026-12-10

First M11 release (#199): most of the game-ready engine features – glTF models, skeletal animation and an animator,
collision for mesh worlds, a capsule controller and a third-person camera, gamepads, navigation, gameplay AI, point/spot
lights, particles, positional audio and OGG streaming, GPU instancing, the 2D toolkit and 2D collision, gameplay utilities,
localization and the first part of cascaded sun shadows – plus the `mge` CLI on Windows, macOS CI and Zig/Odin examples. The
English-everywhere cleanup (#236) is complete.

### Added
- **Sun shadows** (#211, part 1): cascaded shadow maps. `computeShadowCascades` (practical splits, sphere-fitted and
  texel-snapped cascades that don't shimmer), `ShadowMap` (depth array, depth-only passes for plain, cutout, skinned
  and instanced casters, depth bias) and 3×3 PCF in the mesh shaders with normal offset and a distance fade.
  `ShadowSettings` are off by default. Pipelines can now be depth-only with depth bias.
- **Particles** (#213, part 1): headless `ParticleEmitter` (rate and bursts; point, sphere, cone and box shapes; life,
  speed, size and spin ranges; gravity and drag; colour/size curves over life; sprite-sheet frames; fixed pools with no
  per-frame allocation; deterministic per seed), `addParticleSystem` with self-removing one-shots, presets (sparks,
  fire, smoke, explosion, rain) and `drawParticles2D` for Batch2D. 50k particles update in about 0.2 ms.
  3D: `ParticleRenderer` draws camera-facing billboards (alpha or additive, sprite-sheet frames, built-in soft dot)
  in one upload per frame; `examples/particles` shows a bonfire with smoke, sword-hit sparks and a 2D explosion.
- **GPU instancing** (#214): `InstanceBuffer` (model, tint and a custom vec4 per instance, CPU frustum culling with
  `addCulled`), `MeshRenderer::drawInstanced` for every pass with the same lighting, and `batchQueue` to turn a
  RenderQueue into instanced batches. 10k cubes: one instanced draw is ~28× faster per frame than 10k draws (bench).
- **Point and spot lights** (#212): `PointLight`/`SpotLight` components, `gatherLocalLights`, and per-draw selection
  of the 8 lights that reach each mesh's bounding sphere (`MeshRenderer::setLocalLights`), lit in the mesh, cutout
  and skinned shaders with a smooth range falloff and soft spot cones. `GpuMesh` now carries a bounding sphere.
- **Localization** (#221, part 1): `Localization` string tables from CSV (`key,en,es…`, RFC 4180 quoting, UTF-8),
  `tr` with `{placeholders}`, CLDR plural categories (`trPlural`, Germanic/Romance/Slavic/Arabic/CJK rules),
  fallback and regional-variant languages, runtime language switch with a revision counter. TTF fonts can bake extra
  glyph ranges (`kLatin1Supplement`, `kCyrillic`, …) beyond ASCII.
- **Gameplay AI toolkit** (#210, core, headless): hierarchical `StateMachine`, behaviour trees (sequence, selector,
  reactive selector, parallel, decorators, blackboard, tracing), perception (sight cones with a line-of-sight hook,
  noise events, memory of last known positions) and utility scoring. `examples/nav_dungeon` gains a guard that
  patrols, spots the player, chases over the navmesh, searches and returns to its patrol.
- **Positional audio** (#218, part 1): `AudioListener`/`AudioSource` components and `SpatialAudio` (distance
  attenuation inverse/linear, stereo pan, duller and quieter sounds behind, occlusion hook, voice priority and
  virtualization that resumes in place); mixer sample voices with handles (loop, start offset, priority, 12 dB/oct
  low-pass, ramped gain/pan changes); `Voice` and `Ui` buses.
  Streamed music: `AudioStream` (lock-free ring buffer filled on a worker, read by the audio thread),
  `Mixer::playStream` crossfading with songs, and `AudioModule::loadMusicStream` for OGG (decoded block by block
  with stb_vorbis and resampled on the module's streaming thread).
- **macOS in CI** (#183): a `macos` job (Metal through SDL3 GPU) building and testing the engine with Homebrew
  dependencies (`scripts/ci-install-deps-macos.sh`); shaders also embed MSL (spirv-cross) in SDL GPU buffer order,
  and stb headers are found outside `/usr/include`.
- **`mge` CLI on Windows** (#182): native process spawning (`CreateProcessW`, quoting, `PATHEXT`, `.bat`/`.cmd`), VT
  colours, Windows checks in `mge doctor`, and a CI job that builds and tests the CLI on Windows.
- **Zig and Odin examples on the C API** (#186): `examples/zig` (`@cImport` of `<mge/c/mge_c.h>`, `zig build run`) and
  `examples/odin` (foreign bindings in `mge/mge_c.odin`) against `libmge_c`; `scripts/check-c-api-examples.sh` builds
  the shared library and smoke-tests whichever toolchains are installed.
- **glTF 2.0 / GLB models** (#200): headless `mge_gltf` loader on cgltf v1.14 (`loadGltfFile` → `GltfModel` with meshes,
  materials, nodes and `sourceDir`), plus GPU upload and ECS instantiation in `mge_graphics` (external textures resolve
  next to the model file). Guide: "3D Models" in `docs/ASSETS.md` (CC0 packs: KayKit, Kenney, Quaternius).
- **Collision shapes** (#203): `MeshCollider` (static triangle-mesh BVH; raycast, sphere/capsule cast and overlap) and
  `CollisionWorld` (layers/masks, triggers, voxels, ECS `Collider` component; mesh colliders follow their entity's
  position).
- **Capsule character controller** (#204) for mesh worlds: slopes, steps, ground snapping; fuzz test over a torture level
  (#273: 10k random steps, zero penetration).
- **Third-person camera rig** (#205): `ThirdPersonCamera` (orbit and zoom, smooth follow, spring-arm collision via a ray probe, lock-on).
- **Gamepad input** (#206): gamepad buttons/axes in `InputState`/`ActionMap`, rebinding and text input; stick and
  trigger deadzones with a response curve (`GamepadDeadzones`), `lastUsedDevice()` for prompts (#288); gamepads in the
  C API and Python bindings, and gamepad bindings in the sandbox, platformer and Breakout (#290).
- **Gameplay utilities** (#220, #289): `Tween<T>` / `Tweens` with time channels and `HitStop`, `Sequence`
  (wait/call/waitUntil/during, looping) and a deferred `EventBus`; the application updates `tweens()` and dispatches
  `events()` every frame.
- **Navigation** (#209): flow fields and steering (`FlowField`, `steering::`, #291); hex grids and `findHexPath`,
  the `NavAgent` component and system, `findGridPathAsync`, and `voxelWalkableCost` for voxel worlds (#292); built-in
  navmeshes (`NavMesh::build` from collision triangles, A* + funnel string pulling + raycast shortcuts, off-mesh
  links, `raycast`, `findNavPathAsync`, `advanceAlongPath`).
- **Skeletal animation, headless part** (#201): `Skeleton`, `Pose`, `AnimationClip` (step/linear/cubic-spline channels,
  shortest-path slerp), `samplePose`, `blendPoses`, `computeSkinMatrices`; glTF skins and animations are parsed
  (`GltfModel::skins/animations`) and turned into skeletons and clips (`buildSkeleton`, `buildAnimationClip`).
  100 characters × 30 joints sample + skin in ≈ 0.26 ms per frame (Release).
- **Animator** (#202): animation state machine with float/bool/trigger parameters, layers, transitions with
  conditions, exit times and crossfades, animation events delivered once per crossing (also across loops and large
  steps), `addAnimatorSystem` (Fixed phase, deterministic) and `rootMotionDelta`. Independent of the pose type: states
  name a skeletal clip or a sprite animation through `AnimatorState::clip`.
- **GPU skinning** (#201): `GpuSkinVertex` (4 × u16 joints, 4 weights) in vertex slot 1, `uploadSkinnedMesh`,
  `mesh_skinned.vert` reading joint matrices from a vertex storage buffer (`JointPalette`, one upload per frame for all
  instances, no joint limit) and `MeshRenderer::drawSkinned` (same lighting and passes as `draw`). Skinned glTF
  models: `uploadModel` keeps skeletons and clips, `instantiateModel` adds `SkinnedModelComponent`, and
  `updateSkinnedModels`/`prepareSkinnedModels`/`drawSkinnedModels` animate them with an `AnimationPlayer` or an `Animator`.
- **Gameplay math helpers** (core, headless): `mge::ease::` easing curves and `Ease` + `apply()` (#227); `Timer` and
  `Cooldown` (#228); frame-rate independent `damp`/`dampRotation`/`smoothDamp` (#229); stick deadzones, response curves
  and `TriggerButton` in `InputMath.h` (#230).
- **2D tile collision and a kinematic platformer controller** (#217, `mge_physics`, headless): solid, one-way, slope
  (45° and 1:2) and ladder tiles, `moveBox2D` (swept, no tunnelling, step-up and ground snapping), `raycastTiles`,
  Tilemap layers as collision; `KinematicController2D` with acceleration, variable jump height, coyote time, jump
  buffer, wall slide/jump, dashes and ladders, deterministic in the Fixed phase. The 2D platformer now runs on it.
  Shape colliders (`Collider2D`: box, circle, capsule; layers/masks, triggers, one-way boxes) in `CollisionWorld2D`
  with raycasts, overlap queries and Enter/Stay/Exit events; moving platforms that carry the controller; simple 2D
  rigid bodies (`RigidBody2D`, `PhysicsWorld2D`) without rotation.
- **Grid A\*** (#231): `findGridPath` (4/8-neighbour, corner cutting, expansion limit, deterministic).
- **2D camera** (#232): `Camera2D` with follow deadzone, damping, bounds, trauma-style shake and pixel-perfect snapping.
- **Sprites** (#233): `SpriteDraw` + `Batch2D::sprite()` (sub-rect, tint, flip, rotation around a pivot).
- **2D toolkit** (#216): sprite sheets and frame animation (`SpriteSheet`, `SpriteAnimator`, Aseprite JSON import),
  tilemaps (`Tilemap`: layers, dirty chunks for runtime edits, animated tiles, isometric and hexagonal projections,
  object layers, autotile masks, Tiled `.tmj` import) drawn with `drawTilemap` through a `Camera2D`, and a small JSON
  reader/writer (`mge::json`). `UvRect` moved from `mge_voxel` to core `math/Geometry.h`.
  `Batch2D` sort layers (`setLayer`, `sortLayers`, run by `Renderer2D::flush`): lower layers draw first, submission order
  kept within a layer. `examples/platformer2d` now runs on the toolkit (terrain in a `Tilemap`, `Camera2D`, layers);
  its behaviour and golden image are unchanged.
- **OGG Vorbis** (#235): `AudioModule::loadOgg` and `loadSound` (by extension) via vendored stb_vorbis; `decodeOgg`
  resamples to the mixer rate.
- **Breakout example** (#234): `examples/breakout`, a zero-asset game with headless, tested rules.

### Changed
- Every code comment, log message, test name and doc is now in English (#236, #237–#244).

### Fixed
- A stream whose last frames exactly filled its ring buffer counted a spurious underrun at the end: the worker now reads
  one frame ahead when the ring is full, so the end of the data is known in time (#218; flaky on macOS CI).
- glTF models with external textures no longer lose them when uploaded without an explicit base directory (#200).
- Mesh colliders on moved entities were tested at the origin; casts against voxels now report the true time of
  impact (#203).

## [1.0.2] - 2026-11-24

Polish release: the 1.0.x polish epic (#189) – ECS pointer stability, rigid-body contacts, LOD terrain and water, and
per-face transparency sorting.

### Fixed
- **Per-chunk transparent face sorting** (#180): `ChunkMesh` now records chunk-local `transparentFaceCentroids` (one per quad) and `mge_voxel` exposes `sortQuadsBackToFront`; `GpuDevice::updateBuffer` supports in-place buffer updates (with optional offset/cycling); nearby transparent chunks in the sandbox re-sort their index buffer asynchronously on `JobSystem` when the camera moves > 1 block, turns > 15°, or the chunk re-meshes, profiled under `transparent.sort`. Sorting is per face centre, so large greedy-merged faces can still order approximately.
- **LOD shallow water visibility** (#178): in `buildLodChunkMesh`, opaque top faces under water columns sit at the highest opaque block strictly below the flat liquid quad (an opaque top face that would tie with the water height is dropped; faces above the water, e.g. terrain over an underground lake, are kept), preventing depth-test failure on distant 1–2 block deep lakes without using a depth epsilon.
- **LOD terrain column height** (#179): `buildLodChunkMesh` now emits exposed top faces at the exact height (`highest opaque y + 1`) of each $f\times f$ column instead of the coarse $f^3$ cell top, and adjusts side faces to span up to `y_top` and bridge height steps between adjacent columns while preserving greedy merging and border skirts.
- **Rigid body resting-contact friction and sphere-vs-voxel collision** (#181): `PhysicsWorld::step` now uses sequential impulses with accumulated normal/tangential impulses (including gravity support for resting contacts) so friction is clamped against the accumulated normal impulse (a resting box hit sideways in the same step no longer slides), and resolves spheres against nearby solid voxels using closest-point narrowphase after an inscribed-cube `moveAabb` sweep so spheres roll off block edges while staying tunnel-proof.
- **Stable runtime ECS component storage** (#176): `ecs_detail::RawPool` now uses fixed 64-element aligned pages instead of a single reallocating buffer, so pointers from `addRaw`/`getRaw`/`eachRaw` (`mge_component_add`/`get`/`each`) remain valid across adds (the spawner pattern). Removal (`removeRaw`/`destroy`) keeps swap-and-pop and invalidates pointers to that component and to the one that was last in its pool.

## [1.0.1] - 2026-11-18

Bug-fix release: the M10 review fixes (#174) and #177, which landed after the `v1.0.0` tag.

### Fixed
- **Runtime ECS components** (#174): registering an existing name with a different size/alignment is now an error
  (`kInvalidComponentType` / `MGE_INVALID_COMPONENT_ID` + `mge_last_error()` / `mge.EngineError`) instead of silently
  reusing the old pool (heap overflow); alignment must be a power of two ≤ 4096, size < 1 MiB.
- **Release-safe bounds checks** (#174): `Registry::addRaw/getRaw` and every C function taking a component id validate it in
  all build types (an invalid id returned out-of-bounds memory in Release).
- **Iteration safety** (#174): `Registry::eachRaw`, `View::each` and `mge_component_each` iterate a copy of the entity list and
  re-check membership, so destroying or adding entities inside the callback no longer skips entities or touches freed memory;
  pointer lifetimes are documented in `mge_c.h` and `docs/C_API.md`.
- **C API ABI** (#174): `struct_size` of `mge_app_config` / `mge_app_callbacks` is enforced (too small → error; larger structs
  from newer headers are accepted).
- **Python components** (#174): keyed by `module.qualname`, so classes with the same `__name__` in different modules no longer
  share a pool.
- **Templates** (#174): `mge new --lang c|python` refuses engine versions older than the one that introduced the language.
- **sdf_glide mouse steering** (#177, #191, thanks @Golden007-prog): mouse motion is accumulated between fixed steps, so
  steering no longer gets weaker above 60 FPS (and is no longer applied twice below 60 FPS).

### Added
- Python voxel generators can fill a whole chunk at once (`generate_chunk(cx, cy, cz)` → 4096 block ids) instead of one call
  per block (#174).

## [1.0.0] - 2026-11-13

First stable release: everything up to 0.9.0 plus language bindings (M10). Games can now be written in C++, C or Python.

### Added
- **ADR 0006** (#160): language bindings strategy – the C API is the stable ABI, Python uses nanobind over the C++ API.
- **C API v1** (#161): `mge_c` (`<mge/c/mge_c.h>`, C99, opaque handles, `mge_result` + `mge_last_error()`,
  `MGE_C_API_VERSION`), `mge_add_c_game()`, runtime ECS components (`Registry::registerRuntimeComponent`/`addRaw`/`eachRaw`),
  GPU resource tracker (leaked GPU handles are released before the device is destroyed instead of hanging shutdown),
  `examples/c_hello`, `samples/c_consumer`, `docs/C_API.md`.
- **Python bindings v1** (#162): `import mge` via nanobind + scikit-build-core (`pip install .` from the repo root), GIL
  released while the engine runs, Python-defined components, `.pyi` stubs, pytest on Python 3.10/3.12, `docs/PYTHON.md`.
- **Language templates** (#163): `mge new --lang c|python` with `c-3d`, `c-headless`, `python-3d`, `python-2d` templates and a
  language step in the wizard.

### Changed
- The CMake package version file uses semantic versioning (`SameMajorVersion`): any 1.x engine satisfies
  `find_package(mge 1.0)` (0.9.x used `SameMinorVersion`).
- Templates, samples and docs target `1.0` / `v1.0.0`.

## [0.9.0] - 2026-11-11

### Added
- **M0**: Core repository hygiene, CMake presets, doctest unit test harness, and CI workflows (#1–#7).
- **M1**: Headless core foundation: Application lifecycle, Clock, Time, Input, Log, and 3D math/geometry (#8–#18).
- **M1.5**: Modular engine architecture, library decomposition (`mge_core`, modules), and umbrella header (`<mge/mge.h>`) (#96–#100).
- **M2**: Procedural generation (primitives, noise, SDF) and voxel chunk storage, meshing, and raycasting (#19–#27).
- **M3**: SDL3 GPU device abstraction, embedded SPIR-V shader pipeline (`mge_add_shaders`), and 3D mesh rendering (#28–#30, #37–#40).
- **M4**: 2D sprite and quad batching, debug overlays, and font rasterization (#41–#45).
- **M5**: Real-time procedural audio synthesis (oscillators, envelopes, filters, delay, mixer, and music) (#46–#50).
- **M6**: Physics engine: swept AABB voxel collision, spatial hash, rigid bodies, and character controller (#51–#54).
- **M7**: Performance optimizations: job system, chunk streaming, LOD meshing, GPU compute, and profiler scopes (#55–#61).
- **M8**: Showcase applications: voxel sandbox with block editing and audio, SDF glide demo, and engine user guide (#35, #36, #62–#67).
- **M9**: Developer tools and project templates: installable CMake package (`find_package(mge 0.9)` / FetchContent), `mge` CLI (`new`, `build`, `run`, `test`, `check`, `doctor`), interactive project wizard (TUI), and standalone 2D, 3D, and headless project templates (#103, #104, #105, #106).
