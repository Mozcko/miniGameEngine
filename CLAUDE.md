# CLAUDE.md – context for AI assistants

Read this first. Deeper docs: `README.md` (index), `docs/ARCHITECTURE.md`, `docs/KNOWN_ISSUES.md`,
and a `README.md` inside every folder of `src/` and `assets/`.

## Direction (read before changing anything)
- Goal: **headless C++ core** + optional modules; games built from **pure math/code** *or* with regular asset files
  (both supported; ADR 0004). Full plan: `docs/ROADMAP.md` (milestones M0–M14 and the release plan; epics #68–#76, #101, #107,
  #164, #189, #199, #190, #340, #341 on Mozcko/miniGameEngine). **M0–M10 + 1.0.x polish are done = release 1.0.x (engine MVP, package,
  templates, `mge` CLI and wizard, C API and Python bindings). Current release 2.1.1 (fixes; 2.1.0 M14: WebAssembly for the headless part, and phones; 2.0.0 M20: interactive films; 1.9.0 M19: content, accessibility and platform services; 1.8.0 M18: scalable rendering; 1.7.0 M17: physics and gameplay; 1.6.0 M16: performance; 1.5.0 a frame rate cap; 1.4.0 the ThirdPersonCamera rises over walls; 1.3.1–1.3.2 fixed local lights); 1.3.0 = all of M13 (#340: frame capture, `mge snapshot`/`validate`/`inspect`, hot reload,
  PBR + IBL, shadow atlas, SSAO, SMAA, LOD/occlusion, morph targets, blend spaces, root motion, IK, audio buses, networking at scale);
  1.2.0 = all of M11 (#199: glTF, animation, collision, UI, saves,
  navigation, lighting/shadows, post-processing, assets, dialogue, Jolt, large worlds, networking, the 3D and 2D vertical slices)
  plus M12 languages (Rust, C#, Lua) and Python wheels. Next: M12 leftovers (#190: first PyPI upload). No visual editors.** Version lives in `project(... VERSION)`; every finished milestone
  gets a release (numbers: `docs/ROADMAP.md`, "Release plan"), with a pushed tag `vX.Y.Z` (templates and FetchContent fetch it) and a CHANGELOG entry.
- **GPU API: SDL3 GPU API (Vulkan/Metal/D3D12). Never add OpenGL** – the GL renderer was deleted in #40. Platform is SDL3.
- Workflow & conventions: `CONTRIBUTING.md` (branch `type/<issue>-slug`, conventional commits, one issue
  per PR with "Closes #N", merge only when CI is green). Decisions: `docs/adr/` (0001 SDL3 GPU,
  0003 headless core, 0004 procedural‑first/assets optional – supersedes 0002, 0005 wizard TUI, 0006 language bindings, 0007 scene/save formats, 0008 immediate-mode UI, 0009 dialogue, 0013 PBR materials, 0014 narrative module, 0015 own rigid-body solver, 0016 WebAssembly) – supersede with a new ADR, never edit accepted ones.

## What this is (current state)
- C++17 mini game engine: **SDL3** (window/input/events/audio), **SDL3 GPU API** (Vulkan today; Metal/D3D12 later) for
  rendering, GLM math, stb_image (textures). OpenGL/GLEW were removed in #40. Linux/Fedora dev box, CMake build. SDL3 is
  used from the system (`SDL3-devel`) or built from source via FetchContent (pinned 3.4.18).
- Showcase: `game/SandboxApp.cpp` – zero‑asset voxel sandbox on `mge_voxel` + `mge_physics` (16³ chunks with LOD rings; noise
  terrain with biomes and caves, trees/flowers, animated water/lava; procedural atlas, sky and day/night; walk/fly character,
  block break/place, thrown rigid bodies; synthesized SFX and music; HUD + F1 profiler overlay). Second demo:
  `examples/sdf_glide` (SDF raymarched game). Guide game: `examples/guide_game` (walkthrough of `docs/GUIDE.md`).
  Narrative slice: `examples/noir_room` (#417: hotspots, ShotDirector, stealth, inspection, timed choices, StorySave). Cinematic one: `examples/last_train`
  (M20: two code-only characters `People.cpp`, cutscene and script embedded; `LAST_TRAIN_START=<section>:<seconds>`).
- Code comments, log messages, test names and docs are in **English** (#236).

## Build & run
```bash
cmake --preset dev && cmake --build --preset dev   # Debug + warnings → build/ (also: release, ci)
scripts/run.sh               # build + run from anywhere (or ./build/sandbox, or --target run)
```
Faster than `release` (#504, `docs/BUILDING.md`): `release-lto` preset, `scripts/pgo.sh` (profile from `mge_bench`; best with Clang), `-DMGE_NATIVE=ON`;
flags in `cmake/MgeSpeed.cmake`.
Must build **warning‑free** (`-Wall -Wextra -Wshadow`; CI uses `-Werror` via the `ci` preset). Default build type is Release. CI: GitHub Actions (`.github/workflows/ci.yml`, GCC + Clang, `ci` preset) must be green before merging.
Sanitizers: `asan` preset (ASan+UBSan; locally use Clang – GCC's libasan isn't installed here); `tsan` preset (ThreadSanitizer, clang, headless modules).
WebAssembly (#386, ADR 0016): `wasm`/`wasm-threads` presets, `scripts/wasm.sh` (needs emsdk; headless modules only, tests in Node.js; `cmake/MgeWasm.cmake`). Its
libc++ is that of macOS: finds missing includes from Linux. Without threads `JobSystem` runs jobs where they are added (`kNoThreads`, `kHasThreads`); tests of two threads
at once: `TEST_CASE("…" * mge::test::needsThreads())` (`tests/Threads.h`).
Phones (#387, `docs/MOBILE.md`): `mge android [--target x]` copies `templates/android` (Gradle; SDL's Java from the same archive as the engine's SDL: change version and
hash in both) into `<project>/android`; `mge_add_game` makes `lib<name>.so` there and an app on iOS; `cmake/MgeMobile.cmake`. `__ANDROID__`: `Main.cpp` (`SDL_main`), log to
logcat, `setAssetSource` = the APK (so loaders must use `readAssetFile`). `GpuDevice::fullFeatures()` false = no depth clamp, anisotropy or `GpuScene` (`MGE_GPU_MINIMAL=1`).
`ui::TouchGamepad` → gamepad of `InputState`; `platform->safeArea()`, `setTouchMovesMouse`, `setBackgroundCallback`. CI: `.github/workflows/mobile.yml`.
Smoke tests (CTest): `examples/headless_smoke` (no modules, 1000 frames), `examples/platformer2d` (the 2D path, #45), `sdf_scene`,
`sdf_glide`, `guide_game` and the sandbox 120 frames offscreen (label `gpu`, uses `MGE_MAX_FRAMES`).
CI jobs: gcc, clang, sanitizers, tsan, core-only, lint, **bench** (warns on regressions vs main), **size** (report only: warns above
`cmake/size-budget.txt`, never fails), **zero-asset** (games run from an empty dir, `strace` proves no `assets/` access), **package** (install +
find_package and FetchContent consumers), **templates**, **cli**, **wasm** (only warns). Packaging jobs install SDL3 with `scripts/ci-install-sdl3.sh`.
Tests: doctest + CTest in `tests/` (`ctest --preset dev`), headless – no GPU/display needed.
No globbing: every target lists its sources explicitly – add new files to that target's CMakeLists.txt.

## Layout & targets
- `src/mge/<module>/` = one static lib each: `mge_core` (headless, **no SDL/GPU** – CI `core-only` job
  builds it with `-DMGE_BUILD_MODULES=OFF`, together with the headless `mge_procgen`/`mge_voxel`/`mge_physics`/`mge_synth`/`mge_gameplay`),
  `mge_physics` (headless: swept voxel collision, character controller, rigid bodies), `mge_platform` (PlatformModule),
  `mge_gpu` (GpuModule, SDL3 GPU), `mge_graphics` (Texture2D, MeshRenderer), `mge_synth` (headless audio: Mixer, samples), `mge_audio` (AudioModule: the mixer on the SDL audio device), `mge_video` (optional: video files), `mge_services` (headless: achievements, cloud files; Steam with its SDK), `mge_main` (main(), core‑only).
- Each engine library provides an alias `mge::<module>` (e.g. `mge::core`, `mge::platform`, `mge::main`). Out-of-tree consumers use the
  installed package (`-DMGE_INSTALL=ON`, needs a system SDL3; `find_package(mge 2.0)`) or `FetchContent` (`GIT_TAG v2.1.1`)
  (#103, `docs/USING_THE_ENGINE.md`, sample `samples/consumer`). Install rules: public headers listed per module with
  `mge_install_headers(<module> …)`; new modules must be added to `MGE_EXPORT_TARGETS` (src/mge/CMakeLists.txt) and mgeConfig.
- `tools/mge/` = the `mge` CLI (`mge_cli_core` lib + exe; Linux, macOS, and Windows; prints with std::cout – the only place
  allowed) and its `wizard/` (pure `WizardModel` + `TerminalView`). Tests: `tests/cli/` (+ golden file trees in
  `tools/mge/tests/golden/`, `MGE_UPDATE_GOLDEN=1`).
- `game/` = `sandbox_world` lib (SandboxBlocks/SandboxTerrain/SandboxSounds on `mge_voxel`, headless; namespace `sandbox`) + `sandbox` exe (written to the build dir root).
- Tests: `tests/<module>/` → `mge_<module>_tests` (core, procgen, synth, voxel, physics, platform, audio, gpu), `tests/render` →
  `render_tests` (goldens), `tests/game/` → `game_tests`, `tests/examples/` → `platformer_tests`, `sdf_glide_tests`.
- Explicit source lists per target CMakeLists (no globbing) – add new files there.

## Architecture in 10 lines
1. `src/mge/app/Main.cpp` (`mge_main`) owns `main()` → `mge::createApplication()` (game) → `return app->run()`.
2. `mge::Application` (core, `<mge/core/Application.h>`) = runner + `Module`s. The game adds modules in its
   ctor (`addModule<PlatformModule>()`, `addModule<AudioModule>()`); none = headless. Config: `ApplicationConfig`.
3. `run()`: modules `onInit` in order → game `onInit()` (bool) → loop { modules `onFrameBegin` (Platform polls
   SDL, QUIT → stop, event callback), `onUpdate(dt)`, `onRender()`, modules `onFrameEnd` (swap) } → game
   `onShutdown()` → initialised modules `onShutdown` in reverse. Returns 0 / 1 (init failed).
4. Time (#12): `onFixedUpdate(fixedDt)` at `tickRate` (max 5/frame), `onUpdate(scaledDt)`, `app.time()` (alpha,
   unscaled delta, `setTimeScale`). `setClock(make_unique<ManualClock>(1/60.))` = deterministic. No static `Time`.
   Game stops with `requestStop()`. Input (#15): core `InputState`/`ActionMap` (`<mge/core/Input.h>`), owned by
   `PlatformModule` (`actions()`, `wasActionPressed`, `axis`, `setCursorLocked`); camera controllers take a `CameraInput` struct.
   `setEventCallback` is only for window events (resize/focus).
5. No static singletons left (input, time and audio are owned by the app/modules; `AudioManager` was removed in #46).
6. Rendering = SDL3 GPU (`mge_gpu` + `mge_graphics`): `device.uploadMesh(MeshData)` → `GpuMesh` (`GpuVertex{pos, normal, color, uv}`),
   `MeshRenderer::begin/setCamera/draw/end` (opaque, then transparent).
7. Shaders are GLSL compiled to SPIR‑V at build time and embedded (`mge_add_shaders`); no shader files at runtime, except
   hot reload (#361, `MGE_SHADER_HOT_RELOAD`, on in dev/ci presets): saved shaders are recompiled and pipelines swapped in place.
8. `Texture2D` (move‑only) from file or pixels; stored flipped so engine UVs stay GL‑style (v up, (0,0) = image bottom‑left).
9. Cameras (core, #32): ECS `Camera` component + `Transform`; `cameraMatrices(world, camera, viewport())` (Z in [0,1], `.frustum` for culling);
   `CameraSystem` sets `autoAspect` from `Application::viewport()` (set by GpuModule) before the Render phase; `FlyController` = free‑fly
   spectator camera (core); the player is a `CharacterController` (mge_physics, see Physics).
10. Game rendering: `RenderQueue` (#31) → passes Opaque, Cutout (alpha test, leaves/plants), Transparent (blend, no depth write);
   opaque/cutout front‑to‑back, transparent back‑to‑front. Blocks choose their pass with `BlockDesc::layer` (`RenderLayer`).
   Lighting (#33): `renderer.setLighting(Lighting)` (sun + hemisphere ambient + linear fog; default `Lighting::unlit()`),
   `setCamera(viewProjection, cameraPosition)`. Shaders share lighting, SDF, and raymarching libraries via `#include` (#36).
   Local lights (#212): `PointLight`/`SpotLight` components (core) → `gatherLocalLights(registry, lights)` →
   `renderer.setLocalLights(lights)`, any number (#520): at the first draw after `setCamera`, `LightClusters` (`light_clusters.comp`, own command
   buffer, `cmd.submitBefore`) lists them per cluster of the core `LightGrid` (16×9×24, ≤ 126 each); pixels read their cluster (`MGE_LOCAL_LIGHTS` in
   `lighting.glsl`, fragment storage buffers 15/16, falloff (1 − (d/range)²)²). Change `LightGrid.cpp` and the shader together.
   Decals (#524): core `Decal` component (+ Transform; box, projected along −Z), `placeDecal(registry, decal, point, normal, angle)`, `addDecalSystem`; graphics
   `DecalSet` (`setMaterial(name, {&albedo, &normal, …})`, `update(registry)` before `begin`) + `renderer.setDecals(&set)`: listed per cluster like the lights
   (a second `LightClusters`), blended into colour/normal/roughness by `mge/decals.glsl` before lighting (all mesh passes; `MeshMaterial::receivesDecals`).
   C: `mge_decal_*`. Example `examples/target_range`.
   Terrain (#525): headless in mge_procgen `Heightfield(samples, spacing, origin)` (`addNoise/generate/assign/fromImage`, brushes `raise/flatten/smooth`,
   `height/normal/raycast`, `changes()`), `SplatMap::over(field)` (8 layers; `apply(field, {SplatRule…})`, `paint`), `TerrainLod` (CDLOD patches: change it and
   `terrain.vert` together); collision `MeshCollider::fromHeightfield(field)` (shared_ptr, follows edits; wake sleeping bodies); mge_graphics `Terrain`:
   `setHeightfield/setSplatMap/setLayer`, `update(&jobs)` before `begin`, `renderer.draw(terrain)`, `pass.draw(terrain, camPos)`. C: `mge_terrain_*`.
   Example `examples/highlands`.
   Water and reflections (#526): `renderer.drawWater(mesh, model, WaterMaterial, time)` after opaque (needs a readable target: `beginScene` or a RenderTexture);
   headless `waterHeight/waterNormal(WaterWaves, xz, time)` (`Water.h`: change it and `water.glsl` together). `ReflectionProbe` component (+ Transform; box),
   `ReflectionProbes::update(renderer, frame, registry, draw, castShadows)` before `SceneViews::render` + `renderer.setReflectionProbes(&probes)`;
   `renderer.setScreenReflections(ScreenReflectionSettings)` (last frame's image). Order in `mge/reflections.glsl`: screen, smallest probe, environment.
   Every shader with mesh lighting takes the resources of `detail/MeshFragment.h` (15 samplers, 4 storage and 4 uniform buffers).
   C: `mge_renderer_draw_water`, `mge_reflection_probe_*`, `mge_renderer_set_screen_reflections`. Example `examples/lagoon_hall`.
   Volumetric fog (#527): `renderer.setVolumetricFog(VolumetricFogSettings, time)` (`VolumetricFog`: `fog_scatter.comp` → `fog_integrate.comp` at the first draw
   after `setCamera`, view cells with quadratic depth slices); every 3D shader reads it with `mge/fog.glsl` (`applyFog`; new ones define
   `MGE_FOG_VOLUME_BINDING`). C: `mge_renderer_set_volumetric_fog`. Example `examples/misty_chapel`.
   Instancing (#214): `InstanceBuffer` (`add`/`addCulled(frustum, mesh, model)` → `upload()` before `begin`) +
   `renderer.drawInstanced(mesh, instances, first, count, texture, pass)` (`mesh_instanced.vert`, 96-byte `MeshInstance` in a
   vertex storage buffer); `batchQueue(queue, instances.instances())` + `renderer.submit(batches, instances)` instances a RenderQueue.
   GPU-driven (#521): `renderer.setGpuScene(&scene)` (+ `shadowMap.setGpuScene`) sends `submit(queue)` through a `GpuScene`: opaque and cutout
   items without morphs become persistent objects (matched by `DrawItem::sequence`, only changes uploaded), culled per camera by `scene_*.comp`
   (frustum, then a depth pyramid of this frame's large occluders) into one multi-draw per batch; retained API `add/setModel/remove` +
   `renderer.submit(scene)`. Same image as the CPU path (`tests/render/test_gpu_scene.cpp`). C: `mge_renderer_set_gpu_driven`.
   Crowds: `drawSkinnedInstanced(mesh, palette, firstJoint, jointCount, instances, first, count)` – instance i posed by joints
   `firstJoint + i * jointCount` (add one pose per instance to the palette, in order); also on `ShadowPass`.
   Shadows (#211): `ShadowSettings` (off by default) → `computeShadowCascades(view, fovY, aspect, near, sunDir, settings)` (core,
   sphere-fitted, texel-snapped) → `ShadowMap::render(cmd, cascades, [&](ShadowPass& p){ p.draw/drawSkinned/drawInstanced/submit })`
   before `renderer.begin` (glTF: `pass.submit(queue)` + `drawSkinnedModels(registry, pass, palette)`), then
   `renderer.setShadows(&shadowMap)`; mesh shaders do 3×3 PCF (`MGE_SHADOWS` in `lighting.glsl`; SDF unshadowed). Sandbox: F5.
   Local shadows (#212, #365): `render(cmd, cascades, casters, localLights, cameraPos)` shadows the `castsShadow` lights (best
   `ShadowSettings::localLights` by range/distance, `ShadowAtlasAllocator`) in an atlas layer of `atlasTiles`² tiles (spot 1 tile,
   point 6 cube faces; `pass.spot()`, `pass.light()`, `pass.face()`); the same lights in `setLocalLights` are shadowed.
   PBR (#363, ADR 0013): `MeshMaterial::pbr(metallic, roughness, emissive)` or `shading = Shading::Pbr` (default Lambert = the
   procedural look) + optional `metallicRoughness/normal/occlusion/emissiveTexture` maps and `doubleSided`; GGX in `lighting.glsl`,
   fragment body in `mge/mesh_shading.glsl`; no vertex tangents (derivative frames). `uploadModel` maps glTF materials onto it.
   Samplers (#407): `MeshMaterial::sampler` (base colour; default nearest + clamp = unchanged look) / `mapSampler` (PBR maps) =
   `TextureSampler{filters, mipmaps, maxAnisotropy, wrapU/V}` (`linearRepeat()`; cached per key in MeshRenderer); mip chains with
   `Texture2D::fromPixels/fromFile/fromMemory(…, TextureOptions{keepCpuCopy, mipmaps})`; `uploadModel` maps `GltfSampler`s (none = default).
   IBL (#364): `EnvironmentMap env(device)` → `env.update(cmd, sky)` per frame (budgeted rebakes) or `bake`/`bakeEquirect`/
   `loadHdr` (compute: sky cube, irradiance, GGX-prefiltered mips, GPU BRDF LUT) → `lighting.environment = &env` replaces the
   hemisphere ambient in mesh shading (`MGE_ENVIRONMENT`; sky radiance shared via `mge/sky.glsl`).
   Several cameras (#528): `SceneViews::render(renderer, SceneFrame, {SceneView{camera, texture | rect, mirrored, layers}…}, draw, castShadows)`: textures
   first, then the window's views in one pass, a shadow map each. Core `View.h`: `splitScreen`, `viewCamera(registry, entity, size)`, `mirrorCamera`.
   `RenderTexture` (`begin(cmd, texture, clear)` … `end()`, `finish(cmd)`, `texture()`). C: `mge_view_*`, `mge_render_texture_create`; the C and Python
   frame ends go through it (`Views.cpp`). Mesh, line and particle pipelines clip at near/far (`GraphicsPipelineDesc::depthClip`); shadow maps clamp. Example `examples/split_screen`.
   Post-processing (#215): `PostProcess post(device, swapchainFormat)`; scene renderers use `PostProcess::kSceneFormat` (RGBA16F);
   per frame `post.beginScene(w, h)` → render into it at `sceneWidth/Height` (render scale) → `post.apply(cmd, swapchain, time)` → UI.
   `PostSettings` (bloom, `Tonemap::Aces/AgX` + exposure, `ColorGrade` → generated LUT, vignette, `antialiasing` Fxaa/Smaa/Taa (#369, #523), `renderScale` nearest
   upscale, `quantizeLevels` + Bayer dither; presets `modern()`/`ps1()`); game passes: `addPass(fragment)` including `mge/post.glsl`.
   SSAO (#366): `settings.ssao` + per frame `post.setDepth(renderer.depthTexture(), projection)` before `apply` (half-res, blurred,
   multiplies the scene in linear light; no depth → off).
   TAA and motion blur (#523): `antialiasing = Antialiasing::Taa`, `motionBlur` (0.5 = film) need `camera = post.setCamera(viewCamera(view, proj))` after
   `beginScene` (draw with the returned one: jittered), `renderer.setMotion(post.motion())` before the draws, and `setDepth`; `SceneFrame::post` does all
   that. `post.resetHistory()` at cuts. Objects are matched by `DrawItem::object`, queue place or draw count (`MotionVectors.cpp`); instanced ones rest.
   Snapshots: no jitter under `MGE_DETERMINISTIC=1`. C: `MGE_AA_TAA`, `mge_renderer_reset_history`.
   Depth of field (#408): `settings.dof` + `focalDistance/focalRegion/focalFalloff/maxBlurRadius` (needs `setDepth`; HDR, before
   tonemapping). `addPass(fragment, {PostStage::Hdr, depth})` = game pass on the linear scene (`MGE_POST_DEPTH` → `uDepth`, `mgeLinearDepth`).

## Conventions
- **One engine namespace `mge`** (game code: `sandbox`). Naming, enforced by
  `.clang-tidy` in the CI `lint` job: types `PascalCase`, functions/methods `camelCase`,
  private/protected members `m_camelCase`, static members `s_camelCase`, static constants
  `kPascalCase`, public data fields `camelCase`, macros `UPPER_CASE`.
- Formatting: `.clang-format`, checked in CI with clang-format **22.1.8**. Before committing, run
  **`scripts/lint.sh --fix`**: the same format + naming checks as CI, including untracked new files.
  It needs `cmake --preset ci` first.
- Include roots `src/` and the repo root (for `game/`); always root‑relative: `#include <mge/core/Time.h>`, `#include <game/SandboxTerrain.h>`.
- Block face index: 0 Front(+Z), 1 Back(−Z), 2 Left(−X), 3 Right(+X), 4 Top(+Y), 5 Bottom(−Y).
- Block (x,y,z) occupies [x, x+1)³ → world→block is `mge::blockAt(p)` (= floor).
- Tileset: 512×512 px, 32 px tiles, 16 cols, tile index row‑major from the **top‑left**.

## Jobs (#56, #495)
`app.jobs()` = `JobSystem` (created on first use; hardware threads − 1). Background jobs: `submit(fn) -> std::future`, `run(fn)` (no
future; no allocation up to 64 bytes), `waitIdle()` (not from jobs). Work of this frame, taken first by idle workers and by whoever
waits: `jobs.parallelFor(count, grain, [&](size_t first, size_t last) {…})` (same blocks for any number of threads; free
`parallelFor(JobSystem*, …)` = serial when null), `JobGroup` (`run`, `wait`), `TaskGraph` (`add(fn, {after})`, `run(&jobs | nullptr)`). They
nest; blocks and tasks must not wait for each other. Engine loops take a last `JobSystem* jobs = nullptr` (#497: `updateSkinnedModels`,
`updateLodGroups`, `stepNavAgents`, `queue.cull`, `computePairs`…; same result); inside a system pass `world.jobs()`. `parallelSort(jobs, v)`. C: `mge_parallel_for`. `run()` waits for all jobs **before** `onShutdown`.
Workers must not touch main-thread state: voxel generation runs `generator()->generate` (const,
stateless) then `VoxelWorld::insertChunk` on the main thread; meshing runs on a `ChunkSnapshot::capture(world, coord)` copy
(chunk + 1-block border) via `buildChunkMesh(snapshot, registry, options)`. `ChunkStreamer(world, StreamingSettings, &jobs())` does
all of that: `update(center)` → `{meshes to upload, unloaded coords}`; stale results (unloaded / edited since) are discarded. Its
own queue is sorted by distance (#503): one job per thread takes the nearest chunk, then queues itself again behind other jobs.

## Procedural textures (#34)
`mge::Image` (RGBA8, `writePng` without deps) + `mge::texgen::` generators (noise, bricks, planks, ore, stripes, rings, plant, leaves…).
Sandbox: `buildProceduralAtlas()` (same tiles as the PNG) is the **default**; the PNG is opt‑in (`SANDBOX_ATLAS=png` or `M`; missing
PNG → stays procedural with one warning).
Colour‑only meshes: `MeshMaterial{detailScale, detailStrength}` per draw (world‑space noise in the shader).

## Particles (#213, core, headless)
`<mge/core/Particles.h>`: `ParticleEmitterDesc` (capacity, rate/burst/interval/duration/loop, shape Point/Sphere/Cone/Box, life/speed/
size/spin ranges, gravity, drag, `ParticleGradient`/`ParticleCurve` over life, frames, blend, seed) → `ParticleEmitter` (fixed pool, no
per-frame allocation, deterministic; `update(dt, origin, rotation)`, `burst`, `finished()`); ECS: `addParticleSystem(world)` (Fixed,
`destroyWhenFinished` one-shots); presets `particles::sparks/fire/smoke/explosion/rain`. 2D: `drawParticles2D(batch, emitter, options)`.
3D: `ParticleRenderer` (mge_graphics): `add(emitter, camPos, camRight, camUp)` each frame, then `flush(renderer)` inside the MeshRenderer pass
(camera-facing billboards, alpha or additive by `desc.blend`, depth-tested without writes). Demo: `examples/particles`.
On the GPU (#522, mge_graphics `GpuParticles.h`): `GpuParticleEmitter(device, desc)` (same `update/burst/play/stop`, `setDesc`; ring buffer; the CPU
knows only `aliveAtMost()`) + `collision`; `GpuParticleRenderer`: `simulate(cmd, emitter, &renderer.sceneDepth())` before `begin`, `draw(renderer,
emitter, camera)` after opaque (sorts alpha per camera). Same emission as the CPU (`ParticleEmission`): change `Particles.cpp` and `particles_simulate.comp`
together. C: `mge_particle_params.gpu/collide`. Example `examples/blizzard`.

## Text, 2D UI and overlay (#41–#43)
`mge::Font` (procgen, headless): glyph atlas (`Image`) + metrics. `Font::builtin()` = embedded 8×8 font (no files, nearest, integer
scales); `loadTtfFont/loadTtfFontFile(path, px, {kLatin1Supplement, kCyrillic, …})` (mge_graphics, stb_truetype, optional; extra
glyph ranges beyond ASCII, #221). UTF‑8 in, unknown characters → `?`.
Sharp at any size (#533): `mge font x.ttf` → `x.json` + `x.png` (MTSDF; msdfgen in the CLI only) → `loadFontAtlas("fonts/x.json")` (procgen); scale =
pixels / `font.size()`; `Batch2D::text(…, TextEffects{outline, shadow, shadowSoftness…})` (any font), `mge/text.glsl`; UI: `ui.setFont(&font, px)`,
`Style::textEffects`, `drawUi(…, {{&gpu.font, &gpu}})`. Code that adds up advances also adds `font.kerning(last, c)`. C: `mge_font_*`, `mge_ui_text_font`,
`mge_ui_set_font`. `assets/fonts/inter.json`; example `examples/dialogue` (`DIALOGUE_FONT=fonts/inter.json`).
Localization (#221, core): `Localization loc; loc.loadCsvFile("text/strings.csv")` (`key,en,es…`), `setLanguage`, `tr(key[, {{"name",
 v}}])`, `trPlural(key, n)` (CLDR categories → `key.one/.few/.other`), fallback language, `revision()` for caches; no globals.
2D UI (#42): `Renderer2D ui(device, format)`; per frame `ui.begin(w, h, round(frame->displayScale))`, `rect/rectOutline/line/image/
text/pushClip`, then `ui.flush(cmd, swapchain)` after the 3D pass (loads, doesn't clear). Logical pixels, origin top‑left, y down.
`Batch2D` = the CPU part (testable); untextured quads use `uv = kNoTexture`, so rects and text share one draw call.
Overlay (#43): `DebugOverlay` (`addFrame(ms, frame->acquireMs)`, `setCounter(name, value)`, `draw(ui)`); it shows CPU vs swapchain wait, plus the profiler table (`setProfile`, see Profiling). Sandbox: F1 (on in Debug, off in Release;
`SANDBOX_DEBUG=1` turns it on); F11 toggles the game HUD (crosshair, hotbar, mode, hour).

## 2D toolkit (#216)
`Camera2D` (world pixels, y down) + `Batch2D::sprite`. Core (headless): `2d/SpriteSheet.h` (`SpriteSheet::grid`, `uv()`,
`SpriteAnimator`, `parseAsepriteJson`), `2d/Tilemap.h` (`Tilemap` layers of Tiled gids with flip bits, `set` → dirty chunks,
`tileOrigin/worldToTile` for ortho/iso/hex, `animatedTile`, object layers, `parseTiledJson`), `Json.h` (`mge::json::parse/write`).
Graphics: `drawTilemap(batch, map, textures, camera, {time})`, `drawSpriteFrame`. `Batch2D::setLayer(n)` = sort layer (lower
first, stable; sorted in `Renderer2D::flush`). `examples/platformer2d` uses `Tilemap` (terrain), `Camera2D` and layers.
Lights (#529): core `2d/Lighting2D.h` (`Light2D`/`Occluder2D` components; `Lighting2D`: `clear`, `gather(registry)`/`add`/`addOccluder`/`addTiles`, `lightAt`);
`Renderer2D::setLighting(lighting, camera2D, &jobs)` after `begin`, `setLit(false)` for the HUD, `SpriteDraw::normalMap`, `TilemapDrawOptions::normalMaps`,
`texgen::normalMap`. Cells and shadow rows are made on the CPU: change `Lighting2D.cpp` and `mge/lighting2d.glsl` together. C: `mge_lighting2d_*`, `mge_ui_sprite`.

Skeletons (#534): core `2d/Rig2D.h` (`Rig2D` data on `Skeleton`/`AnimationClip` + `finish()`; `RigPlayer2D`: `play(clip, {layer, fade, joint…})`, `update`, `fired`, `setGoal`
(look, two-bone IK), `setSkin/setPiece/setColor`, `jointMatrix`; `addRig2DSystem`; `evaluateRigAnimator`), `2d/DragonBones.h` (`loadRig2D("rigs/x_ske.json")`,
`registerRig2DLoader`), graphics `drawRig2D(batch, &texture, player, RigDraw)` (`Batch2D::triangles`). y down, clockwise. `assets/rigs/fox_*` come from
`scripts/make-fox-rig.py`. C: `mge_rig_*`, `mge_ui_rig`. Example `examples/paper_stage`.

## Audio (M5)
`mge_synth` (headless, always built): `Mixer` — game thread enqueues POD commands in a lock‑free `SpscQueue` (`playTone`,
`playSample`, `stopAll`; volume/mute are atomics); the audio thread runs `render(out, frames)`: **no allocations, locks or logging**,
32 preallocated voices (lowest priority, then oldest, stolen), immutable samples in a fixed bank (never freed while playing). Float32 stereo 48 kHz.
Synth (#47): `Instrument` (wave, `Adsr`, `Filter`, vibrato, pitch slide, delay send) → `playNote(instrument, hz, velocity, duration, bus)` →
`VoiceHandle` (`releaseNote`/`stopNote`); buses `Effects`/`Music`; shared `Delay`; `softClip` on the master; `midiToHz`.
SFX (#48): `SfxParams` (sfxr‑style) → `renderSfx` → Sample; `audio->addSfx(mge::sfx::jump())`; presets jump/coin/hurt/explosion/powerUp/click,
`sfx::randomize(seed)`, `mutate`. Platformer: synthesized by default, `S` toggles the WAVs (`PLATFORMER_SOUNDS=wav`).
Music (#49): `Song(bpm, stepsPerBeat)` + `addInstrument` + `pattern("C4 - . E4 | x .")` + `addTrack(instrument, {patterns})`,
`audio->playSong(audio->addSong(song), fade)` (loops, sample‑accurate, crossfade, Music bus); `mge::songs::platformerTheme/sandboxAmbient`.
Sandbox: `songs::sandboxAmbient` by day, `songs::sandboxNight` at night (4 s crossfade), **N** mutes music; SFX in
`game/SandboxSounds` (footsteps per material with 4 variants, jump, land, break, place, splash, throw – no files).
Platformer: theme (off when `S` selects the WAVs).
Offline (#50): `renderOffline(mixer, seconds)`, `writeWav`, `mge::analysis::` (rms, zeroCrossingHz, toneAmplitude, spectralCentroid, onsets)
→ audio tests compare features with tolerances, not samples. Listen: `examples/audio_gallery` → `<build>/gallery/audio/*.wav` (+ spectrogram PNGs).
`AudioModule` (mge_audio): SDL3 device stream + callback; `loadWav` (→ `assetPath`, converted to float32), `play(id, gain, pan)`,
`playTone`, `setMasterVolume`, `setMuted` (`MGE_MUTE=1`). No device / `SDL_AUDIODRIVER=dummy` → silent, never an error.
Spatial (#218, headless): `mixer.playSampleVoice(id, SampleVoiceDesc{gain, pan, bus, loop, startFrame, priority, lowpassHz})` →
`VoiceHandle` (`setVoiceParams` ramps, `stopNote` stops); stealing never takes a higher-priority voice. Buses Effects/Music/Voice/Ui
+ `addBus(name, parent)` (graph; volume, mute, `setBusEffect` reverb/low-pass/delay, #373); `SampleVoiceDesc::pitch`.
`SpatialAudio` + `AudioListener` (camera entity) + `AudioSource` (sample, loop, priority, `AudioAttenuation` inverse/linear, occlusion):
`update(world.registry(), audio->mixer(), dt)` after TransformSystem → pan, distance, rear/occlusion low-pass, virtualizes beyond
`maxVoices` and resumes in place. Doppler from position deltas (`settings.dopplerFactor`); `ReverbZone` components
blend onto `SpatialAudio::reverbBus` (#373).
Streaming (#218): `AudioStream(decoder, capacityFrames, loop)` = SPSC ring filled by `pump()` on a worker, read by the audio thread;
`mixer.addStream(&stream)` + `playStream(id, fade)` share the two music players with songs (crossfades both ways). `AudioModule::
loadMusicStream("music/x.ogg")` (`VorbisStreamDecoder`: stb_vorbis block decode + linear resample; module-owned worker thread),
`playStream`, `restartStream`.
Voice-over (#409): `AudioModule::playVoiceStream("vo/line.ogg", gain)` / `stopVoiceStream` / `voiceStreamPlaying` / `voiceLevel()` (lip
sync) – one replaceable stream on the Voice bus (`Mixer::playVoiceStream(stream*)`), no sample/stream slots; `setDucking(DuckingSettings)`
ducks Music under Voice (`duckingGain()`, on top of bus volumes); `Mixer::busLevel(bus)`; `analysis::amplitudeEnvelope`.

## Video (#532, `mge_video`, headless, optional `MGE_VIDEO`)
`VideoPlayer video; video.open("videos/x.mpg", {&jobs(), &audio->mixer()})`, `update(dt)`, `pixels()`, `time()`, `seek`, `ended()`; `VideoTexture::update(device, video)` →
`texture()` (header only, needs mge_graphics). MPEG-1 + MP2 only (`third_party/pl_mpeg`, patched: see its README); convert with the command in `docs/ASSETS.md`.
The sound is the clock (`AudioStream::playedFrames`, `Mixer::attachStream(shared_ptr, bus)`); under `MGE_DETERMINISTIC=1` it is `dt`. C: `mge_video_*`. Example `examples/drive_in`.

## UI toolkit (#207, `mge_ui`, headless, ADR 0008)
`<mge/ui/Ui.h>`: `ui::Context ui;` per frame `ui.begin(screen, ui::uiInputFrom(platform->input()), safeArea)` → widgets →
`ui.end()` → `mge::drawUi(renderer2d, ui.drawList())` (mge_graphics, between `ui2d.begin` and `flush`). Containers:
`beginPanel(id, rect | Anchor, size)` / `endPanel`, `beginRow/beginColumn` / `endLayout`, `nextSize(Size::fixed/percent/fill/autoSize)`,
`spacer`. Widgets: `label` (wrap/align), `button`, `toggle`, `slider`, `progressBar`, `image`, `imageButton`. Arrows/D-pad move focus
spatially, Enter/Space/South confirm, `backPressed()`; `wantsMouse()`; IDs = label hash + ID stack (`"Play##x"`). `Style`
(colours, padding, `NineSlice` panel/button images), `setScale`. Text: `wrapText`, `measureText`, `lineWidth` (TextLayout.h).
More: `textField` (+ `wantsTextInput()` → `platform->startTextInput()`), `beginScroll(id, h)`/`endScroll`, `beginGrid(id, cols, cell)`/`endGrid`,
`dragSource(type, v)`/`dropTarget(type, v&)` (mouse drag or confirm-pick/confirm-drop), `tooltip`, `beginModal`/`endModal` (blocks the rest),
`richLabel` (`{#rrggbb}`, `{b}`, `{/}`), `healthBar`, `worldToScreen`, `DamageNumbers`. Example: `examples/ui_demo`.

## Debug draw (#38)
`DebugDraw debug(device)`: `aabb/sphere/axes/line/frustum` then `debug.flush(renderer)` inside the render pass (after the queue).
Sandbox: F3 chunk bounds + collision box, F4 freeze culling frustum; `SANDBOX_DEBUG=1` starts with both (smoke test).

## ECS
`app.world()` = `Registry` (sparse sets; `create/destroy/add/get/tryGet/has/remove`, `each<A,B>(fn)`) + systems
per `SystemPhase` (Fixed in each fixed step, Update, Render). Parallel systems (#496): `addSystem(phase, name, SystemAccess().reads<A>()
.writes<B>().readsShared(&obj), fn)` runs together with others that don't conflict, on any thread (no create/destroy, no events, GPU or
profiler inside; Debug asserts on undeclared components); without an access it runs alone on the main thread. `world().setDeterministic(true)`
or `MGE_DETERMINISTIC=1` = always in order. `registry.group<A, B>()` once at the start = `each<A,B>` walks packed arrays (#502; a type in one
group only; adds/removes move elements of all its pools). `Transform`/`Parent` → `TransformSystem` → `WorldTransform`.
Sandbox: player (`CharacterController`), camera (`CharacterCamera`) and thrown bodies (`RigidBody`) are entities; chunks are plain
members. Benchmarks: `bench/mge_bench` (see Profiling).

## Umbrella header & guide
`#include <mge/mge.h>` = core + linked modules (`MGE_HAS_PROCGEN/VOXEL/SYNTH/PHYSICS/PLATFORM/GPU/GRAPHICS/AUDIO` come from the
module targets). Guides: `docs/FIRST_GAME.md` (short; keep it in sync with `templates/`) and `docs/GUIDE.md` (full code‑only guide;
its walkthrough is `examples/guide_game`, built in CI – keep them in sync).

## Editor
`.vscode/`: tasks (Build dev = Ctrl+Shift+B, Run game, Test, ASan, Lint, New game) and gdb launch configs
(Debug sandbox, offscreen, core/game tests with a doctest filter). All paths assume the `dev` preset (`build/`).

## Games
Declare every program with `mge_add_game(<name> SOURCES … [LIBRARIES …] [MODULES …] [HEADLESS] [SMOKE_FRAMES n])`
(`cmake/MgeGame.cmake`, also shipped in the package): it links `mge::main` + modules (platform gpu graphics audio physics procgen voxel
synth core) and adds `run-<name>` and a smoke test (runs from `<build>/smoke-cwd`).
New project: `mge new` (wizard) or `mge new <name> --template 3d|2d|headless [--dir …] [--no-audio] [--license mit|apache|none]
[--no-git] [--no-vscode] [-y]` → standalone project from `templates/<t>/` (`*.in`; placeholders `@GAME_NAME@ @GAME_CLASS@ @GAME_TITLE@
@MGE_VERSION@`; `mge.project` marks it). Then `mge build|run|test|check|clean|pack|font|lipsync|mesh|texture|android|inspect|capture|snapshot|validate|doctor` (`docs/CLI.md`). `scripts/new-game.sh` wraps
`mge new`. CI jobs `templates` and `cli` generate and build every template outside the repo.

## Procgen
`mge_procgen` (headless, always built): `MeshData` (SoA, all attributes same length, `validate()`, `writeObj`).
GPU upload: `device.uploadMesh(meshData)` (mge_gpu). Visual checks: `examples/procgen_gallery` → `<build>/gallery/*.obj`.
Noise of many points: `noise.fbmBatch/ridgedBatch/billowBatch/sample(type, xs, ys[, zs], out, n)` (#501, SIMD, about 4×; bit by bit the
same as one by one: change `Noise.cpp` and `NoiseBatch.cpp` together).

## Voxel
`mge_voxel` (headless, always built): `BlockRegistry` (id 0 = air; `BlockDesc` colour and/or atlas tiles), 16³ chunks stacked in
all axes (`ChunkCoord`, `chunkOf`/`localOf`/`blockAt`; block (x,y,z) occupies [x,x+1)), `VoxelWorld` (+ `TerrainGenerator`,
dirty flags; loading dirties neighbours), `buildChunkMesh` → `{opaque, transparent}` MeshData in chunk‑local space (greedy for colour‑only
cubes, optional AO; works on rows of bits from `BlockRegistry::traits`, #499). Generators must be stateless/order‑independent
(sandbox trees replay neighbour columns). The game only registers blocks and implements a generator.

## GPU (SDL3 GPU)
`mge_gpu`: `PlatformModule` + `GpuModule` (added after it) → `frame()` {cmd, swapchain, w, h} each frame;
`GpuDevice` factories return move‑only handles (`GpuBuffer`, `GpuTexture`, …; release before the device); `uploadMesh(MeshData)` →
`GpuVertex{pos, normal, color, uv}`; `downloadTexture` for tests. GPU tests run offscreen (lavapipe in CI, `MGE_REQUIRE_GPU=1`; a "Validation Error" in a GPU test's output fails it, `MGE_REQUIRE_VALIDATION=1`).
Shaders: GLSL → SPIR‑V at build time, `mge_add_shaders(target SHADERS x.vert y.frag)` → `#include <shaders/x_vert.h>` →
`device.createShader(mge::shaders::kXVert, ShaderResources{…})`; bindings: vertex set0 tex / set1 UBO, fragment set2 tex / set3 UBO.
Pipelines: `GraphicsPipelineDesc` → `device.createGraphicsPipeline(desc)`. glslang: system or fetched from source.
Render tests: `tests/render` golden PNGs (`MGE_UPDATE_GOLDEN=1` to regenerate, then look at them). SDL GPU NDC is Y‑up with Z in [0,1]:
use `glm::perspectiveRH_ZO`; CCW front faces as in MeshData.
`mge_graphics`: `Texture2D::fromFile/fromPixels`, `MeshRenderer` (README in src/mge/graphics). Default `mge_add_game` MODULES:
`platform gpu graphics audio`.
Vsync: `ApplicationConfig::vsync` (env `MGE_VSYNC`), `GpuModule::setVsync`; depth: `device.depthFormat()` (D32/D24) + `createDepthTarget`.
Compute (#58): `.comp` shaders, `ComputePipelineDesc` → `device.createComputePipeline`, `cmd.beginComputePass(...)` → RAII `ComputePass`
(`bindPipeline/bindStorageBuffers/pushUniform/dispatch`), bindings set0 read‑only / set1 read‑write / set2 UBO; `downloadBuffer`.
`GpuNoiseField` = simplex/fBm density field on the GPU, matches `mge::Noise` within 1e‑4 (CPU stays the reference in tests).
Shader includes (#36): `#extension GL_GOOGLE_include_directive : require` + `#include "mge/lighting.glsl"` (also `sdf.glsl` = GLSL
mirror of `Sdf.h`, `raymarch.glsl`, `sdf_pass.glsl`); root `src/mge/graphics/shaders/include`, extra dirs via `INCLUDE_DIRS`;
rebuilt on include changes (depfile).

## Physics (M6, `mge_physics`, headless)
`<mge/voxel/VoxelRaycast.h>` `raycastVoxels(world, ray, maxDist[, pickable(BlockId)])` → `VoxelRaycastHit{block, normal, distance,
blockId, point, face}` (Amanatides–Woo DDA; ties prefer X>Y>Z; max 4096). `GridQuery.h`: `SolidQuery` = `bool(const glm::ivec3&)`,
`solidQuery(world)` (unloaded chunks = air). `VoxelCollision.h`: `moveAabb(box, delta, isSolid, {stepHeight, skin})` → `MoveResult{box,
moved, blocked, grounded, stepped}` – swept per axis (Y, X, Z), never tunnels; boxes already inside a block can move out.
`CharacterController.h`: ECS component (Walk/Fly, jump, gravity, step‑up; `Transform::position` = feet; `look(dYaw, dPitch)`; `input`
written by the game each frame; `enabled = false` while the chunk under the feet isn't loaded) + `addCharacterSystem(world, solid)`
(Fixed phase) + `CharacterCamera{target}` / `addCharacterCameraSystem(world, time)` (Render phase, interpolated with `alpha`).
Rotating bodies (#507, ADR 0015): `RigidBody::box/sphere/capsule/staticMesh(shared_ptr<MeshCollider>)` set `rotates` (default false = the
old axis-aligned bodies, unchanged bit by bit); `applyImpulse(impulse, offset, rotation)`; `PhysicsSettings::substeps`; solved by the internal
`RotatingBodies` (soft contacts, substeps) before the others. C: `mge_rigid_body_set_desc`, `mge_physics_world_step`. At rest they sleep in
islands (#508, `SleepingBodies`; `PhysicsSettings::sleepVelocity/sleepDelay`, `body.sleeping/canSleep/wake()`, `sleepingCount()`).
Joints (#509): `physics.addHingeJoint(registry, a, b | kNullEntity, HingeJointDesc)` (+ Fixed/Slider/Ball/Cone/Distance; descriptors in core
`physics/JointDesc.h`, shared with Jolt), `setMotor`, `hingeAngle`, `brokenJoints()`, `shiftOrigin`; not saved in scenes. Example `examples/joints`.
Vehicles (#511): `Vehicle::car(track, wheelbase, height, radius)` next to a rotating `RigidBody` (points to -z), driven by `PhysicsWorld::step`
(internal `Vehicles`: ray wheels, springs, slip tires); game writes `throttle/brake/steer/handbrake` and `wheel.grip`; `wheelPose` to draw;
`ChaseCamera` (core). `RigidBody::addForce` (next step only), `physics.raycast(registry, ray, max, ignore)`. Example `examples/racing`.
Ropes and cloths (#512): `SoftBody::rope/cloth` component (world-space particles, no Transform; `pin(particle[, registry, entity])`), moved by
`PhysicsWorld::step` (internal `SoftBodies`, XPBD; `settings.wind/softSubsteps`), one-way (don't push bodies). Per frame `buildSoftBodyMesh(soft,
alpha, meshData)` → `DynamicMesh::update(device, meshData)` (mge_graphics, before `begin`) → draw `mesh()`. Example `examples/windy_yard`.
`SpatialHash` (broadphase, sorted pairs), `RigidBody` (box/sphere, mass 0 = static, restitution, friction) + `PhysicsWorld::step`
(sorted by entity id → deterministic; corrections go through `moveAabb` so bodies never enter voxels) + `addPhysicsSystem`.
Sandbox controls: WASD, **Space** jump (fly: up/Shift down), **F** walk/fly, Ctrl sprint, **G** throw a box, **LMB** break / **RMB**
place (hotbar **1–9**, 6‑block reach, outline always shown), **T** fast time, **F2** LOD, F3/F4 debug, **F5** shadows, **F6/F9** quick save/load, P pause, Esc quit.
Gamepad: sticks move/look, RT/LT fly, A jump, Y fly, X throw, RB/LB break/place, D-pad hotbar, Start pause (game/README.md).
2D (#217, y down): `TileCollisionMap{shape(ivec2) → TileShape, tileSize}` (`tileCollisionFromTilemap(map, layer, shapeOf)`);
`TileShape` solid / one-way / slope(leftHeight, rightHeight) (45° and 1:2 presets) / ladder (top rung = one-way). `moveBox2D(box, delta,
map, {grounded, stepHeight, snapDistance, dropThrough})` → x then y, never tunnels; slopes sampled under the box centre (they govern
their row, so corners may overlap the tiles beside them). `raycastTiles`, `overlapsSolidTiles`. `KinematicController2D` (data
`KinematicSettings2D`: accel, variable jump, coyote, buffer, wall slide/jump, dashes, ladders) – `step(input, map, dt)` in the Fixed
phase; `examples/platformer2d` runs on it.
Shapes (#217): `Collider2D` (box / circle / vertical capsule, layer/mask, `isTrigger`, `oneWay` boxes) + `CollisionWorld2D`
(`syncFromRegistry` from Transform.xy, `stepTriggers` → Enter/Stay/Exit, `raycast`, `overlap`, `displacement(e)`); `overlaps(a, b,
&contact)`, `raycastShape`. `Collision2DScene{tiles, colliders, mask, ignore}` → `moveBox2D(box, delta, scene)` also stops at solid and
one-way boxes (`groundEntity`); the controller's `step(input, scene, dt)` rides moving platforms (move them, then step).
`RigidBody2D` + `PhysicsWorld2D::step(registry, colliders, tiles, dt)`: deterministic. Bodies turn with `Collider2D::box(h).rotating()` (also
circle/capsule/`polygon(points)`, #510): then the whole world uses the internal `RotatingBodies2D` (substeps, sleep, `settings.unit` = 32 or so
in pixels); a world without rotation, polygons or joints keeps the old solver bit by bit (`stepStraight`). Joints:
`addRevoluteJoint/addDistanceJoint/addWeldJoint`. C: `mge_physics2d_*`. Example `examples/golden_drop`.

## Skeletal animation (#201, core, headless)
`<mge/core/anim/…>`: `Skeleton(joints)` (any order; `order()` parents first; `rootTransform`), `Pose{local}`, `AnimationClip`
(glTF-style channels: step/linear/cubic spline), `samplePose(clip, t, loop, pose)`, `blendPoses`, `computeSkinMatrices` (global ×
inverse bind). glTF: `GltfModel::skins/animations`, `buildSkeleton(model, skin)`, `buildAnimationClip(s)` (`<mge/gltf/GltfAnimation.h>`).
GPU: `device.uploadSkinnedMesh(mesh, joints, weights)` → `GpuSkinnedMesh` (`GpuSkinVertex` in slot 1), `JointPalette` (per frame
`clear/add(skin)/upload()` **before** `renderer.begin`), `renderer.drawSkinned(mesh, palette, first, count, model, …)`
(`mesh_skinned.vert`, joints in a vertex storage buffer, no joint limit).
glTF models: `uploadModel` keeps `GpuModel::skins` (skeleton + clips); `instantiateModel` puts a `SkinnedModelComponent` on skinned
nodes; add an `AnimationPlayer` or an `Animator` (`state.clip` = clip index, crossfades blended), then per frame
`updateSkinnedModels(world, dt, jobs)` → `prepareSkinnedModels(world, palette)` (before `begin`) → `drawSkinnedModels(world, renderer, palette)`.
Morph targets (#368): `GltfPrimitive::targets` → `GpuModelPrimitive::morph` (`uploadMorphTargets`); `MorphWeights` component
(`setMorphWeight(registry, e, name, w)`, animated by `updateSkinnedModels` from `GpuModel::morphClips`); draws pick the 8 largest
weights (`MorphDraw::select`) → `renderer.drawMorphed` / `drawSkinnedMorphed` (`mge/morph.glsl`); `DrawItem::morph` in queues.
Overlay (#541): `AnimationOverlay` on the root of a character (`play(ClipPlay{clip, time, loop, weight, joint, source})`, `set(MorphPlay{target, value})`,
`clear(source)`; applied in the order Game, Cutscene, Gesture, Emotion, Speech, Eyes), after the animator and before root motion and IK.
Lip sync (#542): core `anim/LipSync.h`: `VisemeTrack` (`parse`: own, Rhubarb, Polly; `sample`), `visemesFromText(text, seconds, "en"|"es")`, `VisemeSet` (`oculus/arkit/jawJoint/
forTargets`), component `LipSync` (`speak`, `follow`, `setLevel`) + `updateLipSync` (after cutscenes, before `updateSkinnedModels`); mge_synth `analyseSpeech` = `mge lipsync`
(golden: `MGE_UPDATE_GOLDEN=1`). Cutscenes: track `visemes`; speakers without one move with their lines.
Faces (#543): core `anim/Face.h`: `FaceRig` (`*.face.json`, `"mge-face"`; `arkit()`, `forTargets`: emotions = targets + joint degrees, visemes, blink, eyes), component `Face`
(`feel(name, intensity, seconds)`, `relax`, `blink`, `gaze`; `hold(mix)`/`release` = who directs it) + `updateFaces` (before `updateSkinnedModels`); blinks and glances are functions of
`seed` and time. Cutscenes: track `emotion`. `narrative::DialogueStage`: `bind`, `update(registry, runner)` → tags `#emotion:angry:0.6` and mouths; `handleCommand` (`<<emotion Ana sad>>`).
Gestures (#544): `AnimatorLayer::blend`/`ClipPlay::blend` = `LayerBlend` (`Additive`: from the first frame); core `anim/BodyGesture.h`: `GestureLibrary` (`*.gestures.json`, `"mge-gestures"`;
`basic(head, shoulders)`, `useClips`), component `BodyGestures` (`play/stop/playing`) + `updateBodyGestures` (before `updateSkinnedModels`). Cutscenes: track `gesture`; dialogues: `#gesture:nod`,
`<<gesture Ana nod>>`. C API of all the acting (overlay, gestures, face, lips; entity = root of a model): `mge_overlay_*`, `mge_gesture(s)_*`, `mge_face_*`, `mge_viseme_track_*`, `mge_lip_sync_*`.
Attention (#545): core `anim/Attention.h`, component `Attention` on the root (`forSkeleton`, `look(name, entity | point, priority)`, `forget`, `hold/release`) + `updateAttention` (before
`updateFaces`); `updateSkinnedModels` applies it after IK. Cutscenes: track `look` (a dialogue takes it over until the next key); `DialogueStage`: they look at the speaker, `#look:door`,
`<<look Ana door>>`. Eyes without joints: `FaceRig::look` targets. C: `mge_attention_*`.
Springs (#550): core `anim/SpringBones.h`, component `SpringBones` on the root (`chains`, `addChains(skeleton, "hair")`, `colliders`, `wind`, `reset()`); `updateSkinnedModels` applies it last (`applySprings`; state in
`SkinnedModelComponent::springs`). `jointPlace(registry, root, "hand_r")` = where a joint is in the world. C: `mge_springs_*`, `mge_model_joint`.
Staging (#546): core `anim/Staging.h`: `StageSet` (marks, `NavMesh` floor), `StageMoves` (gaits, poses; `useClips`), component `Staging` (`walk/turn/stand/place`, functions of the time since
the order) + `updateStaging` (first of all the acting); writes the root's `Transform` and `OverlaySource::Staging`. glTF `MARK_<name>`. Cutscenes: track `stage` + `setStage`; `DialogueStage::place`:
`<<walk Ana door>>`, `<<turn Ana Ben>>`, `<<stand Ana>>`, `<<place Ben bench>>`, `<<wait>>`, `#walk:door`. C: `mge_stage_*`, `mge_staging_*`.
Cameras (#547): `ShotDef` (`subject`, `framing`, `move`, `handheld`, `focus`) → `shotState(def, name, seconds, subjects)`, a function of the time; `ShotSubjects` = eyes by name
(`DialogueStage::subjects(registry)`); `ShotCamera.h` frames (side of the line = `left`); `DialogueCamera` (automatic cuts; shot `"speaker"`); cutscene tracks `focus`, `shake`; `ShotLook.h` →
`PostSettings`. Core: `Spline`, `cameraNoise`, `cameraShake`; C `mge_spline_*`, `mge_camera_noise_*`, `mge_camera_shake_apply`.
Quick time events (#548): `QuickTime` (`add/start(name)`, `QteDef` steps press/hold/mash/direction, `update(dt, actions, input)`, `QteSettings` for accessibility), cutscene file `qtes` + track
`qte` (`speed`, `success`, `fail`; `setQuickTime`), dialogues `<<qte x>>` → `$qte` (`runQteCommand`), `QteUi.h` (needs mge_ui). Core `inputGlyph(actions, input, action)` → `ui.glyph`;
C `mge_input_action_label`, `mge_ui_action_glyph`.
Choices (#549): `ChoiceLog` (in `ChapterState::choices`; `<<choice id option>>`, `<<remember Ana "text">>` with `runChoiceCommand(log, runner)` → `$choice_<id>`), `ChapterManifest::choices`,
`ChoiceStats` (`"mge-choice-stats"`), `summarizeChapter`, `ChoiceUi.h` (needs mge_ui: notices, end of chapter).
Animator (#202): `AnimatorController` (parameters + layers of states/transitions) shared by `Animator` components; `setFloat/
setBool/setTrigger`, `update(dt)` (Fixed phase via `addAnimatorSystem`) → `events()` (markers, once per crossing), crossfade
`layer().weight()`; `AnimatorState::clip` maps a state to the game's clip/sprite animation; `rootMotionDelta(clip, joint, t0, t1, loop)`.

## Navigation (#209, core, headless)
`<mge/core/nav/…>`: `findGridPath` (+`findGridPathAsync`; costs from a function or, faster, a row-major array; `options.uniformCost`
= Jump Point Search; `GridPathScratch`, #498), `FlowField` + `steering::`, hex grids (`findHexPath`), `NavAgent` +
`addNavAgentSystem` (flow-field crowds), `NavMesh` (`build` from collision triangles, `findPath` → `NavPath{points, links}`,
off-mesh links, `raycast`, `findNavPathAsync`, `advanceAlongPath`). Voxel worlds: `voxelWalkableCost` (mge_physics `VoxelNav.h`).
Large grids (#518): `GridHierarchy map(size, costs, options, &jobs)` (HPA*; `findPath`, `connected`, `setCost` + `update`). Flying: `NavVolume(size,
isSolid(cell), {origin, cellSize, agentRadius}, &jobs)` / `fromTriangles` (`findPath` → `NavPath`, `raycast`, `isFree`, `setSolid` + `update`).
C: `mge_grid_hierarchy_*`, `mge_nav_volume_*`.
Demo: `examples/nav_dungeon` (enemies chase the player; procedural or glTF level).

## Gameplay AI (#210, core, headless)
`<mge/core/ai/…>`: `StateMachine<Context>` (hierarchical: `addState(name, {onEnter, onUpdate, onExit}, parent)`, `addTransition(from,
to, condition)` – a parent's transitions cover its children; `update(ctx, dt)`, `path()` "Alert/Chase"); `BehaviorTree` (`bt::sequence/
selector/reactiveSelector/parallel`, `inverter/succeeder/repeat/cooldown/timeout/guard`, `action/condition/wait/isTrue`; variadic
children; `Blackboard` typed values; `setTracing`/`runningPath`); `Perception` (`inSightCone`, `LineOfSight` hook, `NoiseEvent`s, memory
with `lastKnownPosition`; `sightConeOutline` for DebugDraw); `chooseUtility`/`utilityScore`. Demo: the guard in `examples/nav_dungeon`.

## Gameplay (M17, `mge_gameplay`, headless)
`Attributes` component (#513): `define({name, base, min, max, maxFrom})`, `value(name)`, `change(name, by)` (damage: moves the base),
`addModifier({attribute, ModifierOp, value, duration, source})` → id, `removeModifiers(source)`; (base + ΣAdd) × (1 + ΣPercent) × ΠMultiply,
then Override, then limits. `addAttributeSystem(world, &events)` (Fixed) → `AttributeChanged` on the `EventBus`; `registerGameplayComponents`.
Abilities (#514): `*.abilities.json` (`"mge-abilities"`: `effects` with modifiers/changes/tags/stacking, `abilities` with costs/cooldown/charges/
castTime) → `AbilityLibrary` (`registerAbilityLoader(assets)`, `parseAbilityText`); `AbilitySystem magic(&events)`: `use(handle | library)`,
`cast(registry, user, name, target)` → `AbilityCheck`, `apply(registry, target, effect, source)`, `status` (HUD); `Abilities` component
(`grant`, `hasTag`); `addAbilitySystem(world, magic)` before `addAttributeSystem`; `AbilityEvent` (areas/projectiles start at `Used`). New data
formats of the module: read with internal `DataReader.h`, add a line to `kGameplayFormats` in `tools/mge/Validate.cpp`. Example `examples/spell_arena`.
Items (#515): `*.items.json` (`"mge-items"`) → `ItemLibrary` (`registerItemLoader`, `parseItemText`); `ItemSystem items(&events)`: `give/take/move/split/equip/
unequip/useItem/sort` on slots of the `Inventory` component (`addSlots`, `addEquipment(name, tag)`; places are indices); `addItemSystem` before
`addAttributeSystem`; `ItemEvent`; screen: `ui::InventoryUi` (`InventoryUi.h`, header only, needs mge_ui). The bag of `examples/spell_arena`.
Quests (#516): `*.quests.json` (`"mge-quests"`) → `QuestLibrary` (`registerQuestLoader`, `parseQuestText`); `QuestLog log(&events)`: `start`, `report(event, subject)`,
`set(variable, value)`, `complete/fail(quest, objective)`, `state`, `save/load`; `addQuestSystem` (time limits); `QuestEvent`; dialogues: `shareWithDialogue(log, runner)`
(`$quest_<name>[_<objective>]`), `runQuestCommand(log, runner)` (`<<quest start x>>`). Every change ends in `QuestLog::settle()`. Example `examples/dialogue`.
Strategy (#517, x/z plane over a grid, `NavGridMapping`): `FogOfWar fog(size)` (8 teams; `FogViewer` + `addFogSystem`, or `look(id, cell, how)`; `state/visible(cell, team)`,
`setHeight(cell, kWall)`, `shareSight`, `FogPicture::update` → RGBA); `Selection` + `Selectable` + `ScreenView(camera, viewport)` (`project/ground/ray`; `click/box/kindAt`, groups
`store/recall`), `SelectGesture`; `GroupOrders` (`setMap(size, costs, mapping)`, `setCost`, `move(registry, units, target, {formation, facing, queue})`, `stop`) + `NavAgent` +
`addGroupOrderSystem`; `UnitOrders::hold/moving()`. Agents share the internal `core/nav/AgentStep.h` with `stepNavAgents`. Example `examples/outpost`.
C: `mge_fog_*`, `mge_screen_view_*`, `mge_selection_*`, `mge_nav_agent_*`, `mge_group_orders_*`, `mge_unit_*`, `mge_attributes_*`, `mge_ability_*`, `mge_effect_*`, `mge_tag_*`, `mge_item(s)_*`, `mge_inventory_*`, `mge_quest(s)_*`. Reflection of components with private state: `reflect<T>(name).property<M>(field, get, set)`.

## Jolt (#222, ADR 0010, optional)
`-DMGE_WITH_JOLT=ON` builds `mge_jolt` (Jolt Physics v5.7.0 via FetchContent; local: `-DFETCHCONTENT_SOURCE_DIR_JOLTPHYSICS=…`).
`JoltWorld` (pimpl, no Jolt types in headers): `addBody(BodyDesc, pos, rot)`, joints (`addHingeJoint(a, b|{}, desc)` etc., world-space
anchors, `breakForce`), `step(dt)`; ECS `JoltBody` + `addJoltSystem`; `createRagdoll`/`ragdollPose`. Deterministic single-threaded by
default. `JoltWorld.cpp` is compiled with `-fno-rtti` (Jolt's interfaces). Example `examples/catapult`; CI job `jolt`.

## Profiling & performance (M7)
`app.profiler()` (`<mge/core/Profiler.h>`, main thread only): `MGE_PROFILE_SCOPE(profiler(), "name")`; phases (`frame`, `fixed`,
`update`, `render`, `modules.*`) and every World system are timed automatically; `DebugOverlay::setProfile(profiler)`. Off at runtime
with `MGE_PROFILE=0`, compiled out with `-DMGE_PROFILING=OFF`; optional Tracy `-DMGE_TRACY=ON` (scope names must be literals; `MGE_PROFILE_SCOPE_AT` takes names built at run time).
Heap allocations (#494): `MGE_COUNT_ALLOCATIONS` (dev/ci presets) counts them per scope and frame; per-frame engine code must not
allocate after warm-up (`tests/physics/test_steady_state.cpp`): use `ScratchVector<T>` for temporary lists.
GPU times (#530): `MGE_GPU_TIMING=1`, `mge inspect --gpu` or `GpuModule::setTiming` → "gpu.<pass>" profiler lines (submits and waits per pass: SDL GPU has no
timestamps); every engine pass gets a `GpuScope(cmd, "name")` around it (also a debug group for RenderDoc). Inspection (#360): `MGE_INSPECT=<frame>:<file>` / `mge inspect` → JSON (world, profiler,
`addInspectSection` sections; `setReflection` names game components). Screenshots (#357): `MGE_CAPTURE=<frames>:<dir>` (+ `MGE_CAPTURE_EXIT=1`,
`MGE_DETERMINISTIC=1`) or `mge capture --frames 90` – never add per-game capture code. Visual tests (#358): `snapshots.json` +
`snapshots/<name>.png` → `mge snapshot [--update]` (CTest `snapshot: <example>`). PNG I/O: `readPng`/`writePng(…, PngCompression::Deflate)`. Benchmarks: `bench/mge_bench [--json f] [--filter s] [--quick]` (noise, ECS, voxel, streaming,
physics, profiler, GPU noise); CI compares with main and only warns; results < 1 ns/item are flagged "suspicious". Whole frames (#493):
`--filter "frame: "` runs headless scenes (`bench/FrameScenes.cpp`: voxel streaming, 1k characters, 2D level, 10k bodies) → ms and allocations per phase/system.
Size: `minsize` preset (MinSizeRel, LTO, gc‑sections, strip) + `scripts/check-size.sh build-minsize`. LOD (#61):
`StreamingSettings::lodRadius` rings (LOD 1/2 = 2×/4× downsampled meshes with skirts, water kept as flat quads) – `StreamMesh{coord,
mesh, lod}`; discarded/LOD‑changed meshes are re‑marked dirty; `setSettings`/`remeshAll` re‑mesh everything. Sandbox: F2, `MGE_LOD=0`.

Model LOD + occlusion (#367): `LodGroup{screenSizes, radius, hysteresis, cullScreenSize}` → `updateLodGroups(registry, camPos, fovY)`
→ `current` (-1 = culled); `ModelMeshComponent::lodMeshes` (glTF `MSFT_lod` via `instantiateModel`). `OcclusionBuffer` (CPU, core):
`begin(viewProj)` → `addOccluder(box)`/`addTriangles` (conservative) → `finish()` → `isVisible(box)`; `queue.cull(&frustum, &occlusion, jobs)`.

## Sky and SDF rendering (M8)
`DayNight{hour, dayLengthSeconds}` (headless math): `advance(dt)`, `sky()` → `SkySettings`, `lighting(base)` (fog = horizon colour).
`SkyRenderer::draw(renderer, invViewProj, camPos, sky)` inside the MeshRenderer pass **before** opaque (fullscreen, depth ALWAYS, no
write). `SdfRenderer(device, color, depth, gameFrag)` – the game's fragment shader defines `map(p)` + `material(p)` and includes
`mge/sdf_pass.glsl`; `draw(renderer, SdfFrame{viewProj, invViewProj, camPos, time, params[4]}, lighting)` after opaque: raymarches,
lights like meshes and writes `gl_FragDepth`, so SDFs intersect rasterized geometry. CPU collision = same formulas in C++ (`Sdf.h`).

## C API (M10)
`mge_c` (`<mge/c/mge_c.h>`, pure C99) is the stable ABI for plain C games and foreign language bindings (ADR 0006, #161).
- **Target**: `mge::c` (STATIC always; SHARED when `-DMGE_BUILD_C_SHARED=ON`). Exported and installable.
- **Jolt / net / large worlds (#382)**: `Jolt.cpp` must not include `mge_c_internal.h` (mge_physics' `mge::ShapeType` clashes with Jolt's); it links `mge_jolt` only in-tree (`MGE_C_HAS_JOLT`). App-owned handles register `c_impl::addShutdownHook` so they go inert when the app shuts down.
- **`main()`**: C games own `main()` and call `mge_app_run(&config, &callbacks)`. Build helper: `mge_add_c_game(name SOURCES ... [SMOKE_FRAMES n])`.
- **Runtime ECS**: `mge_component_register(app, name, size, align)` allocates type-erased aligned pools in `Registry`; built-in components (Transform, Camera, CharacterController, RigidBody) are exposed directly.
  Scenes (#208): `mge_component_add_field(app, id, name, MGE_FIELD_*, offsetof(...))` → `mge_scene_save/load(app, path)`
  (core: `Reflection::reflectRuntime(name).field(...)`, matched by name per registry).
- **Rendering setup (#381)**: 3D draws are recorded during `on_render` and drawn when the pass opens at its end (lights, shadow pass,
  then the list; post-processing renders into `PostProcess::kSceneFormat` – `sceneFormat(app)` for renderers); `RenderSetup.cpp`.
- **GPU Resource Tracking**: `GpuResourceTracker` tracks all mesh and texture handles; `GpuModule::onShutdown` invalidates them before destroying `GpuDevice`, making handles inert and preventing GPU shutdown hangs.
- **Tests & Samples**: Pure C99 test suite in `tests/c/` (`mge_c_tests`), zero-asset example `examples/c_hello`, and package verification in `samples/c_consumer`. Full guide in `docs/C_API.md`.

## Python bindings (M10)
`mge` (`import mge`, Python 3.10+) wraps the engine via nanobind and scikit-build-core (ADR 0006, #162).
- **Build**: Top-level `-DMGE_BUILD_PYTHON=ON`, or `pip install .` / `pip install -e ".[test]"` from the repo root via `pyproject.toml`.
- **Wheels (#184)**: `.github/workflows/wheels.yml` (cibuildwheel, manylinux x86_64/aarch64, cp310/cp311 + abi3 cp312+); PyPI distribution name
  `minigameengine` (import `mge`), published on `v*` tags by trusted publishing (one-time PyPI setup in `docs/PYTHON.md`).
- **Module**: `_mge` nanobind module (`NB_STATIC`, `STABLE_ABI`). Output to `bindings/python/mge/`. Type stubs: `bindings/python/mge/_mge.pyi`.
- **GIL & Threading**: `Application.run()` releases GIL (`nb::call_guard<nb::gil_scoped_release>()`); callbacks into Python re-acquire it. All engine code runs main-thread only; background Python threads can run concurrently without deadlock.
- **ECS**: Built-in components (`Transform`, `Camera`, `CharacterController`, `RigidBody`) + arbitrary custom Python classes as components with weakref-safe release on entity destroy. Multi-component queries via `world.each()` and systems via `world.add_system()`.
- **Math**: `Vec2`, `Vec3`, `Vec4`, `Quat`, `Mat4` with operators, buffer protocol (`Py_buffer`), and zero-copy NumPy interop.
- **Tests & Examples**: Pytest suite in `bindings/python/tests/` (math, ECS, input, audio, voxel, GPU safety, lifecycle, GIL). Examples: `examples/python/hello.py` and `examples/python/headless_sim.py`. Guide: `docs/PYTHON.md`.

## C# (#187)
`bindings/csharp` (.NET 8): `Mge` (`Interop.Native` `[LibraryImport("mge_c")]` + safe `App.Run(Config, Game)`, `SafeHandle` `Mesh`/`Sound`),
`Mge.Tests` (xunit, headless, not parallel), `Hello`. `MGE_C_LIB_DIR` points the loader at `libmge_c`. `docs/CSHARP.md`; CI job `csharp`.
## Rust (#185)
`bindings/rust`: `mge-sys` (bindgen from `mge_c.h`, links shared `mge_c`; `MGE_C_LIB_DIR=<dir with libmge_c>` or built via CMake) +
`mge` (safe: `mge::run(&Config, impl Game)`, `App` methods, RAII `Mesh`/`Sound`). Main thread only, one app at a time. `docs/RUST.md`;
CI job `rust` (build, test, clippy -D warnings, fmt, hello offscreen). Locally: `LIBCLANG_PATH=/usr/lib/llvm-18/lib`.

## Assets (ADR 0004, #65, `docs/ASSETS.md`)
Loaders (`Texture2D::fromFile`, `AudioModule::loadWav`, `loadTtfFontFile`, `platformer::loadLevel`) take paths **relative to the asset
root** (or absolute) and resolve them with `mge::assetPath` themselves – don't wrap them in `assetPath(...)`, never `"../assets/..."`.
The root is resolved lazily and silently (override: `MGE_ASSET_DIR`; `MGE_SOURCE_ASSET_FALLBACK=OFF` disables the source‑tree
fallback, as the zero‑asset CI job does). Loaders live in modules, never in `mge_core`; failures are logged and return an invalid value.
`AssetManager` (#219, core, `app.assets()` on `jobs()`, `update()`d by `run()` before Update): `registerLoader(AssetLoader<T, Staged>{read
(worker: IO+decode), create (main thread: upload)})`; `load<T>(path)` → `Handle<T>` at once (ready later, in request order, per-frame
budget `setFrameBudget(ms)`), `loadNow`, `finishAll`, `progress()`; de-duplicated by type+path, freed with the last handle; hot reload
(`setHotReload(true)` / `reloadChanged()`: same handle, `version()` bumps, failed reload keeps the old value). Loaders:
`registerGraphicsAssetLoaders(assets, device)` (Texture2D, GpuModel), `registerTextAssetLoader` (`TextAsset`).
Packs (#219): `mge pack` → `assets.pak` (`writeAssetPack`/`AssetPack`); auto-mounted from `MGE_ASSET_PACK` or `<exe dir>/assets.pak`,
`mountAssetPack(file)`; **every loader reads through `readAssetFile(path)`** (packs first, then disk) – new loaders must too.
KTX2 (#385): `Texture2D` detects KTX2 by content (BC7 / ASTC 4×4 / RGBA8 + mips; BC7 decoded when unsupported, no ASTC fallback);
`mge texture compress` (bc7enc/astcenc in the CLI only) writes them bottom-up; `mge pack --compress-textures [--texture-dir p]`.

## Serialization (#208, core, headless, ADR 0007)
`<mge/core/serial/Reflection.h>`: `Reflection` + `MGE_REFLECT(reflection, Type, field…)` (member pointers; `FieldCodec<T>` for
bool/numbers/enums/string/glm/quat/`Entity`/vector, specialize for more); `registerCoreComponents` (Transform, Parent, Camera, LodGroup, lights).
`Scene.h`: `saveScene(registry, reflection[, {entities}])` → JSON `{"format":"mge-scene","entities":[{id, components}]}`,
`loadScene` (entity refs remapped, unknown data → warnings), `instantiatePrefab(…, prefab, overrides)`. Hot reload (#362): `SceneInstance::load` (by file id, in place),
`LiveScene(assets.load<SceneAsset>(path)).update(registry, reflection)`; dialogue: `DialogueAsset` + `runner.reload(program)`. `SaveFile.h`:
`writeSaveFile(path, value, version)` (binary JSON + CRC-32, temp + rename), `readSaveFile(path, current, {SaveMigration…})`
→ `SaveReadResult` (errors as values); `mge validate` checks scene files against `docs/schemas/scene.schema.json` (generated, #359), `encodeBinary/decodeBinary`, `crc32`. `saveComponents`/`loadComponents` (one entity in place).
Modules: `registerPhysicsComponents`, `BlockEdits` (voxel; edits per chunk by block name, `apply` in `onChunkInserted`,
`regenerateLoaded` after a load), `userDataPath(org, app)` (platform: `SDL_GetPrefPath`, env `MGE_USER_DATA_DIR`).
Sandbox: **F6/F9** quick save/load (`game/SandboxSave`), `SANDBOX_SAVE_SMOKE=1` smoke test.

## Dialogue (#221, core, headless, ADR 0009)
`<mge/core/dialogue/Dialogue.h>`: Yarn Spinner subset parsed at runtime. `DialogueProgram::parse(script, &error)` (nodes `title:`/`---`/`===`,
`Speaker: text #line:id`, `->` options (indented bodies, `<<if cond>>`), `<<if/elseif/else/endif>>`, `<<set $v to e>>`, `<<declare>>`,
`<<jump N>>`, `<<stop>>`, other `<<cmd args>>` → game, `{expr}`), `stringTable()`. `DialogueRunner r(program)`: `start(node)`, `advance()` →
`Step::Line/Options/Command/End`, `line()/options()/command()`, `choose(i)`, `set/get` variables, `visited()`, `setLocalization(&loc)`
(`#line:id` keys), `save()/load(json)`, `stepCount()`. UI: `ui::DialogueBox` (rich-text typewriter with `{p=s}` pauses, options, timed choices (`-> Say nothing. #timeout:6`, `choiceTimeScale`), portrait, transcript; #410). Built-in font has Latin-1 letters. Example `examples/dialogue`.

## Cutscenes (#541, `mge_narrative`)
`*.cutscene.json` (`"mge-cutscene"`) → `Cutscene` (`loadCutscene`, `registerCutsceneLoader`, `parseCutscene`); `CutscenePlayer`: `bind("Ana", root)`, `setCamera`,
`setDialogue(&runner)`, `play([section])`, `update(registry, dt)` before `updateSkinnedModels`, `takeEvents()`, `seek/skip`, `handleCommand` (`<<section x>>`). All it writes is a
function of section + time: a new track type goes in `trackKinds()` (Cutscene.cpp), in `evaluate`, and in the test that compares playing, seeking and skipping.

## Networking (#223, ADR 0011)
`mge_net` (headless): `Transport` (`UdpTransport::open(port)`, or `NetSimulator::createEndpoint(port)` for deterministic tests with
`setConditions({latencyMs, jitterMs, loss, duplicate})` + `advance(dt)`), `Connection` (reliable ordered / unreliable messages over
datagrams), `NetServer`/`NetClient` (`update(now)`, `events()`, `send`/`broadcast`). Everything is polled with explicit time.
Replication: `ReplicationServer(registry, reflection, server)` (`replicate(entity, owner)`, `update(now, dt)` returns session
events; interest: `ReplicationConfig::interestRadius` + `snapshotByteBudget`, `NetworkId::alwaysRelevant/relevanceRadius`,
`setFocus`, `clientStats`; `compactTransforms` quantized snapshots, `stats()` bytes/s;
lag compensation: `rewind(viewTime(client), client)` / `restore()`, example `examples/net_arena`) / `ReplicationClient(...)` (`update(now, dt, inputBytes)`, `interpolate(now)` before drawing); same `InputFunction` on both
sides (prediction + reconciliation); `sendEvent(name, json)`. Rollback: `RollbackSession(config, {save, load, advance})` →
`advance(localInput)` each fixed step, `messages()`/`receive()`. Lobby: `LobbyHost(server, name)` / `LobbyClient(client, name)`.

## Large worlds (#224)
`FloatingOrigin origin(threshold, granularity)`: world = `origin.origin()` (dvec3) + local (float). Each frame
`origin.update(registry, focus)` rebases root Transforms past the threshold and calls listeners (`rebasePhysics(registry, shift)`,
`emitter.shiftOrigin(shift)`, game state). `CellStreamer(registry, reflection, origin, PartitionSettings, loader, &jobs())`:
`update(focus)` loads cell scenes (`partitionScene` output, cell-relative roots) on workers and destroys unloaded cells.

## Lua (#188, ADR 0012, optional)
`-DMGE_LUA=ON` builds `mge_lua` (Lua 5.4.7 from the `lua/lua` GitHub mirror; local: `-DFETCHCONTENT_SOURCE_DIR_LUA=…`).
`LuaScripting lua(registry[, &reflection])`, `loadString/loadFile(module, …)` (files hot-reload), `LuaScript{module}` component +
`addLuaSystem(world, lua)`; scripts use `mge.get/set(entity, "Component")` (reflection). Sandboxed; errors logged, never fatal.

## Randomness
`<mge/core/Random.h>`: `Pcg32 rng(hash2i(x, z, seed), stream)`; never `rand()`. The sandbox world seed
defaults to `SandboxTerrain::kDefaultSeed` (1337).

## Logging
`#include <mge/core/Log.h>` → `MGE_LOG_INFO/WARN/ERROR/FATAL("Category", "text ", value)`, `MGE_ASSERT`
(Debug), `MGE_VERIFY` (always, returns bool). No `std::cout`/`cerr`/`printf`/`exit()` anywhere: log
and return an error instead. `Window::isValid()`, `GpuDevice::create` (nullptr), `Texture2D` (invalid) report failure.

Crash reports (#539, core `CrashReport.h`): `installCrashReports({directory, "Game 1.0"})` or `MGE_CRASH_DIR=<dir>`; written by signals, `std::terminate` and the
first `MGE_LOG_FATAL` (through `Log::setObserver`); `setCrashNote(key, value)`; read with `mge crash <file>`. What a signal handler calls can't allocate, lock or log.
C: `mge_crash_reports_*`, `mge_user_data_path`. Tests: `mge_crash_tests` (a child that dies; also in the CI's Windows job).

Platform services (#538, module `mge_services`, headless): `createPlatformServices({directory, achievements{id, title, description, stat, goal}, playerName, language,
steamAppId})` → Steam or local JSON, never null; `update(dt)` + `events()`, `unlock`, `addToStat` (goals unlock), `submitScore/requestScores` → request number answered by a
`ServiceEvent`, `writeFile/readFile`, `setPresence`, `openOverlay`. `SteamServices.cpp` only with `-DMGE_STEAMWORKS_SDK=<folder>` (never commit SDK files); its tests use the
imitation `tests/services/fake_steam`: extend it when the backend calls something new. C: `mge_services_*`.

Replays (#537, core `Replay.h`): `MGE_RECORD=<file>`, `MGE_REPLAY=<file>` (`MGE_REPLAY_FAST=1`), `mge replay <file> [--record|--show|--info]`; `app.replay()`: `record/play`,
`value("seed", now)`, `setStateHash(fn)` (default: every Transform), `divergedAt()`. New state in `InputState` goes in `InputCodec` (Replay.cpp) and raises `kFormat`.
C: `mge_replay_*`. Test `replay: platformer2d`.

Touch (#536): `input.touches()` (`setTouch/endTouch` in tests), core `Touch.h` `Gestures::update(input, dt, ignore)` → `events()`, `transform()`; UI
`touchStick/touchButton/wantsTouch`; `MGE_MOUSE_TOUCH=1`. C: `mge_input_touch_*`, `mge_gesture_*`, `mge_ui_touch_*`. Example `examples/ui_demo`.

Accessibility (#535): `ui::Subtitles` (`say`, `caption`, `follow(&SubtitleTrack, seconds)`, `update`, `draw(ui)`), `ui.setTextScale`, `Style::highContrast()`; core
`ColorVision.h` (`applyColorVision`, `contrastRatio`) + `GpuModule::setColorVision` / `MGE_COLOR_VISION` (whole image, UI too): change `ColorVision.cpp` and
`color_vision.frag` together. C: `mge_subtitle_*`, `mge_set_color_vision`. Example `examples/ui_demo` (`UI_DEMO_SCREEN=accessibility`).

## Gotchas you will trip on (details in docs/KNOWN_ISSUES.md)
- Chunks stream through `ChunkStreamer` (#57): load/mesh on worker threads, unload with hysteresis, pooled storage. Frustum culling via `CameraMatrices::frustum` (`Frustum::fromViewProjection`, `DepthRange::ZeroToOne` by default), drawing only.
- Headless runs: `SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy` (Vulkan through `VK_EXT_headless_surface`).
- GPU resources (`GpuMesh`, `Texture2D`, pipelines) must be released in `onShutdown`, before `GpuModule` destroys the device.
- `assets/levels` + `assets/sounds` are kept as 2D test data: `examples/platformer2d` (#45) loads them. Don't delete them.
- Size budgets are soft (`scripts/check-size.sh` warns, `--strict` enforces): growing a binary never fails CI. Refresh
  `cmake/size-budget.txt` when growth is expected (CI measured size + 10 %, rounded up to 4 KiB – from the CI `size` job summary).
- Stacked branches: merge PRs with merge commits (no squash/rebase), oldest first; update a branch with `git merge origin/main`.
