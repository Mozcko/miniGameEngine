# src/mge/core/  →  target `mge_core`

The **headless core**: standard library + GLM (header‑only math) only. **No SDL, no GPU headers** – enforced
by the CI `core-only` job, which builds this target on a machine without SDL/GL installed
(`-DMGE_BUILD_MODULES=OFF`). See [ADR 0003](../../../docs/adr/0003-headless-core.md).

| File | Namespace | Purpose |
|------|-----------|---------|
| `Application.h/.cpp` | `mge` | `ApplicationConfig` + the runner: owns the loop and the modules, runs headless when no platform module is added |
| `Module.h` | `mge` | Interface for optional engine modules (`onInit`/`onFrameBegin`/`onFrameEnd`/`onShutdown`) |
| `Input.h/.cpp` | `mge` | `Key`/`MouseButton` enums, `InputState` (per‑frame edges, mouse, wheel), `ActionMap` (named actions and axes). SDL‑free: the platform module feeds it, tests inject it |
| `Touch.h/.cpp` | `mge` | `Gestures` of the fingers on the screen, `MouseTouch` to try them with the mouse (#536), [below](#touch-and-gestures--mgecoretouchh-536) |
| `InputGlyph.h/.cpp` | `mge` | `inputGlyph(actions, input, "Jump")`: the control of an action on the device that was used last, as a word ("E", "Cross") and a shape for `ui::Context::glyph` (#548) |
| `ColorVision.h/.cpp` | `mge` | Colour blindness (#535): `applyColorVision` simulates it or corrects a colour for it, `parseColorVision`; `contrastRatio` of two colours (WCAG). The filter for the whole image is `GpuModule::setColorVision` |
| `Random.h` | `mge` | Deterministic randomness: `Pcg32` (reference PCG32), `mix64`/`splitmix64`, coordinate hashes `hash2i`/`hash3i`, `toFloat01` |
| `math/Geometry.h/.cpp` | `mge` | `Aabb`, `Sphere`, `Plane`, `Ray`, `Frustum` (from view‑projection), ray tests (`intersectRayAabb/Sphere/Plane/Triangle`) |
| `math/Lod.h/.cpp` | `mge` | `LodGroup` component, `lodScreenSize`, `selectLod` (hysteresis), `updateLodGroups` (#367) |
| `math/OcclusionBuffer.h/.cpp` | `mge` | `OcclusionBuffer`: CPU occluder rasterizer + max-depth pyramid, `isVisible(box)` (#367) |
| `math/Spline.h/.cpp` | `mge` | `Spline`: a smooth way through points (centripetal Catmull-Rom, open or closed), measured in metres: `at(distance)`, `direction`, `nearest`, `length` (#547) |
| `View.h/.cpp` | `mge` | Several cameras in one frame (#528): `splitScreen(count, index, layout)` → `ViewRect`, `pixelRect`, `viewCamera(registry, entity, size)`, and `mirrorCamera(eye, ViewWindow)` / `windowCamera` for mirrors and portals. `SceneViews` (mge_graphics) draws them |
| `LightGrid.h/.cpp` | `mge` | What a camera sees, cut into 16 × 9 × 24 clusters for local lights (#520): `LightGrid(viewProjection, lights)` reaches from the nearest to the farthest light; `clusterAt(point)`, `clusterBounds(cell)`, `visible(light)`, `lightReaches(light, box)`. `mge_graphics` fills the clusters on the GPU with the same math |
| `ecs/` | `mge` | Lightweight ECS: `Entity`, `Registry` (sparse sets, views), `Transform`/`Parent`/`WorldTransform` + `TransformSystem`, `World` (systems per phase) |
| `Log.h/.cpp` | `mge` | Logging (`MGE_LOG_*` macros, levels, categories, sinks) and assertions (`MGE_ASSERT`, `MGE_VERIFY`) |
| `CrashReport.h/.cpp` | `mge` | Reports of programs that die (#539): reason, stack, last log messages and notes, [below](#crash-reports--mgecorecrashreporth-539) |
| `Replay.h/.cpp` | `mge` | Records the input and the time of each frame, and plays them again (#537), [below](#replays--mgecorereplayh-537) |
| `serial/Reflection.h/.cpp` | `mge` | `Reflection`, `MGE_REFLECT`, `FieldCodec<T>`, `SerialContext`, `registerCoreComponents`: opt-in component reflection (#208, ADR 0007); `reflectRuntime(name).field(name, RuntimeFieldType, offset)` for runtime (C API) components by raw layout |
| `serial/Scene.h/.cpp` | `mge` | `saveScene` / `loadScene` / `instantiatePrefab`: JSON scenes and prefabs with entity remapping (#208); `dumpWorld` read-only inspection dump with component counts (#343) |
| `serial/SaveFile.h/.cpp` | `mge` | `writeSaveFile` / `readSaveFile` (versioned, CRC-32, atomic, migrations), `encodeBinary` / `decodeBinary`, `crc32` (#208) |
| `System.h/.cpp` | `mge` | `raiseOpenFileLimit()`: lifts the soft open-file limit to the hard one; `Application::run` calls it first (GPU drivers may hold a descriptor per allocation, #447) |
| `AssetManager.h/.cpp` | `mge` | `AssetManager`, `Handle<T>`, `AssetLoader<T, Staged>`, `AssetProgress`, `TextAsset`: typed, de-duplicated, reference-counted assets loaded on the JobSystem (main-thread finish within a frame budget), progress, hot reload (#219) |
| `AssetPack.h/.cpp` | `mge` | `AssetPack` (open/contains/read/paths), `writeAssetPack(sourceDir, output)`: the `mge pack` archive format (#219) |
| `dialogue/Dialogue.h/.cpp` | `mge` | `DialogueProgram` (Yarn-subset parser, `stringTable`), `DialogueRunner` (lines, options, commands, variables, localization, save/load), `DialogueValue` (#221, ADR 0009) |
| `Assets.h/.cpp` | `mge` | `assetPath(rel)` / `assetRoot()` / `setAssetRoot()` / `executableDir()`: cwd‑independent asset paths (env `MGE_ASSET_DIR` → exe dir → exe/../assets → source tree); `readAssetFile` / `assetExists` / `mountAssetPack` / `unmountAssetPacks` (packs first, #219), `setAssetSource` (last of all: the APK on Android, #387) |
| `FrameLimiter.h/.cpp` | `mge` | The FPS cap: `FrameLimiter` schedules each frame's end from the previous one (no drift, no catch-up bursts); `waitUntil` sleeps then yields for a precise wake-up |
| `Clock.h/.cpp` | `mge` | Time source: `SteadyClock` (real time), `ManualClock` (tests / deterministic headless runs, optional auto‑step) |
| `Time.h` | `mge` | App‑owned time state (`app.time()`): scaled/unscaled delta, fixed delta, interpolation alpha, totals, time scale |
| `Profiler.h/.cpp`, `ProfileSite.h`, `CpuTicks.h/.cpp` | `mge` | Per-frame CPU profiling instrumentation: `Profiler`, `ScopedTimer`, `MGE_PROFILE_SCOPE`, `MGE_PROFILE_SCOPE_AT` |
| `Allocations.h/.cpp` | `mge` | `totalAllocations()` / `threadAllocations()`: heap allocations through `operator new`, counted with `MGE_COUNT_ALLOCATIONS` (#494) |
| `ParallelSort.h` | `mge` | `parallelSort(jobs, vector[, less])`: `std::sort` shared out among threads (#497) |
| `ScratchVector.h` | `mge` | `ScratchVector<T>`: a temporary `std::vector` whose memory is reused, for code that runs every frame (#494) |
| `Json.h/.cpp` | `mge::json` | Minimal JSON reader/writer (`parse` → `Value` with typed fallbacks and line/column errors, `write` compact or indented) for data files (#216) |
| `2d/SpriteSheet.h/.cpp` | `mge` | `SpriteSheet` (grid or named frames, pivots, durations, `uv()`), `SpriteAnimation` (loop / once / ping-pong), `SpriteAnimator`, `parseAsepriteJson` (frame tags → animations) (#216) |
| `2d/Tilemap.h/.cpp` | `mge` | `Tilemap`: layers of Tiled-style tile ids (flip bits), runtime edits with dirty chunks, orthogonal / isometric / hexagonal projections, tilesets with animated tiles and properties, object layers, `autotileMask4`, `parseTiledJson` (.tmj) (#216) |
| `2d/Lighting2D.h/.cpp` | `mge` | Lights for 2D games (#529): components `Light2D` and `Occluder2D`, and `Lighting2D`: which lights reach which part of the view, their shadows, and `lightAt(point)`. Drawn by `Renderer2D::setLighting` ([graphics](../graphics/README.md)) |
| `2d/Rig2D.h/.cpp` | `mge` | 2D characters on skeletons (#534, [below](#2d-characters)): `Rig2D` (bones, pieces, skins, clips) and `RigPlayer2D` (plays them). Drawn by `drawRig2D` ([graphics](../graphics/README.md)) |
| `2d/DragonBones.h/.cpp` | `mge` | `loadRig2D`, `parseDragonBones`, `registerRig2DLoader`: reads them from the files of DragonBones |
| `ChaseCamera.h/.cpp` | `mge` | `ChaseCamera`: follows a vehicle from behind, with delay in the turns, a wider view at speed, look back and a collision probe (#511) |
| `CameraMotion.h/.cpp` | `mge` | `cameraNoise(CameraNoise::handheld(1, seed), seconds)` and `cameraShake(strength, seconds, duration)` → `CameraSway` (position, rotation in the axes of the camera): functions of the time, so replays and cutscenes repeat them (#547) |
| `Particles.h/.cpp` | `mge` | Particle emitters (shapes, curves, fixed pools, deterministic), `addParticleSystem`, presets (#213) |
| `Decals.h/.cpp` | `mge` | `Decal` component, `placeDecal`, `decalTransform`, `addDecalSystem` (lifetimes), `gatherDecals`: where decals are; `DecalSet` in mge_graphics draws them (#524) |
| `Water.h/.cpp` | `mge` | `WaterWaves`, `waterHeight`, `waterNormal`: the waves that `MeshRenderer::drawWater` draws, for what floats on them (#526) |
| `ReflectionProbe.h/.cpp` | `mge` | `ReflectionProbe` component, `gatherReflectionProbes`: where the probes are and what they cover; `ReflectionProbes` in mge_graphics takes their pictures (#526) |
| `ai/StateMachine.h` | `mge` | Hierarchical FSM template (enter/update/exit, parent transitions, initial children, `path()`) (#210) |
| `ai/BehaviorTree.h/.cpp` | `mge` | Behaviour trees (`bt::` composites, decorators, leaves), `Blackboard`, tracing (#210) |
| `ai/Perception.h/.cpp` | `mge` | Sight cones + line-of-sight hook, hearing (`NoiseEvent`), memory; utility scoring (#210) |
| `Localization.h/.cpp` | `mge` | String tables from CSV, `tr`/`trPlural` (CLDR plural rules), fallbacks, runtime language switch (#221) |
| `nav/GridPath.h/.cpp` | `mge` | Grid A* (`findGridPath`: costs from a function or an array, diagonal and corner-cutting rules, expansion limit, deterministic; `uniformCost` = Jump Point Search for maps where every free cell costs 1; `GridPathScratch` = reusable working memory, one per thread by default; `findGridPathAsync` on `app.jobs()`) (#231, #498). Internal: `nav/OpenList.h/.cpp` (buckets in the order of a priority queue), `nav/JumpPoints.h/.cpp`, `nav/GridSearch.h`, `Bits.h` |
| `nav/GridHierarchy.h/.cpp` | `mge` | `GridHierarchy` (HPA*, #518) for large grids that many paths are searched on: chunks of 32 cells with portals between them; `findPath`, `connected` (at once), `setCost` + `update` (looks only at the chunks around the changes), `findGridPathAsync`. Paths within 5 % of the best ones; on 1024 × 1024 cells 3 to 27 times faster than `findGridPath`. Where every free cell costs 1, `uniformCost` is about as fast and needs no map. Internal: `nav/HierarchySearch.h/.cpp`, `nav/AStar.h/.cpp`, `nav/GridScratch.h` |
| `nav/FlowField.h/.cpp` | `mge` | `FlowField` (Dijkstra from one or more goals → per-cell distance, next cell, direction; smooth `sample(position)`; `trace`) and `steering::` (`seek`, `arrive`, `separation`, `steer`) for many agents to one goal (#209) |
| `nav/HexGrid.h/.cpp` | `mge` | Hex grids in axial coordinates: `hexDistance`, `kHexDirections`, `hexesInRange`, `hexToPoint`/`pointToHex` (pointy/flat top), `findHexPath` (A*) (#209) |
| `nav/NavAgent.h/.cpp` | `mge` | `NavAgent` component + `addNavAgentSystem(world, field, NavGridMapping)` (Fixed phase): many agents follow a `FlowField` on x/z with separation, never entering blocked cells (#209) |
| `anim/Skeleton.h/.cpp` | `mge` | Skeletal animation (#201): `Joint{name, parent, rest, inverseBind}`, `Skeleton` (any joint order, evaluated parents first, `rootTransform`), `Pose`, `computeGlobalMatrices`, `computeSkinMatrices` (global × inverse bind), `blendPoses` (lerp + shortest slerp; weights 0/1 exact), `subtractPose`/`addPose` (what a pose adds to a reference, over another one; #544), `skinPosition` (CPU reference) |
| `anim/RootMotion.h/.cpp` | `mge` | Root motion (#371): `RootMotion` component (`Off/Translation/TranslationAndRotation`, joint, clips, scale), `accumulateRootMotion(rootMotion, animator)` per fixed step (crossfades blended); fed to controllers by `addRootMotionSystem` (mge_physics) |
| `anim/AnimatorPose.h/.cpp` | `mge` | Animator → skeletal pose (#349): `sampleAnimatorState` (clip or phase-matched blend space), `evaluateAnimatorLayer` (current state + crossfade), `evaluateAnimator` (all layers through `AnimatorLayer::jointWeights` masks, `maskFromJoint`, #350; `AnimatorLayer::blend`: instead of the layers below, or added to them, `LayerBlend::Additive`, #544); used by `updateSkinnedModels` |
| `anim/Ik.h/.cpp` | `mge` | Two-bone IK (#348): `solveTwoBoneIk(root, mid, end, target, pole)` → model-space `rootRotation`/`midRotation` + `reached` (law of cosines, pole picks the bend plane, unreachable targets stretch straight); `applyTwoBoneIk(skeleton, pose, rootJoint[, mid, end], target, pole, weight)` writes local rotations (weight 0 = untouched); procedural IK (#372): `applyLookAt` (angle limit, weight), `solveFabrik`/`applyFabrik` (bend limit), `applyFootPlacement` (game `GroundProbe`, pelvis drop, two-bone legs, slope alignment), `IkConstraints` component applied by `updateSkinnedModels` |
| `anim/Morph.h/.cpp` | `mge` | Morph targets (#368): `MorphTarget`, `applyMorphTargets`, `selectMorphTargets`, `MorphClip`/`sampleMorphChannel`, `MorphWeights` + `setMorphWeight`, `evaluateMorphAnimator` |
| `anim/Overlay.h/.cpp` | `mge` | `AnimationOverlay` (#541): clips and morph weights over the animator of a character, by source (game, cutscene, gesture, emotion, speech, eyes: the later ones win) and by joint; put on its root, `updateSkinnedModels` applies it. Clips can be added instead of replacing (`ClipPlay::blend`), and `addTurn` joins several turns of a joint (#544). `applyOverlay` for poses of your own |
| `anim/LipSync.h/.cpp` | `mge` | Mouths that follow a voice (#542): `VisemeTrack` (`*.visemes.json` of `mge lipsync`, Rhubarb's JSON, Amazon Polly's speech marks; `sample(time)` with coarticulation), `visemesFromText` (English, Spanish), `VisemeSet` (what each viseme does to morph targets, Oculus or ARKit, or to a jaw joint) and the component `LipSync` (`speak`, `follow(audio time)`, `setLevel` without a track) with `updateLipSync`/`addLipSyncSystem`, which write into the `AnimationOverlay` (source `Speech`) before `updateSkinnedModels` |
| `anim/Face.h/.cpp` | `mge` | Faces that act (#543): `FaceRig` (`*.face.json`, or `arkit()`: emotions as morph targets and turns of joints, visemes, targets that blink, eye joints) and the component `Face`: `feel("angry", 0.6f)` goes there from any mix, `blink()`, `gaze`; blinks and small glances by themselves, from a seed; `hold`/`release` for who directs it. `updateFaces`/`addFaceSystem`. For each target: animation, then emotion, then `LipSync`, then blinks |
| `anim/BodyGesture.h/.cpp` | `mge` | Gestures (#544): `BodyGesture` (a clip, whole or from a joint, usually added; or turns of joints over time), `GestureLibrary` (`*.gestures.json`, or `basic(head, shoulders)`: nod, shake, tilt, shrug; `useClips` tells it how long the clips take) and the component `BodyGestures`: `play("nod", 0.6f)` over whatever it does, several at once, `stop`, `playing`. `updateBodyGestures`/`addBodyGestureSystem`, before `updateSkinnedModels` |
| `anim/Attention.h/.cpp` | `mge` | Where characters look (#545): the component `Attention` with targets (`look("speaker", ben, attention::kSpeaker)`, a point, `forget`). It takes the one with the highest priority that it can see without turning around (`reach`), and goes there with the eyes first and the head later. `parts` share the turn from the back to the head, each up to its `limit`; `forSkeleton` finds them. `updateAttention`/`addAttentionSystem` before `updateFaces`; `updateSkinnedModels` turns the joints (`applyAttention`) after animation, overlay and IK. `hold`/`release`: a cutscene says where |
| `anim/SpringBones.h/.cpp` | `mge` | Hair, tails, ears and skirts that move by themselves (#550): the component `SpringBones` with `chains` (a joint and all those below it: `stiffness`, `damping`, `gravity`, `air`, `radius`, `maxDegrees`; `addChains(skeleton, "hair")` finds them by name) and `colliders` (spheres and capsules on the joints, `SpringCollider::between(skeleton, "neck", "head", 0.1f)`), `wind`, `strength`, `reset()` at a cut. `updateSkinnedModels` moves them last, after animation, IK and attention (`applySprings`), in steps of up to 1/60 s with the exact solution of a spring, so that they never explode; deterministic with even steps. The pose of the file is how they hang |
| `anim/Staging.h/.cpp` | `mge` | Characters that go to their marks (#546). `StageSet`: marks (position, facing, pose) and the floor, a `NavMesh`. `StageMoves`: what a character knows, shared: gaits, and poses with clips to enter, stay and leave (`useClips` measures how far each one goes, so that feet don't slide and it sits where the mark is). Component `Staging`: `walk`, `turn`, `stand`, `place`, `finish`, `stop`, `secondsLeft`; or `stageWalk(registry, entity, stage, "door")` and the like. `updateStaging`/`addStagingSystem` before `updateSkinnedModels`: it writes the `Transform` of the root and the overlay, both functions of the time since the order. `hold`/`release`: a cutscene says when. They look along +Z and don't avoid each other |
| `anim/Animator.h/.cpp` | `mge` | `Animator` state machine (#202): `AnimatorController` (float/bool/trigger parameters, layers of `AnimatorState`s with clip index, speed, loop and event markers; `AnimatorTransition` with conditions, exit time and crossfade), `update(dt)` → `events()` (once per marker crossing, also across loops and large steps), crossfade `weight()`, `addAnimatorSystem` (Fixed phase); pose-type independent |
| `anim/AnimationClip.h/.cpp` | `mge` | `AnimationClip` of `AnimationChannel`s (joint, translation/rotation/scale, step/linear/cubic-spline keys as in glTF), `clipTime` (loop/clamp), `sampleChannel` (bit-exact at keys), `samplePose` (#201), `rootMotionDelta` (#202) |
| `nav/NavMesh.h/.cpp` | `mge` | `NavMesh` (built in, no Recast): `build(positions, indices, {maxSlopeDegrees, weldDistance})` keeps walkable triangles, welds vertices and links shared edges; `findPath` = A* over triangles + funnel string pulling + raycast shortcuts → `NavPath{points, links}`; `addOffMeshLink` (jumps, ladders; one-way or both), `raycast` (line of sight), `findNearest`, `regionCount`; `findNavPathAsync`, `advanceAlongPath` (#209) |
| `nav/NavVolume.h/.cpp` | `mge` | `NavVolume` (#518): the free space of a box of cells, for what flies or swims. From a function (`solidQuery` of a voxel world plus an offset) or `fromTriangles`; `agentRadius`; free cells are joined into cubes of up to 16 a side, so open space costs next to nothing; `findPath` → `NavPath` for `advanceAlongPath`, `raycast`, `isFree`, `setSolid` + `update`, `findVolumePathAsync` |
| `Tween.h/.cpp` | `mge` | `Tween<T>` (from/to, `ease::Ease`, delay, loops, yoyo, `onComplete`), `Tweens` (`app.tweens()`: scaled or unscaled `TimeChannel`, applied through callbacks, updated before the Update phase), `HitStop` (freeze/slow time for a few frames) (#220) |
| `Sequence.h/.cpp` | `mge` | Scripted sequences as step lists: `wait`, `call`, `waitUntil`, `during(seconds, fn(t))`, custom `step`, loop; leftover time carries over (#220) |
| `EventBus.h/.cpp` | `mge` | Typed events (`app.events()`): `subscribe<E>`, `emit` (queued, delivered once per frame after `onUpdate` and before Render, emission + subscription order), `publish` (immediate), chained events capped at 8 rounds (#220) |
| `world/FloatingOrigin.h/.cpp` | `mge` | Large worlds (#224): `FloatingOrigin` (double world origin + float local coordinates; `update(registry, focus)` rebases root Transforms and calls listeners past a threshold, snapped shifts; `toWorld`/`toLocal`/`recenter`), `rebaseTransforms` |
| `world/WorldPartition.h/.cpp` | `mge` | Large worlds (#224): `WorldPartition` (cells to load/unload around a focus, nearest first, hysteresis), `partitionScene` (scene → cell scenes with cell-relative roots), `CellStreamer` (loads cell scenes on `app.jobs()`, instantiates them at the current floating origin, destroys unloaded cells) |


Tests: `tests/core/` → `mge_core_tests` (links only `mge_core`).


---

## Application runner – `mge::Application` + `mge::Module`

```cpp
#include <mge/core/Application.h>
#include <mge/platform/PlatformModule.h>   // only for windowed games

class MyGame : public mge::Application {
public:
    MyGame() : Application(makeConfig()) { addModule<mge::PlatformModule>(); }
protected:
    bool onInit() override { /* modules are ready (GL context exists) */ return true; }
    void onUpdate(float dt) override { /* ... */ if (done) requestStop(); }
    void onRender() override { /* draw; the platform module swaps buffers */ }
    void onShutdown() override { /* free GPU resources while the context exists */ }
};
mge::Application* mge::createApplication() { return new MyGame(); }
```

| Item | Behaviour |
|------|-----------|
| `ApplicationConfig` | `title`, `width`, `height` (used by `PlatformModule`), `headless` (a hint for the game: add no platform module), `maxFrames` (0 = unlimited), `tickRate` (60), `maxFixedStepsPerFrame` (5), `maxFrameTime` (0.25 s), `vsync` (true; applied by the platform's GL context or by `GpuModule`, not by the core) |
| `addModule<T>(args…)` / `getModule<T>()` | Register modules before `run()`. Lookup is by type (`dynamic_cast`); returns `nullptr` if absent |
| `run()` | Init modules in order (stop at the first failure) → game `onInit` → loop → game `onShutdown` → shut down **only the initialised** modules in **reverse** order. Returns 0, or 1 if any init failed |
| Loop | modules' `onFrameBegin` · (break if a module requested stop) · measure the frame with the `Clock`, clamp to `maxFrameTime` · **`onFixedUpdate(fixedDt)` 0..N times** · `onUpdate(scaledDt)` · `onRender()` · modules' `onFrameEnd` · wait out the FPS cap (`maxFps`) · `maxFrames` check |
| `setMaxFps(fps)` / `maxFps()` | The frame rate cap at run time (0 = unlimited; `ApplicationConfig::maxFps`, `MGE_MAX_FPS`) |
| `time()` / `setClock(clock)` | Read the app's `Time` (and `time().setTimeScale(s)`); replace the clock before `run()` |
| `requestStop()` | Ends the loop after the current frame. Called during `onInit` (or by a module's init), the loop never runs and shutdown follows directly |
| `setExitCode(code)` | Value `run()` returns after a normal shutdown (default 0). Headless checks use it to fail the process |
| `MGE_VSYNC` env | `0`/`1` overrides `config.vsync` (benchmarks: measure FPS without the monitor's limit); other values are ignored with a warning |
| `MGE_MAX_FRAMES` env | If `config.maxFrames == 0`, caps the frame count (invalid values are ignored with a warning). Used by CI to run real games for N frames |
| `Module` | `name()`, `onInit(app) -> bool`, `onFrameBegin(app)`, `onFrameEnd(app)`, `onShutdown(app)` (only if init succeeded) |

The core knows no concrete module. Platform and audio live in their own targets
(`PlatformModule`, `AudioModule`), so a program that adds none runs with no window, GPU or SDL.
Tests: `tests/core/test_application.cpp`.

---

## Input – `mge::InputState` + `mge::ActionMap`

```cpp
auto& platform = *getModule<mge::PlatformModule>();
platform.actions().bindAxis("MoveForward", mge::Key::W, mge::Key::S);
platform.actions().bind("Jump", mge::Key::Space);
platform.actions().bind("Jump", mge::MouseButton::Right);         // several bindings per action
// each frame:
if (platform.wasActionPressed("Jump")) { /* … */ }
float forward = platform.axis("MoveForward");                      // -1..1
mge::Vec2f look = platform.input().mouseDelta();
```

| Item | Behaviour |
|------|-----------|
| `InputState::beginFrame()` | Saves the previous key/mouse/gamepad button state and resets mouse delta, wheel, and committed text input. The platform module calls it before applying the frame's events |
| `isDown` / `wasPressed` / `wasReleased` | Level / pressed this frame / released this frame, for `Key`, `MouseButton`, and `GamepadButton` (up to `kMaxGamepads = 4` slots). Press + release within one frame leaves no edge |
| `gamepadAxis` / `gamepadStick` | Analog sticks (`[-1, 1]`) and triggers (`[0, 1]`) shaped by `GamepadDeadzones` (radial stick deadzone 0.15–0.95 + `ResponseCurve`, trigger deadzone 0.05; `setGamepadDeadzones`); ActionMap axes read these. `gamepadAxisRaw` = unshaped |
| `lastUsedDevice` / `lastUsedGamepad` | `InputDevice::KeyboardMouse`, `Gamepad` or `Touch`, whichever had the last real input (press, mouse motion, stick/trigger past half way) – for button prompts |
| `textInput()` / `textComposition()` | Committed UTF-8 text received this frame and active IME pre-edit composition (`TextComposition`) |
| `mousePosition()`, `mouseDelta()`, `wheel()` | Position persists; delta and wheel accumulate per frame |
| `clear()` | Releases all keys/buttons/axes and clears text input (focus lost; preserves gamepad connections) |
| `ActionMap::bind` / `rebind` / `unbind` / `serialize` / `deserialize` | Binds actions to `Key`, `MouseButton`, or `GamepadButton` (`InputBinding`) and axes to key pairs or `GamepadAxis` (`AxisBinding`), with runtime rebinding, `capturePressedInput()`, and line-based serialization |

Tests: `tests/core/test_input.cpp`.

---

## Touch and gestures – `<mge/core/Touch.h>` (#536)

`input.touches()` has the fingers on the screen, up to 10, in the order in which they began: `id`, `position` and `start` in
pixels of the window like the mouse, `delta`, `pressure`, and `began`, `ended`, `cancelled` for this frame. The first finger moves
the mouse, too (SDL does that), so menus made for the mouse work as they are.

```cpp
m_gestures.update(platform->input(), time().unscaledDelta(),
                  [&](const mge::Touch& touch) { return m_ui.wantsTouch(touch); }); // Those on the buttons aren't for the game
for (const mge::Gesture& gesture : m_gestures.events()) {
    if (gesture.type == mge::GestureType::Tap) select(gesture.position);  // gesture.taps == 2: a double tap
    if (gesture.type == mge::GestureType::Swipe) turn(gesture.direction()); // {1, 0} right, {0, -1} up…
}
const mge::TouchTransform& fingers = m_gestures.transform(); // This frame
camera.position -= fingers.pan / camera.zoom;
camera.zoom *= fingers.scale; // Pinch; and fingers.rotation
```

- `Tap`, `LongPress` (told while the finger is still down) and `Swipe` are for one finger; with a second one they become a pinch.
- A double tap is told as a tap, and then as another one with `taps == 2`: the first one doesn't wait.
- `GestureSettings` has the distances and times. They are in pixels of the window: `input` doesn't know how large those are, so on
  a screen with many of them multiply `slop`, `doubleTapDistance` and `swipeDistance` by the display scale.
- Sticks and buttons for the thumbs: `touchStick`, `touchButton` and a whole `TouchGamepad` in [the UI toolkit](../ui/README.md).
- At the desk, `MGE_MOUSE_TOUCH=1` or `platform->setMouseTouch(true)`: the left button is a finger and, with Ctrl held, there is a
  second one on the other side of the middle of the window, to pinch and turn. Tests inject `input.setTouch(id, x, y)` and
  `input.endTouch(id)`.

## Randomness – `<mge/core/Random.h>` (header‑only)

| Item | Use |
|------|-----|
| `Pcg32 rng(seed, stream)` | Fast, small, high‑quality generator: `nextU32()`, `nextFloat01()` ([0,1)), `nextBounded(n)` (unbiased), `range(min, maxExclusive)`, `chance(p)`. It's the reference PCG32, verified against pcg‑random.org's known‑answer vectors. Different `stream`s with the same seed are independent |
| `hash2i(x, z, seed)`, `hash3i(x, y, z, seed)` | Stateless coordinate hashes: same input → same value on every platform; neighbours are uncorrelated. Use them to seed per‑coordinate generators |
| `mix64(x)`, `splitmix64(state)` | 64‑bit mixers (`constexpr`); derive several seeds from one |
| `toFloat01(u32)` | u32 → float in [0, 1) using the top 24 bits |

Pattern: `Pcg32 rng(hash2i(worldX, worldZ, worldSeed), /*stream=*/1);`. Never use `rand()`.
Tests: `tests/core/test_random.cpp` (reference vectors, streams, bounds, χ² uniformity, hash
grid with no collisions).

---

## Geometry – `<mge/core/math/Geometry.h>`

| Type / function | Notes |
|-----------------|-------|
| `Aabb` | `min`/`max`; **empty by default** (min > max) so `expand`/`merge` build it up. `fromPoints`, `fromCenterExtents`, `center`, `extents` (half size), `size`, `contains` and `intersects` (both inclusive of the boundary) |
| `Sphere` | `contains`, and intersects a sphere or an `Aabb` (closest point) |
| `Plane` | `dot(normal, p) + d = 0`, unit normal; `fromPointNormal`, signed `distance` (positive on the normal side) |
| `Ray` | `origin` + normalized `direction`; `at(t)` |
| `Frustum::fromViewProjection(P * V, DepthRange)` | Gribb–Hartmann, 6 normalized planes pointing inward. `DepthRange::ZeroToOne` (default; the engine's projections, SDL GPU) or `MinusOneToOne` (OpenGL / `glm::perspective`): only the near plane differs. `contains(point)`, plus `intersects(Sphere / Aabb)`, which are conservative (may accept boxes just outside near corners) |
| `intersectRayAabb / Sphere / Plane / Triangle` | `std::optional<float>` distance `t ≥ 0`. Inside a box or sphere gives `t = 0`. Parallel → `nullopt`. The triangle test (Möller–Trumbore) is double‑sided |

Used for frustum culling through `CameraMatrices::frustum` (see Cameras below). Tests:
`tests/core/test_geometry.cpp`, `tests/core/test_camera.cpp`.

---

## ECS – `src/mge/core/ecs/`

```cpp
mge::Registry& registry = app.world().registry();
mge::Entity e = registry.create();
registry.add<mge::Transform>(e, mge::Transform{{0, 5, 0}});
registry.add<Velocity>(e, Velocity{1, 0, 0});              // any movable type is a component
app.world().addSystem(mge::SystemPhase::Fixed, "movement", [](mge::World& w, float dt) {
    w.registry().each<mge::Transform, Velocity>([dt](mge::Entity, mge::Transform& t, Velocity& v) {
        t.position += v.value * dt;
    });
});
```

| Piece | Behaviour |
|-------|-----------|
| `Entity` | 32‑bit index + 32‑bit generation. `destroy` bumps the generation, so stale handles fail `valid()`. Indices are recycled. `kNullEntity` is the null handle |
| `Registry` | `create`, `destroy` (removes all components), `valid`, `aliveCount`; per component type: `add` (replaces if present), `get`, `tryGet` (nullptr if absent), `has`, `remove`, `count` |
| Storage | One **sparse set** per type: dense contiguous arrays of entities and components, O(1) add/get/remove (swap‑and‑pop). Type ids come from a static counter. Runtime components (`RawPool`) use fixed 64-element aligned pages that never relocate, so pointers stay valid across `addRaw()` calls; removal (`removeRaw`/`destroy`) uses swap-and-pop and invalidates pointers to that component and to the one that was last in its pool |
| `view<A, B…>()` / `each<A, B…>(fn)` | Iterates the **smallest** pool and checks the others (pools looked up once per call). `fn(Entity, A&, B&…)` may modify components but must not add/remove these types during the iteration. Don't repeat a type in the list |
| `group<A, B…>()` | Keeps the entities with all of these together, for a much faster `each` over them: see below (#502) |
| `Transform` | `position`, `rotation` (quat), `scale`, `localMatrix()` (T·R·S) |
| `Parent` + `TransformSystem::update` | Computes `WorldTransform` (world = parent world · local), parents first. Invalid parents → root; cycles or depth > 256 → root + warning |
| `World` | `registry()` + systems per `SystemPhase` (Fixed / Update / Render), run in registration order. `Application` owns one (`app.world()`): **Fixed** runs in every fixed step before `onFixedUpdate`, **Update** before `onUpdate`, **Render** before `onRender` |
| `SystemAccess` (#496) | What a system reads and writes, for it to run at the same time as others: see below |

Benchmark (`bench/ecs_bench`, Release, this dev machine): 100k entities, `each<Position, Velocity>`
≈ **2.7 ns/entity**; create + 2.5 components ≈ 86 ns/entity. Tests: `tests/core/test_ecs.cpp`.

### Groups (#502)

`each<A, B>` looks every entity of the smallest pool up in the others: about 4 ns per entity. A group removes the lookup:

```cpp
registry.group<mge::Transform, Velocity>();   // once, at the start; false if one of them is in another group
registry.each<mge::Transform, Velocity>(...); // the same call as before: about 0.3 ns per entity
```

The pools of a group keep the entities that have all of its components at the front, in the same order, so `each` over exactly
those types (in any order) goes through the arrays from start to end. `groupSize<A, B>()` tells how many there are.

- Every other query, such as `each<A>` or `each<A, B, C>`, gives the same as before at the same speed, but the order of the
  entities of a grouped pool is another one. (No query promises an order, though it is the same on every run.)
- Adding or removing a component of the group moves up to two elements in **each** of its pools. So group what is visited
  every frame and seldom added or removed. A type can be in one group: choose the set that matters most.
- During `each` the callback may create and destroy entities and add and remove components, as without a group. The entities
  still to visit are then looked up one by one, so do it seldom in those loops.
- **How long pointers last.** The references of `add`, `get` and `each` were only good until the next add or remove of that
  type; in a group, until the next one of *any* of its types. For runtime components it is a real difference: the pointers
  of `addRaw`, `getRaw` and `eachRaw` survive additions (#176), except in a group (`groupRaw`), where adding a component to
  an entity that doesn't have it may exchange two elements. Get the pointer again after that. Pages still never move, so
  an old pointer is to another entity's component, not to freed memory.
- A system with a `SystemAccess` that adds or removes a component of a group has to write all of the group's (Debug builds
  assert it). One that only changes values doesn't.

### Systems at the same time (#496)

A system that says what it uses can run together with others of its phase, on any thread:

```cpp
world.addSystem(mge::SystemPhase::Fixed, "movement",
                mge::SystemAccess().reads<Velocity>().writes<mge::Transform>(), move);
world.addSystem(mge::SystemPhase::Fixed, "hunger", mge::SystemAccess().writes<Hunger>(), starve);  // at the same time
```

- Two systems wait for each other, in registration order, if one writes what the other one reads or writes. So the result is the
  same as in order. A system without a `SystemAccess` runs alone, on the main thread, between those before and after it.
- **The access has to be complete**: also components that it looks up in other entities, and whatever else it shares with other
  systems, with `readsShared(&object)` and `writesShared(&object)`. `readsRuntime`/`writesRuntime` are for components registered at
  run time. It can add and remove components of the types that it writes, but not create or destroy entities. Debug builds
  assert on what it does to the registry without having said so; nobody can check the rest.
- What needs the main thread, such as the GPU, the profiler, events or tweens, belongs in a system without a `SystemAccess`.
  `world.profiler()` is null while systems run together; each one is timed anyway, so their times can add up to more than the phase.
- `world.setDeterministic(true)`, or `MGE_DETERMINISTIC=1`, keeps everything in order on one thread: for rollback, replication and
  replays, where an access that isn't complete would only fail from time to time. `world.run(phase, dt)` by itself does so too.
- `world.jobs()` is for the loops inside a system, `mge::parallelFor(world.jobs(), …)` (#497): the `JobSystem` that runs the
  phase, or the application's. Null, for a loop on one thread, if there is none or the world is deterministic. The first call
  starts the threads of the application, so ask for it once there is enough work to share.
- Little work isn't shared out: threads only wake up for a phase that takes some 50 µs or more.
- Systems of the engine: those of `Animator`, `NavAgent`, root motion, `CollisionWorld`, the capsule character and both character
  cameras declare what they use. The voxel character, `PhysicsWorld` and Jolt don't, because they call the game's own functions or
  libraries, nor do particles, which destroy entities.

---

## Cameras – `<mge/core/ecs/Camera.h>`, `<mge/core/FlyController.h>`

Cameras are ECS components. They live in the core, so they're headless and testable without a GPU.

```cpp
mge::Registry& registry = world().registry();
mge::Entity camera = registry.create();
registry.add<mge::Transform>(camera);          // the camera looks down its local -Z, +Y up
registry.add<mge::Camera>(camera);             // perspective, 45°, near 0.1, far 1000, autoAspect

mge::FlyController fly({0, 20, 0});            // free fly + optional AABB collision
fly.update(dt, input);                         // CameraInput: move/look intents from the game's actions
fly.apply(registry.get<mge::Transform>(camera));

const mge::CameraMatrices m = mge::cameraMatrices(registry.get<mge::Transform>(camera).localMatrix(),
                                                  registry.get<mge::Camera>(camera), viewport());
renderer.setCamera(m.viewProjection);          // m.view, m.projection, m.position, m.frustum (culling)
```

| Item | Notes |
|------|-------|
| `Camera` | `projection` (`Perspective` / `Orthographic`), `fovY` (radians), `nearPlane`, `farPlane`, `orthoHeight`, `pixelSpace`, `aspect`, `autoAspect` |
| Projections | Z in **[0, 1]** (SDL GPU / Vulkan / D3D / Metal): `perspectiveRH_ZO`, `orthoRH_ZO`. NDC +Y is up |
| Pixel space | Orthographic with `pixelSpace = true`: (0, 0) is the **top‑left**, y grows downwards, 1 unit = 1 pixel (UI). A quad that is CCW in pixel coordinates is CW on screen |
| `cameraMatrices(world, camera, viewport)` | `view = inverse(world)`, `projection`, `viewProjection`, `position`, `frustum` (`DepthRange::ZeroToOne`) |
| `CameraSystem::update(registry, viewport)` | Sets `aspect` on every `autoAspect` camera; a zero viewport (minimised) keeps it. **The Application runs it before the Render phase**, so window resizes reach every camera with no game code |
| `Application::viewport()` / `setViewport()` | Size in pixels of the image being drawn. Starts at `config.width × config.height`; `GpuModule` updates it each frame from the swapchain |
| `FlyController` | Yaw/pitch from `lookX/lookY × sensitivity` (pitch clamped to ±89°), movement along the view (`speed`, `sprintMultiplier`), collisions axis by axis (X, Z, Y) against `halfExtents` around the position, so it slides along walls. `dt <= 0` (paused) does nothing. `apply(Transform&)` writes position + rotation |
| `CameraInput` | `moveForward`, `moveRight`, `moveUp` (−1..1), `sprint`, `lookX`, `lookY` (mouse pixels). Controllers never read keys, so they don't depend on the platform |

Replaces the legacy `Camera`/`Camera2D`/`Camera3D`/`FirstPersonCamera` of `mge_render` (#32), which
built OpenGL projections. Tests: `tests/core/test_camera.cpp`.

---

## Jobs – `<mge/core/Jobs.h>`, `<mge/core/TaskGraph.h>` (#56, #495)

Worker threads, for two kinds of work. **Background jobs** can take longer than a frame, such as generating a
chunk or loading a file:

```cpp
mge::JobSystem& jobs = app.jobs();                       // created on first use
std::future<int> result = jobs.submit([] { return heavyWork(); });
int value = result.get();                                // or poll: result.wait_for(0s) == ready
jobs.run([replay] { replay->save(); });                  // the same without a future: allocates nothing
jobs.waitIdle();                                         // until there are none left
```

And work that **somebody is waiting for**, which goes before it:

```cpp
// A loop, in blocks of 256 items
jobs.parallelFor(bodies.size(), 256, [&](std::size_t first, std::size_t last) {
    for (std::size_t i = first; i < last; ++i) bodies[i].integrate(dt);
});

// Different things at once
mge::JobGroup group(jobs);
group.run([&] { updateCrowd(); });
group.run([&] { updateParticles(); });
updatePlayer();                                          // meanwhile
group.wait();

// Things that wait for others: build it once, run it every frame
mge::TaskGraph frame;
const auto animate = frame.add([&] { updateAnimations(); });
const auto particles = frame.add([&] { updateParticles(); });
frame.add([&] { buildDrawList(); }, {animate, particles});
frame.run(&jobs);                                        // nullptr = in order, on this thread
```

| Item | Notes |
|------|-------|
| Threads | `hardware_concurrency − 1` (at least 1); the main thread stays for the game. `JobSystem(n)` sets it explicitly |
| `parallelFor(count, grain, fn)` | The blocks are the same however many threads there are, but not their order: if each one only writes what belongs to its items, so is the result. `mge::parallelFor(jobs, …)` takes a pointer, and runs the same blocks on this thread if it is null |
| Grain | A good block takes from some 5 µs to a tenth of the loop: enough for the cost of sharing it out not to matter, and enough blocks for all threads to finish at about the same time |
| Waiting | Whoever waits for a loop, a group or a graph does part of the work, so they can be nested and used in jobs. It only runs what it is waiting for: a thread in the middle of a block never starts another block of the loop outside it, and `thread_local` memory that it is using stays as it was |
| Order | A thread takes the newest job that it has added to a group itself, then the oldest one of another thread, and background jobs last, in order of arrival |
| Cost | With 4 threads of a 2.3 GHz server: a loop of 16 empty blocks 2–3 µs, a job of a group or a background job 1 µs, a task of a graph 0.6 µs, `submit` and `get` 11 µs |
| Sleeping workers | Waking one up takes from a few µs to some 50 µs, in a virtual machine. So workers look for work for 50 µs before they sleep (unless there are more threads than cores), and a loop or a graph only wakes up those that it needs, going by how long it took the last time and by how it goes |
| Allocations | None for a callable of up to 64 bytes: jobs reuse their memory. `submit` makes one, for the future |
| Exceptions | `submit`: in the future. `run`: logged. A loop, a group or a graph: the first one comes out of `parallelFor`, `wait()` or `TaskGraph::run()`, once the rest has finished; blocks that haven't started and tasks that wait for the one that failed don't run |
| Shutdown | `~JobSystem` lets running jobs finish, **drops** queued ones (their futures report `broken_promise`), and joins. `Application::run()` calls `waitIdle()` **before** `onShutdown`, so jobs never outlive the game data they use |
| Rules | Jobs must not touch main‑thread state without synchronisation. Copy what they need (e.g. `ChunkSnapshot`) or use const, stateless data (e.g. `TerrainGenerator::generate`). Blocks and tasks must not wait for each other: there may be a single thread. `waitIdle()` is not for jobs, which would wait for themselves |

`mge_core` links `Threads::Threads`. Tests: `tests/core/test_jobs.cpp` and `test_task_graph.cpp`, plus the
`tsan` CI job (ThreadSanitizer). Benchmarks: `mge_bench --filter jobs:`.

**Loops of the engine that share out their work (#497).** The result is bit by bit the same with any number of threads. The systems
do it by themselves when there are enough entities; the functions take a last parameter, `jobs`, which is null (one thread)
unless you give them `&app.jobs()` or `world.jobs()`:

| Function | System | Shares out from |
|---|---|---|
| `stepNavAgents` | `addNavAgentSystem` | 128 agents |
| `stepParticleEmitters` (takes `world.jobs()`) | `addParticleSystem` | 9 emitters; a single one stays on one thread |
| `updateSkinnedModels` (graphics) | none: call it with `world.jobs()` | what you decide. Characters with `IkConstraints::feet` stay on the calling thread, which runs the game's ground probe |
| `updateLodGroups`, `OcclusionBuffer::findVisible`, `RenderQueue::cull` (graphics) | none | what you decide |
| `SpatialHash::computePairs`, `PhysicsWorld::step`, `CollisionWorld::stepTriggers` (physics) | `addPhysicsSystem`, `addCollisionWorldSystem` | 256 bodies or colliders; only the search for pairs, the rest is on one thread |

---

## Logging – `mge::Log` + macros

```cpp
#include <mge/core/Log.h>
MGE_LOG_INFO("Audio", "Loaded ", path, " (", bytes, " bytes)");     // args joined with operator<<
MGE_LOG_ERROR("Shader", "Failed to compile ", file);
if (!MGE_VERIFY(window != nullptr, "no window")) return false;     // always evaluated, logs on failure
MGE_ASSERT(index < size, "index out of range");                    // Debug only; failure → handler (abort)
```

| Feature | Behaviour |
|---------|-----------|
| Levels | `Trace`, `Debug`, `Info`, `Warn`, `Error`, `Fatal` (+ `Off`). `Fatal` only logs – the caller decides how to stop. |
| Output | Default sink writes `[seconds] [LEVEL] [Category] message` to **stderr**, thread‑safe (mutex). |
| Runtime filter | `Log::setMinLevel(level)` – default `Trace` in Debug, `Info` in Release. Filtered messages don't evaluate their arguments. |
| Compile‑time filter | `MGE_LOG_COMPILE_LEVEL` (0 = Trace … 5 = Fatal). Default 0 in Debug, 2 in Release (`NDEBUG`): `MGE_LOG_TRACE/DEBUG` compile to nothing. Error/Fatal are never stripped. |
| Custom sink | `Log::setSink(fn)` (tests capture records; `nullptr` restores stderr). The sink runs under the log mutex – don't log from inside it. |
| JSON format | `MGE_LOG_FORMAT=json` (read once at startup) or `Log::setLogFormat(LogFormat::Json)` writes one JSON object per line to stderr: `{"category":"Gpu","level":"warn","message":"…","t":0.512}` – `t` is seconds since startup, `level` is lowercase, strings are escaped by `mge::json::write`, so quotes, backslashes and newlines round-trip through `json::parse`. `Log::formatRecord(record)` returns the line the default sink would write. |
| Assertions | `MGE_ASSERT(cond, msg...)` – Debug only; logs `Fatal` then calls `Log::setAssertHandler` handler (default `std::abort`). `MGE_VERIFY(cond, msg...)` – any build; returns `cond`, logs `Error` when false. |

Rule: engine and game code never use `std::cout`, `std::cerr`, `printf` or `exit()` – use the
macros and return errors to the caller.

---

## Crash reports – `<mge/core/CrashReport.h>` (#539)

```cpp
MyGame() {
    mge::installCrashReports({mge::userDataPath("Studio", "MyGame") / "crashes", "My Game 1.2"}); // As early as possible
    …
}
mge::setCrashNote("level", "The Cave"); // What helps to understand it. GpuDevice sets "gpu" itself.

// At the start: did it crash the last time? The newest first.
const auto reports = mge::findCrashReports(mge::userDataPath("Studio", "MyGame") / "crashes");
```

A report is a text file, `crash-<date>-<time>-<process>-<n>.txt`: the reason, the time, the build, the notes, the stack and the
last 64 log messages. It is written when the program dies, and at the first `MGE_LOG_FATAL` (not at the next ones, which are
often its consequences). `writeCrashReport(reason)` writes one whenever the game wants. Nothing is sent anywhere.

- **What it catches:** invalid memory, illegal instructions, division by zero, `abort()` and failed `MGE_ASSERT`s, exceptions
  that nobody caught (with their `what()`), and stack overflows of the main thread.
- **Then the program dies as before:** the handlers that were there are called after the report, so core dumps, debuggers and
  sanitizers go on working.
- The handler uses memory that was there before, and no locks: the crash may have been inside `malloc`.
- **The stack** has the file and the address in it, so games can be shipped without symbols. On Linux `mge crash <report>` turns
  them into functions and lines, with the program or, with `--binary`, the same build before it was stripped. On macOS:
  `atos -o <program> -offset <address>`; on Windows a debugger with the `.pdb`: `ln <program>+<address>`.
- The folder is made when there is something to write. The newest `maxReports` (10) are kept.
- `MGE_CRASH_DIR=<folder>` does it for any game, also for one that doesn't install them, and wins over the game's folder.

| Platform | Signals or system exceptions | Stack |
|----------|------------------------------|-------|
| Linux (glibc), macOS | yes | yes |
| Windows | yes | yes |
| Android, other C libraries | yes | no |

## Replays – `<mge/core/Replay.h>` (#537)

```bash
MGE_RECORD=bug.replay ./my_game     # Play until it happens. Works with any game, without code.
mge replay bug.replay               # Again, offscreen and as fast as it goes. Exit code 1: something else happened
mge replay bug.replay --show        # Again, to watch it
```

The file has the input (keys, mouse, text, gamepads) and the length of each frame, about 14 bytes when nothing is pressed. It is
written every second, so after a crash it has nearly everything that led to it. With the input the game does the same again,
**if nothing else decides what happens**:

```cpp
bool onInit() override {
    // What is different each time goes through the replay: this is the recorded one when it plays
    m_rng = mge::Pcg32(replay().value("seed", std::random_device{}()));
    // What is compared after each frame, for state outside of entities. By default: the Transform of every entity
    replay().setStateHash([this] { return mge::StateHash().add(m_score).add(m_ball.position).value(); });
    return true;
}
```

- `replay().divergedAt()` is the first frame that had another state; the log says it at the end, and `run()` returns 1.
- `record(file)` and `play(file, realTime)` do it from the game, in its constructor or in `onInit`: a "save the last game"
  option, a demo behind the title, or a ghost to race against (play it in a second, headless `Application`).
- **What the engine does for it:** the time of the frames is the recorded one, the window has the recorded size, and assets are
  finished in the frame that asked for them, in both runs.
- **What breaks it:** the date or `rand()` without `value()`, results of background jobs that the simulation uses in the frame
  where they arrive (like terrain that is streamed in under a body), what comes from the network, and values that the game asks
  of the window. Resizing the window isn't recorded.
- The recording needs the same build: other compilers and processors can round differently. As a test in CI, record with the
  same preset, or compare something coarser than floats.
- A game without `PlatformModule` that fills an `InputState` of its own gives it with `replay().setInput(&input)`.

| Variable | |
|----------|-|
| `MGE_RECORD=<file>` | Records |
| `MGE_REPLAY=<file>` | Plays, in real time |
| `MGE_REPLAY_FAST=1` | With `MGE_REPLAY`: as fast as it goes, without vsync |

## Time – fixed timestep (`mge::Time`, `mge::Clock`)

Each frame the loop measures the real frame time with the app's `Clock` and clamps it to
`maxFrameTime` (0.25 s). It multiplies by the time scale and adds the result to an accumulator.
`onFixedUpdate(fixedDt)` then runs once per whole `1 / tickRate` in the accumulator, up to
`maxFixedStepsPerFrame` (5) times. Any extra backlog is **dropped**, which prevents the
"spiral of death".

| Use | For |
|-----|-----|
| `onFixedUpdate(fixedDt)` | Deterministic simulation (physics, gameplay rules): the same `fixedDt` every call, independent of FPS |
| `onUpdate(dt)` | Per‑frame logic with the **scaled** delta (camera, input, streaming). 0 while paused |
| `time().unscaledDelta()` / `unscaledElapsed()` | Real time: UI, animations that keep running while paused, FPS |
| `time().alpha()` | `[0, 1)` progress towards the next fixed step, to interpolate rendering between simulation states |
| `time().setTimeScale(s)` | 1 = normal, 0 = pause (no fixed steps, scaled delta 0), 0.5 = slow motion. Negative values clamp to 0 |
| `time().frameCount()`, `fixedStepCount()`, `elapsed()` | Counters (`elapsed` is scaled time) |

Determinism: `setClock(std::make_unique<ManualClock>(1.0 / 60.0))` makes every frame last exactly
1/60 s. Same inputs then always give the same number of fixed steps and the same state. The
accumulator uses `double` with a 1 ns tolerance, so a step isn't lost to rounding when summing,
say, 4 × 1/240 s.

Tests: `tests/core/test_time.cpp` (frame‑rate independence, accumulation and alpha, the step cap,
pause, determinism).

---

## Profiling instrumentation – `mge::Profiler`

CPU execution times aggregated per frame by scope name. Each `Application` owns a single `Profiler` instance (`app.profiler()`; no singletons).

```cpp
#include <mge/core/Profiler.h>

void doWork() {
    MGE_PROFILE_SCOPE(app.profiler(), "doWork");
    // ...
}
```

- **Thread safety:** Restricted to the main thread only (`MGE_ASSERT` asserts `std::this_thread::get_id() == mainThreadId`).
- **Cost (#500):** two reads of the CPU's counter (`CpuTicks.h`: the time-stamp counter on x86-64, `cntvct_el0` on ARM64, `steady_clock` elsewhere) and about 2 ns around them, 15–25 ns per scope in all. `endFrame()` turns ticks into ms with the length of that same frame. Each `MGE_PROFILE_SCOPE` looks its literal up once per profiler and allocates nothing afterwards. A name built at run time is looked up every time, unless a `ProfileSite` is kept with it: `MGE_PROFILE_SCOPE_AT(profiler, name, site)`, as `World` does for its systems.
- **Metrics:** Each `Entry` contains `name`, `lastMs` (last frame duration), `averageMs` (exponential moving average with $\alpha = 0.1$), `maxMs` (worst time over the last ~2 seconds / 120 frames), `calls` (call count in the last frame), and `depth` (nesting level).
- **Options & Controls:**
  - CMake option `MGE_PROFILING` (default `ON`): when `OFF`, `MGE_PROFILE_SCOPE` expands to nothing while preserving the `Profiler` class.
  - Environment variable `MGE_PROFILE=0` disables profiling at runtime (`config.profiling = false`).
  - CMake option `MGE_TRACY` (default `OFF`): when `ON`, fetches Tracy Profiler, enables `TRACY_ENABLE`, emits `ZoneScopedN(name)` in `MGE_PROFILE_SCOPE` (requiring string literals; `MGE_PROFILE_SCOPE_AT` takes any name), and marks frame boundaries with `FrameMark` in `Profiler::endFrame()`.
- **Heap allocations (#494):** with the CMake option `MGE_COUNT_ALLOCATIONS` (default `OFF`, `ON` in the `dev` and `ci` presets) the global `operator new` is replaced by one that counts. `Entry::allocations` has those of the main thread in the last frame (scopes inside included) and `frameAllocations()` those of every thread; `DebugOverlay` and `mge inspect` show both. When `OFF` they are always 0 and cost nothing. The engine's systems allocate only while they warm up (`tests/physics/test_steady_state.cpp` checks it); for a temporary list in code that runs every frame, use `ScratchVector<T>`.
- **GPU times (#530):** `MGE_GPU_TIMING=1` or `mge inspect --gpu` adds a `gpu.` line for each pass ([how](../gpu/README.md#gpu-times-530)). `add(name, site, ticks, allocations, calls)` takes anything measured elsewhere.

## 2D characters
`<mge/core/2d/Rig2D.h>`, `<mge/core/2d/DragonBones.h>` (#534): cut-out characters that move with bones instead of frame by frame.
Pixels with y down, angles in radians, clockwise.

```cpp
std::optional<mge::Rig2D> file = mge::loadRig2D("rigs/fox_ske.json"); // Or assets().load<Rig2D>(...)
auto rig = std::make_shared<const mge::Rig2D>(std::move(*file));      // One for all the foxes
mge::RigPlayer2D fox(rig);                                            // Each of them; also a component

fox.play("run");                       // Blends from what it was doing
mge::RigPlay2D over;
over.layer = 1;
fox.play("wave", over);                // Over it, only what this clip moves, until it ends
fox.update(dt);                        // Or addRig2DSystem(world) for components
if (fox.fired("step")) playStep();     // Events of the clips
```

- **Layers.** 0 is the whole body. The others leave by themselves at the end of a one-shot clip; `joint` limits one to an arm.
- **Goals.** `setGoal("head", goal)` turns a joint to a point after the clips: `facing` is what looks there and `maxTurn` how far
  it may go. With `twoBones`, the parent turns too and the tip gets there: arms that reach, feet on the ground.
- **Pieces.** `setSkin`, `setPiece("hand", "sword")` (any piece of the rig, `""` = nothing) and `setColor`, over what the clips do.
- **Joints.** `jointMatrix("hand")` and `jointTip` say where things are, for what it holds. They are in the rig's space:
  `combine2D(place, matrix)` for the world, and `inverse2D` for the way back.
- **Without a player.** `sampleRig`, `blendRigPoses`, `applyRigGoal` and `rigJointMatrices` are the parts of it; `evaluateRigAnimator`
  takes the pose from an `Animator`, for games that have their states in an `AnimatorController`.

The files are those that [DragonBones](https://github.com/DragonBones) exports as JSON (data 4 and 5): `hero_ske.json`, `hero_tex.json`
and `hero_tex.png`. What the importer leaves out, with one warning, is listed in `DragonBones.h`: armatures inside slots, sheared
bones, blend modes and a few more. A rig can also be built in code: `Rig2D` is plain data, and `finish()` checks it.
