# Architecture

This document explains how the engine and the sandbox game fit together at runtime. For a
per‑file reference, see the `README.md` in each folder under `src/`.

## 1. Big picture

```
 game/                                     src/mge/  (one static library per folder)
 ────────────────────────                  ──────────────────────────────────────────────────────────────
 sandbox (exe) ─────────────────────────►  mge_main      main() → createApplication() → run()
   SandboxApp : mge::Application           mge_platform  PlatformModule: Window, SDL events → InputState/ActionMap
     addModule<PlatformModule>()           mge_gpu       GpuModule: SDL3 GPU device + swapchain, RAII handles, compute
     addModule<GpuModule>()                mge_graphics  MeshRenderer, Texture2D, Sky, SdfRenderer, 2D UI (embedded shaders)
     addModule<AudioModule>()              mge_audio     AudioModule: the Mixer on the audio device (SDL3 audio stream)
 sandbox_world (lib, headless) ─────────►  mge_voxel     BlockRegistry, VoxelWorld, ChunkMesher, LOD, ChunkStreamer
   SandboxBlocks, SandboxTerrain,          mge_physics   swept collision, CharacterController, RigidBody, SpatialHash
   SandboxSounds                           mge_procgen   MeshData, primitives, noise, SDF, terrain
                                           mge_gameplay  Attributes, abilities, items, inventories, quests and strategy (headless)
                                           mge_services  Achievements, leaderboards, cloud files: local or Steam (headless)
                                           mge_synth     Mixer (lock-free commands), samples, tones (headless)
                                           mge_core      Application runner + Module, ECS, cameras, Input, Log, Time, Profiler
                                                         (no SDL, no GPU)
 Third party: SDL3 (incl. SDL GPU → Vulkan) · glslang (build time) · GLM · stb_image (core: GLM only)
```

Each engine folder is its own static library (see `src/mge/README.md`), and the game is a
separate executable plus a `sandbox_world` library so its logic can be tested.
`-DMGE_BUILD_MODULES=OFF` builds only the headless modules (`mge_core`, `mge_procgen`,
`mge_voxel`, `mge_physics`, `mge_synth`), which CI checks on a machine without SDL.
The game plugs in through the `Application` / `createApplication` contract.

## 2. The entry‑point contract

```cpp
// src/mge/app/Main.cpp  (target mge_main – core only, no SDL)
int main(int, char**) {
    std::unique_ptr<mge::Application> app(mge::createApplication());   // implemented by the game
    return app->run();                                                  // 0 = ok, 1 = init failed
}
```

A game:
1. Subclasses `mge::Application` (`<mge/core/Application.h>`), passing an `ApplicationConfig`
   (title, size, `headless`, `maxFrames`).
2. Adds the **modules** it needs in its constructor, for example `addModule<PlatformModule>()`
   (window, events), `addModule<GpuModule>()` (SDL3 GPU) and `addModule<AudioModule>()`. A
   headless program adds none.
3. Overrides the hooks it needs: `bool onInit()`, `onUpdate(float dt)`, `onRender()`,
   `onShutdown()`. None are mandatory.
4. Defines `mge::Application* mge::createApplication()`.
5. Stops the loop with `requestStop()`.

## 3. Startup sequence – `Application::run()` (`src/mge/core/Application.cpp`)

1. Each module's `onInit(app)` runs **in the order the modules were added**. If one returns false,
   the modules already initialised are shut down in reverse and `run()` returns 1.
   - `PlatformModule` initialises SDL video and creates the resizable `Window` from the config.
   - `GpuModule` creates the SDL GPU device (Vulkan; validation in Debug), claims the window and
     sets the present mode from `config.vsync`.
   - `AudioModule` opens an SDL3 audio device stream (float32 stereo 48 kHz) whose callback renders
     the `Mixer` on SDL's audio thread (no device → silent, not fatal).
2. The game's `onInit()` runs, with modules ready (for example the GPU device exists). If it returns
   false, all modules are shut down and `run()` returns 1.

## 4. Frame loop

```
while running:
    for module in modules:  module.onFrameBegin(app)   ← Platform: input.beginFrame, poll SDL events
                                                          (QUIT → requestStop, window-event callback, input)
                                                          Gpu: acquire command buffer + swapchain image,
                                                          app.setViewport(swapchain size)
    if a module requested stop: break                  ← no update/render for that frame
    raw = clock.now() − last  (clamped to maxFrameTime = 0.25 s)
    accumulator += raw × timeScale
    while accumulator ≥ 1/tickRate and steps < 5:      ← fixed timestep (extra backlog is dropped)
        world.run(Fixed); onFixedUpdate(1/tickRate)
    alpha = accumulator / (1/tickRate)
    world.run(Update); onUpdate(raw × timeScale)
    CameraSystem::update(registry, viewport)            ← autoAspect cameras follow the window
    world.run(Render); onRender()
    for module in modules:  module.onFrameEnd(app)     ← Gpu: submit (SDL presents)
    frameCount++ ; stop when frameCount == config.maxFrames (if > 0)
```

The game reads input through `PlatformModule::actions()` / `input()` (core `ActionMap` / `InputState`).
Raw SDL events (`setEventCallback`) are only used for window events.

Time is app‑owned (`app.time()`, see `src/mge/core/README.md`). The sandbox has no fixed‑step
simulation yet: it moves the camera and streams chunks in `onUpdate(dt)`. Pausing (`P`) sets the
time scale to 0, which freezes the camera (scaled `dt` = 0) while tile animations and the FPS log
use `time().unscaledDelta()`.

## 5. Shutdown sequence

After the loop: if the game used `app.jobs()`, the run waits for every job to finish (they may
use game data). Then the game's `onShutdown()` runs. SandboxApp frees its GPU meshes, atlas and
renderer there, while the GPU device still exists. Then each **initialised** module's
`onShutdown(app)` runs in **reverse order**: Audio closes the device, Gpu waits for the GPU,
releases the window and destroys the device, then Platform destroys the window. Finally
`main()` destroys the `Application`.

SDL lifetime (#17): each module owns its SDL subsystem (`PlatformModule` → video,
`AudioModule` → audio) via `SDL_InitSubSystem`/`SDL_QuitSubSystem`. Whichever module releases the
last subsystem calls `SDL_Quit()`, exactly once. The game's GPU resources are freed in
`onShutdown`, before the device goes away. The full lifecycle runs clean under ASan/UBSan
(`asan` preset).

## 6. Rendering pipeline (SDL3 GPU, #28–#30)

The engine renders through the **SDL3 GPU API** (Vulkan; Metal/D3D12 later). The OpenGL/GLEW
renderer was deleted in #40. Cameras are core ECS components (#32).

### Frame flow
1. `PlatformModule::onFrameBegin`: poll SDL events, update the input.
2. `GpuModule::onFrameBegin`: acquire a command buffer and the swapchain image (`frame()`; null
   while minimised).
3. Game `onFixedUpdate` / `onUpdate`. Uploads, such as chunk meshes or atlas tiles, are copy passes
   on their own command buffers.
4. Game `onRender`: `MeshRenderer::begin` opens a render pass (clear colour + depth), the game
   issues `draw` calls, `end` closes it. 2D UI on top (#42): `Renderer2D::begin`, then rects/text,
   then `flush(cmd, swapchain)` opens a second render pass that loads the 3D image instead of
   clearing it.
5. `GpuModule::onFrameEnd`: submit; SDL presents.

### Vertex format
`GpuVertex { vec3 position; vec3 normal; vec4 color; vec2 uv; }` (48 bytes, interleaved, from
`MeshData` via `device.uploadMesh`). Shader locations: 0 position, 1 normal, 2 colour, 3 uv. All
four are uploaded; the GL path never sent the colour (KI#13).

### Shaders
GLSL compiled to SPIR‑V at build time and embedded (`mge_add_shaders`, #29). No shader files are
read at runtime.

| Shader | Where | Inputs |
|--------|-------|--------|
| `mesh.vert/.frag` | `mge_graphics` | vertex UBO `{viewProjection, model}` (set 1); fragment sampler `albedo` (set 2) and `Lighting` UBO (set 3); output `texture × vertexColor × (hemisphere ambient + sun)`, mixed with fog |
| `mesh_cutout.frag` | `mge_graphics` | as `mesh.frag`, discards alpha < 0.5 (Cutout pass) |
| `triangle.*` | `examples/gpu_triangle` | vertex UBO `{angle, aspect}` |

### Sandbox frame (`onRender`)
1. `MeshRenderer::begin` clears to sky blue `(0.5, 0.7, 1.0)` and clears depth (D32 or D24).
2. Camera: `cameraMatrices(transform, camera, viewport())` from the camera entity, passed with its
   position (for fog). The lighting (sun, sky/ground ambient, fog in the sky colour, ending at the
   render distance) is set once in `onInit` (#33). Its aspect is
   set by `CameraSystem`; the projection uses SDL GPU's NDC (Y up, Z in [0, 1]).
3. Every chunk inside the camera frustum (`CameraMatrices::frustum`) adds three items to the
   `RenderQueue` (#31), with `model = translate(chunkOrigin)` and the atlas.
4. The queue sorts by pass, then by depth, and `MeshRenderer::submit` draws it:
   - **Opaque**, front‑to‑back: depth test + write, back‑face culling (CCW = front), no blending.
   - **Cutout**, front‑to‑back: the same, but pixels with alpha < 0.5 are discarded (leaves,
     plants).
   - **Transparent**, back‑to‑front: alpha blending, depth test without writes (water, lava,
     glass).
5. Debug lines (F3/F4, `DebugDraw`, #38): depth‑tested, not depth‑writing, drawn after the queue.
6. F1 overlay (`DebugOverlay` on `Renderer2D`, #43): FPS, frame‑time graph, CPU vs swapchain wait and
   counters, in a second render pass over the scene.
7. Every 5 s the average FPS and per‑pass draw calls and triangles are written to the Debug log.

### Textures
`Texture2D::fromFile` (stb_image → RGBA8) stores the image flipped vertically, so the engine's
GL‑style UVs (v up) keep working, and keeps a CPU copy. The water and lava animation copies
32×32 tiles from that original image every 0.2 s (`copyFromOriginal` → a copy‑pass upload) into
tiles 207 / 239. Sampling is nearest, clamped to the edge.

The sandbox can switch (`M`) to an atlas **generated by code** (`sandbox::buildProceduralAtlas`,
`mge::texgen`, #34), with the same tile positions, uploaded with `Texture2D::fromPixels`. With
`SANDBOX_ATLAS=procedural` no image file is read.

## 7. Voxel world (`mge_voxel` + game)

The engine module [`mge_voxel`](../src/mge/voxel/README.md) owns the data and the meshing; the game supplies content.

- **Blocks:** `BlockRegistry` (id 0 = air). Each `BlockDesc` sets solid, opaque, shape (Cube /
  Cross / None), a colour (procedural path) and/or atlas tiles per face (asset path). The sandbox
  registers 20 blocks with both (`game/SandboxBlocks.cpp`).
- **Chunks:**
  - 16³ `BlockId`s, stacked in all three axes (`ChunkCoord {x, y, z}`).
  - Block `(x, y, z)` occupies `[x, x+1)³`.
  - Coordinates go world → chunk → local with floor division, so negatives work.
- **World:** `VoxelWorld` maps `ChunkCoord` → chunk.
  - It generates chunks through a `TerrainGenerator`, which must be deterministic and independent
    of load order.
  - It answers `getBlock` / `setBlock` / `isSolid` in world coordinates; unloaded chunks read as air.
  - It keeps dirty flags: a new chunk dirties its loaded neighbours, and `setBlock` on a border also
    dirties the neighbour.
- **Generation (sandbox):** `SandboxTerrain`, from a seed.
  - Height = simplex fbm hills + ridged mountains under a low‑frequency mask, in a 64‑block world
    (4 vertical chunks). Water is at 20.
  - Biomes come from height plus temperature/moisture noise: plains (grass, trees, flowers),
    desert, mountains, shore.
  - 3D‑noise tunnel caves, which never break the floor or the surface.
  - Each column is a pure function; a `Pcg32` per column (stream 1 terrain, stream 2 decoration)
    gives a deterministic world with no global RNG state.
  - Trees from columns up to 2 blocks outside the chunk are replayed too, so they cross borders intact.
- **Meshing:** `buildChunkMesh(world, coord)` returns opaque and transparent `MeshData` in
  chunk‑local space.
  - A face is hidden only by an opaque cube, or by the same transparent block (water against water).
  - Cross shapes are used for plants.
  - Neighbours across borders are read from the world. Loading a chunk dirties its loaded
    neighbours, so seams heal on the next re‑mesh.
  - Greedy meshing merges faces of colour‑only cubes. Optional per‑vertex AO is written into the colour.
- **Streaming** (`mge::ChunkStreamer`, #56/#57/#503). Every frame `update(cameraChunk)`:
  1. collects what the jobs have finished, nearest first: generated chunks are inserted into the world; meshes
     are handed to the game if still current;
  2. unloads columns beyond load radius + 2 (hysteresis) and frees their GPU meshes; storage goes
     to `VoxelWorld`'s pool;
  3. asks for the meshes of dirty chunks whose neighbours have data, from a `ChunkSnapshot` taken on the
     main thread;
  4. asks for the missing chunks.

  What is asked for goes to a priority queue of the streamer's own, not to the `JobSystem`: at most one job per
  thread takes the nearest chunk from it, does it and goes to the end of `app.jobs()`'s queue again. So the order
  follows the camera until a thread starts a chunk, and other systems' jobs wait for one chunk at most.

  Chunks in flight and results applied per frame are capped. A result for a chunk that was unloaded,
  or edited after the request, is discarded. Memory is bounded by the unload ring (plus an optional
  `maxLoadedChunks`), and main‑thread work stays at a few ms per frame (about 1.5 ms worst case in
  Debug in `headless_smoke`).
- **Collision:** `FlyController` (core) moves axis by axis (X, Z, Y) and asks a callback whether its AABB
  (±0.3 around the eye) overlaps any solid block. The sandbox converts the box corners with
  `blockAt` and asks `VoxelWorld::isSolid`.

## 8. Static singletons

None. Time is owned by the `Application` (#12), input by `PlatformModule` (#15), and audio by
`AudioModule` and its `Mixer` (#46, which removed the static `AudioManager`).

## 9. Ownership summary

| Object | Owner | How freed |
|--------|-------|-----------|
| `Application` | `main()` (`std::unique_ptr`) | RAII after `run()` returns |
| Modules | `Application::m_modules` | `onShutdown` in reverse order, then destroyed with the app |
| `Window` | `PlatformModule` (unique_ptr) | reset in `PlatformModule::onShutdown`, after `GpuModule` released it |
| Chunk data | `VoxelWorld` (`unique_ptr` per chunk) | `unloadChunk` or with the world |
| Chunk GPU meshes | `SandboxApp::m_gpuChunks` (`GpuMesh`: move‑only GPU buffers) | cleared in `SandboxApp::onShutdown`, before the `GpuModule` destroys the device |
| GPU device | `GpuModule` (`unique_ptr<GpuDevice>`) | `onShutdown`: wait idle, release the window, destroy |
| GPU buffers, textures, samplers, pipelines | Move‑only `GpuHandle`s (`GpuMesh`, `Texture2D`, `MeshRenderer` members) | released by their destructors, before the `GpuDevice` |

## 10. Asset architecture (procedural-first, assets optional)

Following [ADR 0004](adr/0004-procedural-first-assets-optional.md) and [docs/ASSETS.md](ASSETS.md):
- Every system provides a code/math path (procedural textures, SDFs, primitives, synthesized audio, embedded font).
- External asset loading (PNGs, TTF fonts, WAV sounds, level maps) is an optional, supported path via `<mge/core/Assets.h>` (`mge::assetPath`) and module-level loaders.
- Loaders live in modules (`mge_graphics`, `mge_audio`) or game logic, never in `mge_core` ([ADR 0003](adr/0003-headless-core.md)).
- Shaders are compiled to SPIR-V at build time and embedded directly into binaries.
- Zero-asset execution is verified in CI: code-only builds run cleanly from an empty directory outside the repo with no asset warnings or accesses.
