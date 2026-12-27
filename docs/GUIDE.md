# miniGameEngine User Guide

Welcome to the comprehensive **miniGameEngine (MGE)** user guide. This document covers the architecture, subsystems, and workflows for building games with the engine.

MGE is designed around three architectural pillars:
1. **Procedural-first, assets optional** ([ADR 0004](adr/0004-procedural-first-assets-optional.md)): Every subsystem provides a mathematical, code-driven generation path. An entire game can compile into a single self-contained binary with zero external asset files. When you want external PNGs, TTFs, or WAVs, clean loaders are readily available.
2. **Headless core & modules** ([ADR 0003](adr/0003-headless-core.md)): Core game logic, ECS, physics, voxel worlds, procedural math, and sound synthesis depend solely on the standard library and GLM math. They run and test headless without a window, display server, or GPU. Windowing, GPU rendering, and device audio streaming live in modular layers.
3. **Modern SDL3 GPU graphics** ([ADR 0001](adr/0001-sdl3-gpu-over-raw-vulkan.md)): High-level 3D mesh rendering, procedural sky, SDF raymarching, and 2D immediate UI built on SDL3's cross-platform GPU abstraction (Vulkan, Metal, Direct3D 12) with compile-time embedded SPIR-V shaders.

> [!TIP]
> Looking for a quick 10-minute setup? See [Your First Game](FIRST_GAME.md) for a concise jump-start tutorial.

---

## Table of Contents

1. [Getting Started](#1-getting-started)
2. [Modules & the Headless Core](#2-modules--the-headless-core)
3. [Application Loop & Time](#3-application-loop--time)
4. [Input Actions](#4-input-actions)
5. [Entities & Systems (ECS)](#5-entities--systems-ecs)
6. [Procedural Generation (Procgen)](#6-procedural-generation-procgen)
7. [Voxel Worlds](#7-voxel-worlds)
8. [Rendering](#8-rendering)
9. [Physics & Collisions](#9-physics--collisions)
10. [Synthesized Audio](#10-synthesized-audio)
11. [Profiling & Debugging](#11-profiling--debugging)
12. [Assets: Code vs Files](#12-assets-code-vs-files)
13. [Step-by-Step Tutorial: Building a Code-Only Game](#13-step-by-step-tutorial-building-a-code-only-game)
14. [Networking](#14-networking)
15. [Gameplay: Stats, Abilities, Items, Quests and Strategy](#15-gameplay-stats-abilities-items-quests-and-strategy)

---

## 1. Getting Started

### System Dependencies

MGE requires a C++17 compiler, CMake 3.21+, and Vulkan graphics drivers:

- **Linux (Fedora)**:
  ```bash
  sudo dnf install gcc-c++ cmake ninja-build SDL3-devel glslang mesa-vulkan-drivers mesa-libGL-devel
  ```
- **Linux (Ubuntu 24.04)**:
  ```bash
  sudo apt-get install build-essential cmake ninja-build glslang-tools libvulkan-dev libasound2-dev libx11-dev libxcursor-dev libxi-dev libxrandr-dev libxinerama-dev libwayland-dev
  ```
  *(On Ubuntu, SDL3 is automatically fetched and built statically from source via CMake FetchContent).*
- **Headless / CI / Virtual Machines**:
  Mesa Lavapipe provides CPU Vulkan rendering for offscreen execution:
  ```bash
  # Linux package: mesa-vulkan-drivers (Ubuntu) or mesa-dri-drivers (Fedora)
  export VK_DRIVER_FILES="/usr/share/vulkan/icd.d/lvp_icd.x86_64.json"
  ```

### CMake Presets

The project uses `CMakePresets.json` to standardize build profiles:

| Preset | Build Type | Features | Primary Use |
| :--- | :--- | :--- | :--- |
| `dev` | Debug | Full warnings enabled | Local iterative development |
| `release` | Release | Optimized (`-O3`), asserts stripped | Production releases and benchmarks |
| `ci` | Debug | Warnings treated as errors (`-Werror`) | Pre-commit validation and CI builds |
| `asan` | Debug | AddressSanitizer + UndefinedBehaviorSanitizer | Memory corruption and UB detection |
| `tsan` | Debug | ThreadSanitizer (headless modules) | Data race verification |
| `minsize` | MinSizeRel | Size optimized (`-Os`), LTO/IPO, stripped | Binary size budget enforcement |

Configure and build with CMake:
```bash
cmake --preset dev
cmake --build --preset dev
```

### Creating Games with `scripts/new-game.sh`

MGE provides a project generator script that sets up new games in `examples/<name>`:

```bash
# Standard windowed game with Platform, GPU, Graphics, and Audio modules
scripts/new-game.sh my_game

# Headless simulation without window, GPU, or SDL (pure logic, tests, or servers)
scripts/new-game.sh my_sim --headless
```

Reconfigure and run your new game in one step:
```bash
cmake --preset dev
cmake --build --preset dev --target run-my_game
```

---

## 2. Modules & the Headless Core

MGE cleanly separates headless mathematical algorithms from OS and hardware interfaces.

```
┌────────────────────────────────────────────────────────┐
│                      game / executable                 │
├──────────────────────────┬─────────────────────────────┤
│   Hardware Modules       │   Headless Engine Modules   │
│   (SDL3 Window & GPU)    │   (Pure C++17 & GLM math)   │
├──────────────────────────┼─────────────────────────────┤
│  mge_platform (Window)   │  mge_core (App, ECS, Time)  │
│  mge_gpu (SDL3 GPU)      │  mge_procgen (Mesh, Noise)  │
│  mge_graphics (Renderer) │  mge_voxel (Chunks, Mesher) │
│  mge_audio (Audio stream)│  mge_synth (Mixer, Synthesizer)
│                          │  mge_physics (Swept AABB)   │
└──────────────────────────┴─────────────────────────────┘
```

### Headless Libraries (Always Available)

These libraries compile even when `MGE_BUILD_MODULES=OFF` on systems without windowing or graphics libraries:
- **`mge_core`**: Application runner, module system, Entity-Component-System (ECS), input maps, logging, math geometry (`Aabb`, `Ray`, `Plane`), time management, and PCG32 random generators.
- **`mge_procgen`**: CPU mesh data representation (`MeshData`), procedural 3D primitives, mesh operations (welding, normal calculation, extrusions, lathe), procedural noise, and Signed Distance Fields (SDF).
- **`mge_voxel`**: Block definitions, chunk data storage, voxel terrain generation, multi-threaded chunk meshing, and fast DDA voxel raycasting.
- **`mge_synth`**: Lock-free procedural audio mixer, PolyBLEP synthesizer oscillators, ADSR envelopes, resonant filters, sfxr-style sound parameters, and tracker song sequencer.
- **`mge_physics`**: Continuous swept AABB voxel collision, 3D uniform spatial hashing, character controller simulation, and rigid body physics.

### Hardware Modules (Optional Additions)

Games register hardware modules during `Application` construction:
```cpp
#include <mge/mge.h>

class MyGame : public mge::Application {
public:
    MyGame() : mge::Application(makeConfig()) {
        addModule<mge::PlatformModule>(); // SDL3 window creation & event polling
        addModule<mge::GpuModule>();      // SDL3 GPU device & swapchain
        addModule<mge::AudioModule>();    // Audio callback stream for mge_synth
    }
};
```

---

## 3. Application Loop & Time

The engine controls the main loop and coordinates timesteps across modules and game code.

### Application Lifecycle Hooks

| Hook | Timestep | Purpose |
| :--- | :--- | :--- |
| `constructor` | Pre-init | Call `addModule<T>()` to select required modules. |
| `bool onInit()` | Once | Modules are initialized; window and GPU device exist. Return `false` to abort. |
| `onFixedUpdate(fixedDt)`| Fixed 60 Hz | Deterministic physics simulation, movement, and gameplay rules. |
| `onUpdate(dt)` | Variable | Frame-dependent logic: camera smoothing, input sampling, UI animations. |
| `onRender()` | Variable | Drawing commands to `MeshRenderer`, `SdfRenderer`, and `Renderer2D`. |
| `onShutdown()` | Once | Release GPU resources before `GpuModule` shuts down the GPU device. |

### Timestep Control & Time Queries

Access time state using `time()`:
```cpp
// Scaled delta time (seconds elapsed since last frame; 0 when paused)
float dt = time().delta();

// Real wall-clock delta time (unaffected by pause, useful for UI animations)
float unscaledDt = time().unscaledDelta();

// Fixed timestep duration (default 1/60 s)
float fixedDt = time().fixedDelta();

// Interpolation fraction [0, 1) between the previous and current fixed physics steps
float alpha = time().alpha();

// Total elapsed time in seconds
double total = time().elapsed();

// Pause or slow motion
time().setTimeScale(0.0f); // Paused
time().setTimeScale(0.5f); // Half speed
time().setTimeScale(1.0f); // Normal speed
```

### Deterministic Headless Testing

For tests and simulations that must yield identical results across all machines, use `mge::ManualClock`:
```cpp
class HeadlessSim : public mge::Application {
public:
    HeadlessSim() : mge::Application(makeConfig()) {
        // Runs at exactly 60 steps per second with zero drift or OS timer jitter
        setClock(std::make_unique<mge::ManualClock>(1.0 / 60.0));
    }
};
```

---

## 4. Input Actions

MGE decouples physical hardware inputs (keys, mouse buttons) from game logic through **Action Maps**.

### Binding Actions and Axes

Bind named actions once in `onInit()`:
```cpp
auto& actions = m_platform->actions();

// Digital actions (multiple keys can map to the same action)
actions.bind("Jump", mge::Key::Space);
actions.bind("Jump", mge::MouseButton::Right);
actions.bind("Quit", mge::Key::Escape);

// 1D Axis bindings (positive key, negative key -> returns -1.0 .. +1.0)
actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
actions.bindAxis("MoveZ", mge::Key::S, mge::Key::W);
```

### Querying Actions

Query state during `onUpdate()` or `onFixedUpdate()`:
```cpp
// Check if an action is currently held down
if (m_platform->isActionDown("Jump")) { /* ... */ }

// Check if an action was pressed this exact frame (rising edge)
if (m_platform->wasActionPressed("Jump")) { /* ... */ }

// Check if an action was released this frame (falling edge)
if (m_platform->wasActionReleased("Jump")) { /* ... */ }

// Query axis value in range [-1.0, 1.0]
float moveX = m_platform->axis("MoveX");
float moveZ = m_platform->axis("MoveZ");
```

### Mouse Look & Pointer Locking

Capture and lock the mouse cursor for first-person or flight cameras:
```cpp
// Lock the mouse to the center of the window
m_platform->setCursorLocked(true);

// Read relative delta movement in pixels accumulated this frame
mge::Vec2f mouseDelta = m_platform->input().mouseDelta();
float lookYaw   = mouseDelta.x * 0.002f;
float lookPitch = mouseDelta.y * 0.002f;
```

---

## 5. Entities & Systems (ECS)

MGE includes a high-performance, lightweight Entity-Component-System (ECS) based on sparse sets.

### Entities and Components

Components are plain C++ data structs. Entities are lightweight handles:

```cpp
struct Velocity {
    glm::vec3 value{0.0f};
};

struct Health {
    int current = 100;
    int max = 100;
};

// Creating an entity and attaching components
mge::Registry& registry = world().registry();
mge::Entity player = registry.create();

registry.add<mge::Transform>(player, glm::vec3(0.0f, 1.0f, 0.0f));
registry.add<Velocity>(player, glm::vec3(0.0f, 0.0f, 5.0f));
registry.add<Health>(player, 100, 100);

// Querying components
if (registry.has<Health>(player)) {
    Health& hp = registry.get<Health>(player);
    hp.current -= 10;
}
```

### Iteration & Multi-Component Views

Iterate over all entities with specific components:
```cpp
// Iterate over a single component
registry.each<Health>([](mge::Entity e, Health& hp) {
    if (hp.current <= 0) { /* handle death */ }
});

// Multi-component view
registry.view<mge::Transform, Velocity>().each(
    [](mge::Entity e, mge::Transform& transform, Velocity& vel) {
        transform.position += vel.value * (1.0f / 60.0f);
    });
```

For the few sets of components that you visit most, call `registry.group<mge::Transform, Velocity>()` once at the start: the
same loop then goes through packed arrays, several times as fast (`src/mge/core/README.md`, "Groups").

### System Phases

Register systems to execute automatically in designated phases:
```cpp
// Fixed simulation phase (runs inside onFixedUpdate at 60 Hz)
world().addSystem(mge::SystemPhase::Fixed, "movement", [](mge::World& w, float dt) {
    w.registry().view<mge::Transform, Velocity>().each(
        [dt](mge::Entity, mge::Transform& t, Velocity& v) {
            t.position += v.value * dt;
        });
});

// Update phase (runs every frame)
world().addSystem(mge::SystemPhase::Update, "decay", [](mge::World& w, float dt) {
    // Frame-rate dependent animations, timers, particle lifespans
});
```

Systems run one after another, on the main thread. One that says which components it reads and writes can run at the same time as
others that don't touch the same ones, with the same result:
```cpp
world().addSystem(mge::SystemPhase::Fixed, "hunger", mge::SystemAccess().reads<Species>().writes<Hunger>(),
                  [](mge::World& w, float dt) { /* On any thread: no entities created, no events, no GPU */ });
```
What it has to declare, and what it can't do, is in the [core README](../src/mge/core/README.md).

### Hierarchical Transforms

Entities can form parent-child hierarchies using `mge::Parent` and `mge::WorldTransform`:
```cpp
mge::Entity parent = registry.create();
registry.add<mge::Transform>(parent, glm::vec3(10.0f, 0.0f, 0.0f));

mge::Entity child = registry.create();
registry.add<mge::Transform>(child, glm::vec3(0.0f, 2.0f, 0.0f));
registry.add<mge::Parent>(child, parent);

// TransformSystem computes world space matrices for all children
mge::TransformSystem::update(registry);
glm::vec3 worldPos = registry.get<mge::WorldTransform>(child).position; // (10, 2, 0)
```

---

## 6. Procedural Generation (Procgen)

The `mge_procgen` library provides procedural geometry, noise functions, and signed distance fields.

### `MeshData`

`MeshData` stores geometric vertices in Structure-of-Arrays (SoA) format with positions, normals, colors, UVs, and triangle indices:

```cpp
mge::MeshData mesh;
uint32_t v0 = mesh.addVertex({-1, 0, -1}, {0, 1, 0}, {1, 1, 1, 1}, {0, 0});
uint32_t v1 = mesh.addVertex({ 1, 0, -1}, {0, 1, 0}, {1, 1, 1, 1}, {1, 0});
uint32_t v2 = mesh.addVertex({ 1, 0,  1}, {0, 1, 0}, {1, 1, 1, 1}, {1, 1});
uint32_t v3 = mesh.addVertex({-1, 0,  1}, {0, 1, 0}, {1, 1, 1, 1}, {0, 1});
mesh.addQuad(v0, v1, v2, v3);

// Validation and debug export
std::string error = mesh.validate(); // Returns empty string when valid
mge::writeObj(mesh, "model.obj");    // Export directly to Wavefront OBJ
```

### 3D Primitives (`<mge/procgen/Primitives.h>`)

Watertight procedural primitives centered at the origin:
```cpp
// Plane in XZ, facing +Y
mge::MeshData ground = mge::primitives::plane(20.0f, 20.0f, 4, 4);

// Box with flat faces
mge::MeshData cube = mge::primitives::box(glm::vec3(1.0f));

// UV Sphere (latitude/longitude rings)
mge::MeshData sphere = mge::primitives::uvSphere(0.5f, 32, 16);

// Geodesic Icosphere (subdivided icosahedron, uniform vertices)
mge::MeshData ico = mge::primitives::icosphere(0.5f, 2);

// Cylinder, Cone, Torus, Capsule
mge::MeshData cyl = mge::primitives::cylinder(0.5f, 2.0f, 32);
mge::MeshData cone = mge::primitives::cone(0.5f, 1.5f, 32);
mge::MeshData ring = mge::primitives::torus(1.5f, 0.3f, 32, 16);
mge::MeshData capsule = mge::primitives::capsule(0.4f, 1.2f, 32, 8);
```

### Mesh Operations (`<mge/procgen/MeshOps.h>`)

Transform, combine, and manipulate meshes in memory:
- `transformMesh(mesh, matrix)`: Transform positions and normals.
- `mergeMeshes(meshA, meshB)`: Concatenate two meshes with index offsetting.
- `weldVertices(mesh, epsilon)`: Merge duplicate vertices while preserving UV seams.
- `recomputeNormals(mesh, NormalMode::Smooth | Flat)`: Area-weighted normal recalculation.
- `extrude(polygon2D, depth)`: Extrude 2D polygons into watertight 3D volumes.
- `lathe(profile2D, segments)`: Revolve a 2D curve around the Y-axis.

### Coherent Noise (`<mge/procgen/Noise.h>`)

Deterministic 2D and 3D noise functions seeded with `mge::Pcg32`:
```cpp
mge::Noise noise(1337);

// Basic coherent noise [-1, 1]
float v = noise.perlin(x * 0.05f, z * 0.05f);
float s = noise.simplex(x, y, z);
float w = noise.worley(x, z).f1; // Cellular / Voronoi distance

// Fractal Brownian Motion (fBm)
mge::FractalSettings settings{/*octaves=*/5, /*frequency=*/0.01f};
float elevation = noise.fbm(mge::NoiseType::Simplex, x, z, settings);

// A whole row at once: the same values, about four times as fast
noise.fbmBatch(mge::NoiseType::Simplex, xs.data(), zs.data(), heights.data(), heights.size(), settings);
```

### Signed Distance Fields (`<mge/procgen/Sdf.h>`)

Evaluate signed mathematical shapes ($d < 0$ inside, $d = 0$ surface, $d > 0$ outside):
```cpp
auto sphere = mge::sdf::sphere(1.0f);
auto box = mge::sdf::box(glm::vec3(0.8f));

// Smooth boolean union (k = blend radius)
auto organic = mge::sdf::opSmoothUnion(sphere, box, 0.4f);

// Surface Nets: generate a 3D polygonal mesh from an SDF
mge::Aabb bounds({-2, -2, -2}, {2, 2, 2});
mge::MeshData mesh = mge::sdf::surfaceNets(organic, bounds, /*resolution=*/48);
```

---

## 7. Voxel Worlds

The `mge_voxel` library provides a high-performance voxel engine for infinite, destructible block worlds.

### Block Registry & Shapes

Register block types with render layers and shapes:
```cpp
mge::BlockRegistry registry;

// 1. Solid opaque block with vertex colors
mge::BlockDesc stone;
stone.name = "stone";
stone.color = glm::vec4(0.5f, 0.5f, 0.52f, 1.0f);
stone.solid = true;
stone.opaque = true;
stone.shape = mge::BlockShape::Cube;
mge::BlockId stoneId = registry.add(stone);

// 2. Cutout block (leaves / plants with alpha testing)
mge::BlockDesc flower;
flower.name = "flower";
flower.color = glm::vec4(1.0f, 0.2f, 0.3f, 1.0f);
flower.solid = false;
flower.opaque = false;
flower.layer = mge::RenderLayer::Cutout;
flower.shape = mge::BlockShape::Cross; // Two intersecting diagonal quads
mge::BlockId flowerId = registry.add(flower);
```

### Voxel World & Terrain Generation

```cpp
class ProceduralTerrain : public mge::TerrainGenerator {
public:
    void generate(const mge::ChunkCoord& coord, mge::ChunkData& chunk) const override {
        // Generates 16x16x16 blocks statelessly from coordinate
        for (int z = 0; z < 16; ++z) {
            for (int x = 0; x < 16; ++x) {
                chunk.set(x, 0, z, 1); // Place base stone
            }
        }
    }
};

mge::BlockRegistry blockRegistry;
mge::VoxelWorld world(blockRegistry, std::make_unique<ProceduralTerrain>());
world.loadChunk({0, 0, 0});
world.setBlock({5, 2, 8}, stoneId); // Sets block in world space, marks chunk dirty
```

### Multi-Threaded Chunk Meshing & Streaming

- **Chunk Meshing**: `buildChunkMesh` inspects neighbor faces, skips hidden internal geometry, and separates triangles into `opaque`, `cutout`, and `transparent` sub-meshes.
- **Thread Safety**: Workers capture immutable `ChunkSnapshot` structs (18³ block IDs including a 1-block perimeter) and mesh concurrently on `JobSystem` background threads without locking `VoxelWorld`.
- **`ChunkStreamer`**: Automatically streams the columns of chunks around the player's position, nearest first, meshing new chunks and unloading distant ones.

### DDA Voxel Raycasting

Cast rays to detect targeted blocks for picking, breaking, and placing:
```cpp
mge::Ray ray(cameraPosition, cameraForward);
float maxReach = 6.0f;

auto hit = mge::raycastVoxels(world, ray, maxReach);
if (hit.has_value()) {
    glm::ivec3 targetBlock = hit->block;
    glm::ivec3 placePos = hit->block + hit->normal;

    // Break block
    world.setBlock(targetBlock, mge::kAir);
}
```

---

## 8. Rendering

MGE's rendering pipeline is built on SDL3 GPU with clean RAII handles and compile-time embedded SPIR-V bytecode.

### MeshRenderer & Three-Pass Geometry

`MeshRenderer` draws 3D geometry in three distinct passes:
1. **`MeshPass::Opaque`**: Depth testing on (`LESS`), depth write enabled, no alpha blending. Front-to-back sorting for early-Z hardware rejection.
2. **`MeshPass::Cutout`**: Depth testing on, depth write enabled, fragment shader discards pixels with alpha $< 0.5$ (e.g. foliage, fences).
3. **`MeshPass::Transparent`**: Depth testing on, depth write disabled, standard alpha blending (`SRC_ALPHA`, `ONE_MINUS_SRC_ALPHA`). Back-to-front sorting.

```cpp
m_renderer = std::make_unique<mge::MeshRenderer>(device, gpuModule->swapchainFormat());
mge::GpuMesh cubeMesh = device.uploadMesh(mge::primitives::box(glm::vec3(1.0f)));

void onRender() override {
    const mge::GpuFrame* frame = m_gpu->frame();
    if (!frame) return;

    if (m_renderer->begin(*frame->cmd, frame->swapchain, frame->width, frame->height, skyColor)) {
        m_renderer->setCamera(projectionMatrix * viewMatrix, cameraPosition);
        m_renderer->setLighting(m_lighting);

        // Batch rendering via RenderQueue
        m_queue.clear();
        m_queue.add({&cubeMesh, modelMatrix, nullptr, mge::MeshPass::Opaque, worldCenter});
        m_queue.sort(cameraPosition, cameraForward);
        m_renderer->submit(m_queue);

        m_renderer->end();
    }
}
```

With thousands of meshes, let the GPU cull and draw the queue: `m_scene = std::make_unique<mge::GpuScene>(device);` and
`m_renderer->setGpuScene(m_scene.get());`. The image stays the same (`src/mge/graphics/README.md`, GPU-driven drawing).

Particles by the hundred thousand (snow, rain, embers) go on the GPU, where they can also land on what the camera sees:
`GpuParticleEmitter` takes the same settings as `ParticleEmitter` (`src/mge/graphics/README.md`; `examples/blizzard`).

Bullet holes, stains and signs are decals: `placeDecal(world(), decal, hit.point, hit.normal)` puts one on whatever is there, and
a `DecalSet` has their pictures (`src/mge/graphics/README.md`; `examples/target_range`).

Large landscapes without blocks are a `Heightfield`: `addNoise` makes hills, `Terrain` draws them with up to 8 materials, and
`MeshCollider::fromHeightfield` lets bodies and `CapsuleCharacterController`s stand on them (`src/mge/procgen/README.md`,
`src/mge/graphics/README.md`; `examples/highlands`).

`renderer.drawWater` draws lakes and seas with waves. Metal and polished floors mirror the room when it has a `ReflectionProbe`,
and what is in view with `renderer.setScreenReflections` (`src/mge/graphics/README.md`; `examples/lagoon_hall`).

For fog with shafts of light through windows and halos around lamps there is `renderer.setVolumetricFog(settings, time)`
(`src/mge/graphics/README.md`; `examples/misty_chapel`).

Smooth edges and film-like motion come from `PostProcess`: `Antialiasing::Taa` and `motionBlur` (`src/mge/graphics/README.md`,
Temporal antialiasing; key 5 in `examples/postfx`).

### Lighting & Atmospheric Fog

Set scene lighting through `mge::Lighting`:
```cpp
mge::Lighting lighting;
lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));
lighting.sunColor = glm::vec3(1.0f, 0.95f, 0.85f);
lighting.skyAmbient = glm::vec3(0.40f, 0.45f, 0.55f);
lighting.groundAmbient = glm::vec3(0.20f, 0.18f, 0.16f);

// Linear distance fog
lighting.fog = true;
lighting.fogColor = glm::vec3(0.5f, 0.6f, 0.7f);
lighting.fogStart = 40.0f;
lighting.fogEnd = 160.0f;

m_renderer->setLighting(lighting);
```

### Procedural Sky & Day/Night Cycle

- **`SkyRenderer`**: Draws a procedural sky gradient with directional sun disc and twinkling night stars on a fullscreen triangle before opaque geometry.
- **`DayNight`**: Advances continuous game time (0..24 hours) and interpolates zenith, horizon, ground colors, sun position, and lighting parameters across keyframes (dawn, noon, sunset, night).

### Split Screen, Minimaps & Mirrors

`mge::SceneViews` draws one scene from several cameras. Each `SceneView` has a camera and either a part of the window or a
`RenderTexture`, which the UI and meshes can show:
```cpp
mge::SceneView left, right, map;
left.rect = mge::splitScreen(2, 0);
right.rect = mge::splitScreen(2, 1);
map.texture = &m_mapTexture;                    // mge::RenderTexture(device, 256, 256)
left.camera = *mge::viewCamera(registry, m_playerCameras[0], left.size(window));
// …
m_views->render(*m_renderer, scene, {map, left, right}, drawScene, castShadows);
m_ui->image(&m_mapTexture.texture(), {10.0f, 10.0f}, {128.0f, 128.0f});
```
For a mirror, `mge::mirrorCamera(eye, {center, halfWidth, halfHeight})` is the camera. `examples/split_screen` is a small game
for up to four players with a map, a mirror and a security camera; the
[graphics README](../src/mge/graphics/README.md#several-cameras--mgegraphicssceneviewsh-528) has the details.

### SDF Raymarching Pass (`SdfRenderer`)

`SdfRenderer` renders mathematical signed distance fields directly in screen space using a custom fragment shader that includes `mge/sdf_pass.glsl`. Because the pass performs depth testing and writes `gl_FragDepth`, SDF shapes accurately intersect rasterized meshes in the scene.

### 2D Immediate UI & Text (`Renderer2D`)

Draw UI overlays, HUDs, rects, and text in logical pixel coordinates:
```cpp
m_ui->begin(frame->width, frame->height, /*displayScale=*/1.0f);

// Solid and outlined rectangles
m_ui->rect({20.0f, 20.0f}, {200.0f, 30.0f}, glm::vec4(0.1f, 0.1f, 0.1f, 0.8f));
m_ui->rectOutline({20.0f, 20.0f}, {200.0f, 30.0f}, glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));

// Text using the embedded 8x8 bitmap font (no external font file needed)
m_ui->text({25.0f, 26.0f}, "Score: 1200", glm::vec4(1.0f, 1.0f, 0.2f, 1.0f), /*scale=*/2.0f);

m_ui->flush(*frame->cmd, frame->swapchain);
```

2D games can have lights, with shadows of shapes and tiles and normal maps for sprites (#529):
```cpp
m_lighting.clear();                                // mge::Lighting2D
m_lighting.add(mge::Light2D{}, torchPosition);     // Or gather(registry): entities with Light2D and Occluder2D
m_ui->setLighting(m_lighting, m_camera, &jobs());  // After begin(): for what is drawn through this Camera2D
// … the level and its sprites …
m_ui->setLit(false);                               // The HUD
```
`m_lighting.lightAt(player)` tells how much light there is, for example for guards that only see who isn't in the dark. More in
`src/mge/graphics/README.md`; `examples/platformer2d` has a night (L).

2D characters can move on skeletons instead of frame by frame (#534). Draw and animate them in DragonBones, export JSON, and:
```cpp
m_rig = std::make_shared<const mge::Rig2D>(*mge::loadRig2D("rigs/fox_ske.json")); // onInit; nullopt if it can't be read
m_fox = mge::RigPlayer2D(m_rig);
m_picture = mge::Texture2D::fromFile(m_gpu->device(), m_rig->texture);

m_fox.play(running ? "run" : "idle");              // onUpdate: blends when it changes
m_fox.update(dt);

mge::RigDraw where;                                // onRender
where.position = m_position;
where.scale = {lookingLeft ? -1.0f : 1.0f, 1.0f};
mge::drawRig2D(*m_ui, &m_picture, m_fox, where);
```
Clips in layers, heads that look at something, swapping pieces and events: `src/mge/core/README.md`. Example: `examples/paper_stage`.

---

## 9. Physics & Collisions

The `mge_physics` library provides continuous voxel collision resolution, character movement, and spatial broadphase queries.

### Swept AABB Collision against Voxels

`moveAabb` performs continuous collision testing along Y, then X, then Z, preventing tunneling through walls even at high velocities:
```cpp
mge::MoveOptions options;
options.stepHeight = 0.6f; // Automatically step over obstacles up to 0.6 units high
options.skin = 1e-4f;

mge::MoveResult res = mge::moveAabb(world, entityAabb, velocity * dt, options);
entityAabb = res.box;
if (res.grounded) {
    velocity.y = 0.0f; // Landed on ground
}
```

### Character Controller (`<mge/physics/CharacterController.h>`)

Simulate player movement with gravity, ground detection, and auto-stepping:
- **`CharacterMode::Walk`**: Planar acceleration along camera forward/right vectors, gravity, jump impulse when grounded, and air drag.
- **`CharacterMode::Fly`**: 3D omnidirectional velocity with collision checks.
- **`CharacterCamera`**: Smoothly aligns camera orientation and interpolates position using `time().alpha()` to eliminate render jitter.

### Spatial Hash Broadphase (`<mge/physics/SpatialHash.h>`)

3D uniform-grid spatial hash for fast $O(1)$ overlap queries:
```cpp
mge::SpatialHash grid(/*cellSize=*/2.0f);
grid.clear();

for (auto& entity : entities) {
    grid.insert(entity.id, entity.bounds);
}

// Find all unique overlapping pairs
std::vector<std::pair<uint32_t, uint32_t>> pairs;
grid.computePairs(pairs);

// Query all entities overlapping an AABB volume
std::vector<uint32_t> hitIds;
grid.query(blastAabb, hitIds);
```

### Rigid Body Dynamics (`<mge/physics/RigidBody.h>`)

Give an entity a `Transform` (the center of the body) and a `RigidBody`, and `addPhysicsSystem(world(), physics)` moves it in the Fixed phase, against voxels, triangle meshes and other bodies:
```cpp
mge::PhysicsWorld m_physics; // A member: it must outlive the systems

m_physics.setVoxels(mge::solidQuery(m_voxels)); // Optional: blocks as solid ground
mge::addPhysicsSystem(world(), m_physics);

const mge::Entity crate = world().registry().create();
world().registry().add<mge::Transform>(crate).position = {0.0f, 5.0f, 0.0f};
world().registry().add<mge::RigidBody>(crate, mge::RigidBody::box({0.5f, 0.5f, 0.5f}, /*mass=*/20.0f));
```
- `RigidBody::box`, `sphere`, `capsule` and `staticMesh` make bodies that **rotate**: stacks stand, balls roll, dominoes topple. Hit them with `applyImpulse(impulse, offset, rotation)`.
- Mass 0 makes a static body: a ramp, a wall or, if it has a velocity, a moving platform.
- `RigidBody{}` on its own **doesn't rotate** (`rotates = false`). It is much cheaper, for debris, thrown blocks and arcade games.

**Joints** hold two bodies together where they are, or one to the world with `kNullEntity`. Anchors are in world space:
```cpp
// A chain: each link hangs from the one before
mge::Entity previous = mge::kNullEntity;
for (int i = 0; i < 10; ++i) {
    const glm::vec3 top(0.4f * float(i), 6.0f, 0.0f);
    const mge::Entity link = world().registry().create();
    world().registry().add<mge::Transform>(link).position = top + glm::vec3(0.2f, 0.0f, 0.0f);
    world().registry().add<mge::RigidBody>(link, mge::RigidBody::sphere(0.1f));
    mge::BallJointDesc joint;
    joint.anchor = top;
    m_physics.addBallJoint(world().registry(), link, previous, joint);
    previous = link;
}
```
- `addHingeJoint` (doors, wheels) and `addSliderJoint` (lifts, pistons) have limits and a motor; `addConeJoint` makes shoulders and hips; `addDistanceJoint` is a rod, a rope or a spring; `addFixedJoint` welds.
- `breakForce` makes a joint that breaks; `brokenJoints()` tells which did in the last step.
- `examples/joints` builds a rope bridge, a wrecking ball and **ragdolls** of nine bodies held by cones.

**Vehicles** are a rigid body and a `Vehicle` with its wheels, driven in the same step:
```cpp
registry.add<mge::RigidBody>(car, mge::RigidBody::box({0.9f, 0.35f, 2.1f}, 1200.0f)); // Points to -z
registry.add<mge::Vehicle>(car, mge::Vehicle::car(1.6f, 2.6f, -0.1f, 0.35f)); // Track, wheelbase, height, radius

mge::Vehicle& vehicle = registry.get<mge::Vehicle>(car); // In onFixedUpdate
vehicle.throttle = platform().axis("throttle");
vehicle.steer = platform().axis("steer");
```
- `grip` of each wheel says what it drives on: 1.2 asphalt, 0.6 grass, 0.15 ice.
- `mge::ChaseCamera` follows it. `examples/racing` is a whole race.

**Ropes and cloths** are a `SoftBody` on an entity of its own, moved in the same step:
```cpp
mge::SoftBody flag = mge::SoftBody::cloth(top, right, down, 25, 17); // Corner, two sides, columns, rows
for (int row = 0; row < flag.rows; ++row) {
    flag.pin(flag.particle(0, row));                                 // Or pin(particle, registry, entity)
}
registry.add<mge::SoftBody>(registry.create(), flag);
physics.settings().wind = {9.0f, 0.0f, 2.0f};
```
- `SoftBody::rope(from, to, particles, length)` hangs between two pins.
- Per frame, `buildSoftBodyMesh(soft, alpha, meshData)` and `mge::DynamicMesh::update` make the mesh to draw.
- They collide with the world but don't push it. `examples/windy_yard` shows both.

The optional `mge_jolt` module has the same joints on Jolt Physics.

**In 2D** the parts are `Collider2D`, `RigidBody2D` and `PhysicsWorld2D`, with y down:
```cpp
mge::Registry& registry = world().registry();
const mge::Entity ball = registry.create();
registry.add<mge::Transform>(ball).position = {3.0f, 0.0f, 0.0f};
registry.add<mge::Collider2D>(ball, mge::Collider2D::circle(0.5f).rotating()); // Also box, capsule and polygon
registry.add<mge::RigidBody2D>(ball);

m_colliders.syncFromRegistry(registry); // In onFixedUpdate
m_physics2D.step(registry, m_colliders, &m_tiles, fixedDt);
```
- `rotating()` makes it roll and topple. Without it a body stays straight, as the crates of a platformer.
- Set `settings.unit` to 32 or so if the world is in pixels.
- Joints: `addRevoluteJoint`, `addDistanceJoint` and `addWeldJoint`. `examples/golden_drop` is a puzzle made of them.

---

## 10. Synthesized Audio

The `mge_synth` and `mge_audio` modules provide zero-allocation, thread-safe procedural audio.

### The Lock-Free Audio Mixer

Commands sent from the main game thread (`play`, `playNote`, `setBusVolume`) are dispatched through a lock-free Single-Producer Single-Consumer (`SpscQueue`) ring buffer. The audio callback thread renders voices directly into the hardware buffer without memory allocations or mutex locks.

### Procedural Sound Effects (sfxr-Style)

Sound effects are data parameters rendered once into in-memory PCM buffers:
```cpp
// Add synthesized preset sound effects
mge::SampleId coinSfx = m_audio->addSfx(mge::sfx::coin());
mge::SampleId jumpSfx = m_audio->addSfx(mge::sfx::jump());
mge::SampleId hurtSfx = m_audio->addSfx(mge::sfx::hurt());

// Play sound with gain and pan
m_audio->play(coinSfx, /*gain=*/0.8f, /*pan=*/0.0f);

// Create custom procedural sounds with sfx::mutate or randomize
mge::SfxParams laser = mge::sfx::randomize(/*seed=*/1337);
mge::SfxParams variant = mge::sfx::mutate(mge::sfx::jump(), /*mutationAmount=*/0.1f, /*seed=*/42);
```

### Procedural Music Sequencer

Compose electronic tracker-style songs directly in C++:
```cpp
mge::Song song(/*bpm=*/128.0f, /*stepsPerBeat=*/4);

// Define instruments
mge::Instrument lead;
lead.wave = mge::Waveform::Square;
lead.pulseWidth = 0.35f;
lead.envelope = {0.005f, 0.06f, 0.4f, 0.12f}; // ADSR

mge::Instrument bass;
bass.wave = mge::Waveform::Saw;
bass.envelope = {0.005f, 0.08f, 0.5f, 0.08f};

int iLead = song.addInstrument(lead);
int iBass = song.addInstrument(bass);

// Tracker pattern notation: note, '.' silence, '-' sustain, '|' bar separator
int patLead = song.pattern("C4 . E4 . | G4 - E4 . | A4 . G4 . | E4 - - . ");
int patBass = song.pattern("C3 . C3 . | E3 . E3 . | F3 . F3 . | G3 . G3 . ");

song.addTrack(iLead, {patLead, patLead});
song.addTrack(iBass, {patBass, patBass});

mge::SongId songId = m_audio->addSong(song);
m_audio->playSong(songId, /*gain=*/0.6f);
```

---

### Video

Link the module `video` (`mge_add_game(... MODULES platform gpu graphics audio video)`) to play MPEG-1 files, in the window or on
anything in the scene (#532). Their sound goes through the mixer, and the picture follows it:

```cpp
m_video.open("videos/intro.mpg", {&jobs(), &m_audio->mixer()}); // mge::VideoPlayer
m_video.update(dt);                                              // onUpdate
m_screen.update(m_gpu->device(), m_video);                       // mge::VideoTexture, onRender
m_ui->image(&m_screen.texture(), {0, 0}, size);
```

How to convert files: [`docs/ASSETS.md`](ASSETS.md#video-532). Example: `examples/drive_in`.

## 11. Profiling & Debugging

MGE provides built-in instrumentation to monitor CPU frame times and identify bottlenecks.

### Profiler Scopes

Instrument code blocks using `MGE_PROFILE_SCOPE`:
```cpp
void simulateWorld() {
    MGE_PROFILE_SCOPE(profiler(), "WorldSimulation");
    // Heavy calculations...
}
```

### What the GPU Spends Its Time On

`mge inspect --gpu`, or `MGE_GPU_TIMING=1` and the performance overlay, shows a line per pass: `gpu.shadows`, `gpu.light clusters`, `gpu.scene`,
`gpu.post.bloom`… Name your own passes with `mge::GpuScope`. The game runs slower meanwhile, so compare passes and not frame rates
([details, and how to use RenderDoc or Nsight](../src/mge/gpu/README.md#gpu-times-530)).

### Heavy Loops on Every Core

Once the profiler shows a heavy loop, share it out among the worker threads of `jobs()`:
```cpp
jobs().parallelFor(boids.size(), 128, [&](std::size_t first, std::size_t last) {
    for (std::size_t i = first; i < last; ++i) steering[i] = steer(boids, i);
});
```
Its blocks, of 128 items here, run on this thread and on the workers, and it returns when all are done. Each one should only write
what belongs to its items, and not what others read: then the result is the same with any number of threads, and replays and
networked games stay deterministic. `JobGroup` runs different things at once, `TaskGraph` things that wait for others, and
`jobs().submit()` what may take several frames ([details](../src/mge/core/README.md)).

### In-Game Performance Overlay (`DebugOverlay`)

Toggle the debug overlay (FPS, frame-time graph, and custom counters) using `F1`:
```cpp
m_overlay.setCounter("Entities", std::to_string(entityCount));
m_overlay.setCounter("Chunks Loaded", std::to_string(chunkCount));

// Render overlay during onRender()
m_overlay.draw(*m_ui);
```

### Seeing what your game renders

Any game with `GpuModule` can save frames without a window and without code of its own (#357):

```bash
mge capture --frames 60,120            # builds, runs offscreen, prints the files as JSON
MGE_CAPTURE=60,120:shots MGE_CAPTURE_EXIT=1 MGE_DETERMINISTIC=1 SDL_VIDEODRIVER=offscreen ./build/my_game
```

Each listed frame becomes `shots/frame_<n>.png` plus `frame_<n>.json` (size, frame, simulated time, driver, engine
version and the inspection sections such as render stats). On those frames `frame()->swapchain` is an offscreen
texture with the swapchain's size and format, shown in the window afterwards, so nothing changes for the game.

`MGE_DETERMINISTIC=1` makes every frame advance exactly 1/60 s. With it, the same build on the same machine renders
the same pixels every run, as long as the game itself is deterministic: seeded `Pcg32` instead of time-based seeds, no
results from worker threads that land on different frames (the sandbox's chunk streaming), and no on-screen real-time
numbers (the F1 overlay's milliseconds). Other GPUs or drivers may differ by a few LSB, so compare captures from
different machines with a tolerance (`diffImages`). `mge inspect` (#360) does the same for the ECS and profiler.

To turn captures into tests, list frames in a `snapshots.json` next to `CMakeLists.txt` and run `mge snapshot --update`
once to record `snapshots/<name>.png`; from then on `mge snapshot` fails (exit code 1) when a frame drifts past the
tolerance, and writes a diff image with the changed pixels in red (#358, `docs/CLI.md`).

### Crash Reports

```cpp
mge::installCrashReports({mge::userDataPath("Studio", "MyGame") / "crashes", "My Game 1.2"}); // In the constructor
mge::setCrashNote("level", "The Cave");
```
When the game dies, a text file in that folder has the reason, the stack, the last log messages and these notes (#539).
`mge crash <file>` shows the functions and lines. More in `src/mge/core/README.md`.

### Achievements, Leaderboards & Cloud Files
The module `services` has them behind one interface: on Steam if the engine was [built with its SDK](BUILDING.md#steam), and in a folder
of the machine otherwise, so the game is the same with and without a store (#538).
```cpp
m_services->addToStat("coins", 1); // An achievement with this statistic and a goal unlocks by itself
m_services->update(dt);            // Each frame; then m_services->events()
```
How to create it, scores and files: `src/mge/services/README.md`.

### Fonts

The built-in font needs no file. For your own, `mge font Title.ttf -o assets/fonts/title.json` makes one that is sharp at any size,
with outlines, soft shadows and glows (#533): `GpuFont::create(device, loadFontAtlas("fonts/title.json"))`, then
`ui2d.text(font, pos, "The Bridge", color, 96.0f / font.font.size(), effects)`, or `ui.setFont(&font.font, 22.0f)` for the whole UI.
More in `src/mge/procgen/README.md` and `src/mge/ui/README.md`; example: `examples/dialogue` with `DIALOGUE_FONT=fonts/inter.json`.

### Accessibility

Subtitles, `ui::Subtitles` with `say`, `caption` and `.srt` files; `ui.setTextScale(1.5f)`; `ui.style() = Style::highContrast()`; and
`gpu->setColorVision({mge::ColorDeficiency::Deutan})`, a filter for the colour-blind over the whole image (#535). See your game
as they do with `MGE_COLOR_VISION=deutan`. More in `src/mge/ui/README.md`; example: `examples/ui_demo`, Settings → Accessibility.

### Fingers

`input.touches()` has the fingers on the screen, `Gestures` turns them into taps, swipes, long presses and pinches, and the UI
toolkit has a stick and buttons for the thumbs, `ui.touchStick(…)` and `ui.touchButton(…)` (#536). Try it at the desk with
`MGE_MOUSE_TOUCH=1`: the mouse is a finger, and two with Ctrl. A game with actions for a gamepad only needs `ui::TouchGamepad`,
which draws one on the screen, and `mge android` makes an app of it ([MOBILE.md](MOBILE.md), #387). More in `src/mge/core/README.md`; example: `examples/ui_demo`.

To say which button it is, ask for the control of the action on the device that was used last (#548):
```cpp
const mge::InputGlyph glyph = mge::inputGlyph(platform->actions(), platform->input(), "Use");
ui.glyph(glyph);                       // The key E, (A), or the cross of a PlayStation gamepad
ui.label("Press " + glyph.text);       // "Press E"
```

### Replays

`MGE_RECORD=bug.replay ./my_game` records what the player does, up to the last second before a crash, and `mge replay bug.replay`
does it again (#537). Seeds have to go through the replay, `replay().value("seed", now)`, and a game that keeps its state outside
of entities says what to compare with `replay().setStateHash(…)`. More in `src/mge/core/README.md`.

---

## 12. Assets: Code vs Files

MGE follows [ADR 0004](adr/0004-procedural-first-assets-optional.md): **procedural-first, assets optional**.

### Comparison Table

| Subsystem | Code-Driven Path (In-Memory) | File-Driven Path (External Assets) |
| :--- | :--- | :--- |
| **Textures** | `Texture2D::fromPixels`, `mge::texgen::*` | `Texture2D::fromFile("textures/atlas.png")` |
| **Fonts** | `Font::builtin()` (embedded 8x8 font) | `loadFontAtlas("fonts/title.json")`, made by `mge font` and sharp at any size (#533); `loadTtfFontFile("fonts/font.ttf", px)` |
| **Meshes** | `mge::primitives::*`, `mge::sdf::*` | Procedural only (export with `writeObj`) |
| **Audio** | `mge::sfx::*` presets, `mge::Song` | `AudioModule::loadWav("sounds/click.wav")` |
| **Shaders** | Embedded SPIR-V bytecode (`mge_add_shaders`) | None (shaders always compile at build time) |

### Path Resolution with `mge::assetPath()`

Always resolve asset paths using `mge::assetPath(...)`:
```cpp
#include <mge/core/Assets.h>

// Automatically checks MGE_ASSET_DIR env, adjacent assets, and parent folders
std::filesystem::path path = mge::assetPath("textures/terrain.png");
```

---

## 13. Step-by-Step Tutorial: Building a Code-Only Game

In this section, we walk through building **Crystal Collector** (`examples/guide_game`), a complete 3D arcade game created entirely in C++ without loading a single external file.

### Step 1: CMake Target (`examples/guide_game/CMakeLists.txt`)

Define the game executable using `mge_add_game`:
```cmake
mge_add_game(guide_game
    SOURCES GuideGame.cpp
    MODULES platform gpu graphics audio
    SMOKE_FRAMES 60)
```

Add the subdirectory to `examples/CMakeLists.txt`:
```cmake
add_subdirectory(guide_game)
```

### Step 2: Game State & Setup

Create `examples/guide_game/GuideGame.cpp` with entities for collectible gems and hazards:
```cpp
#include <mge/mge.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

    struct Gem {
        glm::vec3 position{0.0f};
        float baseHeight = 0.8f;
        float bobPhase = 0.0f;
    };

    struct Hazard {
        glm::vec3 position{0.0f};
        float radius = 0.8f;
    };

    class GuideGame : public mge::Application {
    public:
        GuideGame() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }
    ...
```

### Step 3: Input & Mesh Initialization in `onInit()`

Configure controls, renderers, procedural 3D meshes, and lighting:
```cpp
    bool onInit() override {
        m_platform = getModule<mge::PlatformModule>();
        m_gpu = getModule<mge::GpuModule>();
        m_audio = getModule<mge::AudioModule>();
        if (!m_platform || !m_gpu || !m_audio) return false;

        // 1. Actions
        auto& actions = m_platform->actions();
        actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
        actions.bindAxis("MoveZ", mge::Key::S, mge::Key::W);
        actions.bind("Jump", mge::Key::Space);
        actions.bind("Restart", mge::Key::R);
        actions.bind("Quit", mge::Key::Escape);

        // 2. Renderers
        mge::GpuDevice& device = m_gpu->device();
        m_renderer = std::make_unique<mge::MeshRenderer>(device, m_gpu->swapchainFormat());
        m_ui = std::make_unique<mge::Renderer2D>(device, m_gpu->swapchainFormat());

        // 3. Procedural meshes (zero asset files)
        m_floorMesh = device.uploadMesh(
            mge::primitives::plane(36.0f, 36.0f, 6, 6, glm::vec4(0.22f, 0.28f, 0.35f, 1.0f)));
        m_wallMesh = device.uploadMesh(
            mge::primitives::box(glm::vec3(1.0f, 2.5f, 1.0f), glm::vec4(0.38f, 0.44f, 0.52f, 1.0f)));
        m_playerMesh = device.uploadMesh(
            mge::primitives::uvSphere(0.6f, 24, 16, glm::vec4(0.25f, 0.85f, 1.0f, 1.0f)));
        m_gemMesh = device.uploadMesh(
            mge::primitives::icosphere(0.42f, 1, glm::vec4(1.0f, 0.85f, 0.20f, 1.0f)));
        m_hazardMesh = device.uploadMesh(
            mge::primitives::cone(0.65f, 1.2f, 16, glm::vec4(0.95f, 0.25f, 0.25f, 1.0f)));

        // 4. Lighting
        m_lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));
        m_lighting.sunColor = glm::vec3(1.0f, 0.95f, 0.85f);
        m_lighting.skyAmbient = glm::vec3(0.40f, 0.45f, 0.55f);
        m_lighting.groundAmbient = glm::vec3(0.20f, 0.18f, 0.16f);
        m_lighting.fog = true;
        m_lighting.fogColor = glm::vec3(0.10f, 0.12f, 0.16f);
        m_lighting.fogStart = 20.0f;
        m_lighting.fogEnd = 50.0f;

        // 5. Synthesized Audio
        m_coinSfx = m_audio->addSfx(mge::sfx::coin());
        m_jumpSfx = m_audio->addSfx(mge::sfx::jump());
        m_hurtSfx = m_audio->addSfx(mge::sfx::hurt());

        reset();
        return true;
    }
```

### Step 4: Fixed Physics Simulation in `onFixedUpdate()`

Process physics at 60 Hz with acceleration, gravity, jumping, boundary containment, and collision detection:
```cpp
    void onFixedUpdate(float fixedDt) override {
        if (m_gameOver) return;

        const float moveX = m_platform->axis("MoveX");
        const float moveZ = m_platform->axis("MoveZ");

        // Acceleration and damping
        const glm::vec3 targetVel(moveX * 12.0f, 0.0f, moveZ * 12.0f);
        m_playerVel.x = glm::mix(m_playerVel.x, targetVel.x, std::clamp(10.0f * fixedDt, 0.0f, 1.0f));
        m_playerVel.z = glm::mix(m_playerVel.z, targetVel.z, std::clamp(10.0f * fixedDt, 0.0f, 1.0f));

        // Gravity and jumping
        m_playerVel.y -= 26.0f * fixedDt;
        if (m_playerPos.y <= 0.61f && m_platform->isActionDown("Jump")) {
            m_playerVel.y = 10.5f;
            m_audio->play(m_jumpSfx);
        }

        m_playerPos += m_playerVel * fixedDt;
        if (m_playerPos.y < 0.6f) {
            m_playerPos.y = 0.6f;
            m_playerVel.y = 0.0f;
        }

        // Arena boundary containment
        constexpr float kBound = 16.5f;
        m_playerPos.x = glm::clamp(m_playerPos.x, -kBound, kBound);
        m_playerPos.z = glm::clamp(m_playerPos.z, -kBound, kBound);

        // Gem collection
        for (auto& gem : m_gems) {
            if (glm::distance(m_playerPos, gem.position) < 1.1f) {
                m_score += 100 * m_combo;
                m_combo++;
                m_audio->play(m_coinSfx);
                gem.position.x = randomRange(-14.0f, 14.0f);
                gem.position.z = randomRange(-14.0f, 14.0f);
            }
        }
    }
```

### Step 5: 3D Scene & 2D HUD Rendering in `onRender()`

Render 3D geometry with camera and lighting, followed by the immediate 2D UI overlay:
```cpp
    void onRender() override {
        const mge::GpuFrame* frame = m_gpu->frame();
        if (!frame || !m_renderer) return;

        // 3D Scene
        const float aspect = float(frame->width) / float(frame->height > 0 ? frame->height : 1);
        const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(55.0f), aspect, 0.1f, 100.0f);
        const glm::vec3 cameraPos = m_playerPos + glm::vec3(0.0f, 10.0f, 13.0f);
        const glm::mat4 view = glm::lookAt(cameraPos, m_playerPos + glm::vec3(0, 0.5f, 0), glm::vec3(0, 1, 0));

        if (m_renderer->begin(*frame->cmd, frame->swapchain, frame->width, frame->height, {0.10f, 0.12f, 0.16f, 1.0f})) {
            m_renderer->setCamera(proj * view, cameraPos);
            m_renderer->setLighting(m_lighting);

            m_renderer->draw(m_floorMesh, glm::mat4(1.0f));

            for (const auto& gem : m_gems) {
                glm::mat4 model = glm::translate(glm::mat4(1.0f), gem.position);
                model = glm::rotate(model, gem.bobPhase * 1.5f, glm::vec3(0, 1, 0));
                m_renderer->draw(m_gemMesh, model);
            }

            m_renderer->draw(m_playerMesh, glm::translate(glm::mat4(1.0f), m_playerPos));
            m_renderer->end();
        }

        // 2D Immediate HUD
        m_ui->begin(frame->width, frame->height, 1.0f);
        m_ui->text({20.0f, 20.0f}, "SCORE: " + std::to_string(m_score), glm::vec4(1.0f), 2.0f);
        m_ui->flush(*frame->cmd, frame->swapchain);
    }
```

### Step 6: Shutdown Cleanup in `onShutdown()`

Release GPU buffers and renderers before the GPU device is terminated:
```cpp
    void onShutdown() override {
        m_floorMesh = {};
        m_wallMesh = {};
        m_playerMesh = {};
        m_gemMesh = {};
        m_hazardMesh = {};
        m_renderer.reset();
        m_ui.reset();
    }
```

### Step 7: Build and Run

Compile and launch the game:
```bash
cmake --preset dev
cmake --build --preset dev --target run-guide_game
```

The game compiles into a single binary, runs from any working directory, and requires no external asset files.

---

## 14. Networking

`mge_net` is headless and polled with explicit time, so the same code runs over UDP or over `NetSimulator`
(deterministic latency, jitter and loss) in tests. The complete example is `examples/net_arena`: a dedicated
server, bot clients and a first-person view, all on the classes below.

### Server and client

```cpp
#include <mge/net/Replication.h>
using namespace mge::net;

// Server: owns the world
auto transport = UdpTransport::open(27960);             // or simulator.createEndpoint(4000)
NetServer net(*transport);
ReplicationConfig config;
config.compactTransforms = true;                         // Quantized Transforms (#375)
config.interestRadius = 80.0f;                           // Only nearby entities per client (#374)
ReplicationServer server(registry, reflection, net, config);
server.setInputFunction(applyInput);                     // Same function on the client (prediction)

// Every fixed step
net.update(now);
for (const NetEvent& e : server.update(now, dt))
    if (e.type == NetEventType::Connected) {
        const mge::Entity player = registry.create();
        registry.add<mge::Transform>(player);
        server.replicate(player, e.client);              // e.client controls it
    }
```

```cpp
// Client: mirrors the world, predicts its own entity
NetClient net(*transport);
net.connect(*Address::parse("127.0.0.1:27960"), now);
ReplicationClient client(registry, reflection, net, config); // Same config as the server
client.setInputFunction(applyInput);

net.update(now);
client.update(now, dt, encodeInput(input));              // Applies the input at once and sends it
client.interpolate(now);                                 // Remote entities, before drawing
```

Inputs are opaque bytes: serialize your own input struct. `sendEvent(name, json)` sends reliable RPCs both
ways (`setEventFunction` receives them).

### Lag compensation

A client draws remote entities about `interpolationDelay` + latency in the past. Every input carries that
view time, so the server can check a shot against what the shooter saw:

```cpp
server.setInputFunction([&](mge::Registry& r, mge::Entity shooter, const std::vector<std::uint8_t>& bytes,
                            float dt) {
    const Input input = decodeInput(bytes);
    if (input.fire) {
        const ClientId owner = r.get<NetworkId>(shooter).owner;
        server.rewind(server.viewTime(owner), owner);    // Everyone else back to the shooter's view
        const bool hit = raycastPlayers(r, shooter, input);
        server.restore();
        if (hit) server.sendEvent(kNoClient, "hit", {});
    }
    move(r, shooter, input, dt);
});
```

The server keeps `ReplicationConfig::historySeconds` (1 s) of Transform history. In `net_arena` at 100 ms,
lag compensation confirms ~98 % of the hits the bots saw on screen; without it about a third.

### Running net_arena

```bash
./build/net_arena                                         # Server + 2 bots over a simulated 100 ms link
NET_ARENA=server ./build/net_arena                         # Dedicated UDP server (NET_ARENA_PORT, 27960)
NET_ARENA=bot NET_ARENA_HOST=127.0.0.1:27960 ./build/net_arena   # A bot joins it
NET_ARENA_HOST=127.0.0.1:27960 ./build/net_arena_view            # Play in a window (alone: in-process server + bot)
```

---

## 15. Gameplay: Stats, Abilities, Items, Quests and Strategy

The headless `mge_gameplay` module (`MODULES … gameplay` in `mge_add_game`) has parts that most games write again and again.

**`Attributes`** is a component with health, strength, speed… and what changes them for a while or until it is taken off:
```cpp
mge::Attributes& stats = registry.add<mge::Attributes>(hero);
stats.define({"maxHealth", 100.0f});
stats.define({"health", 100.0f, 0.0f, mge::Attribute::kNoLimit, "maxHealth"}); // From 0 to maxHealth
stats.define({"strength", 10.0f});

stats.addModifier({"strength", mge::ModifierOp::Add, 5.0f, 0.0f, "sword"});       // Until it is taken off
stats.addModifier({"strength", mge::ModifierOp::Percent, 0.2f, 10.0f, "potion"}); // +20 % for 10 seconds
stats.removeModifiers("sword");
stats.change("health", -30.0f); // Damage
```
- A value is (base + every `Add`) × (1 + every `Percent`) × each `Multiply`. An `Override` replaces it, and the limits come last.
- `addAttributeSystem(world(), &events())` in `onInit` makes time go by for the modifiers, and tells what changed:
```cpp
events().subscribe<mge::AttributeChanged>([&](const mge::AttributeChanged& change) {
    if (change.attribute == "health" && change.after <= 0.0f) die(change.entity);
});
```
- `registerGameplayComponents(reflection)` puts them in scenes and saves.

**Abilities and effects** are data. This is `spells.abilities.json`:
```json
{
  "format": "mge-abilities", "version": 1,
  "effects": {
    "burning": {"duration": 3, "period": 0.5, "changes": [{"attribute": "health", "by": -1.5}],
                "tags": ["status.burning"], "stacking": "stack", "maxStacks": 3, "removes": ["status.frozen"]},
    "frozen": {"duration": 2, "modifiers": [{"attribute": "speed", "op": "percent", "value": -0.5}],
               "tags": ["status.frozen"]}
  },
  "abilities": {
    "fireball": {"costs": {"mana": 20}, "cooldown": 3, "charges": 2, "castTime": 0.5,
                 "blockedBy": ["status.stunned"], "effects": ["burning"]}
  }
}
```
```cpp
mge::registerAbilityLoader(assets());
m_magic.use(assets().load<mge::AbilityLibrary>("spells.abilities.json")); // mge::AbilitySystem m_magic{&events()};
mge::addAbilitySystem(world(), m_magic);                                  // Before addAttributeSystem

registry.add<mge::Abilities>(hero).grant("fireball");
m_magic.cast(registry, hero, "fireball", enemy);     // Ok, Cooldown, Cost, Tags…: why it can't be
m_magic.apply(registry, enemy, "burning", hero);     // Without an ability: a trap, a projectile
```
- Costs come from the attributes, and effects change them: modifiers for as long as they last, `changes` for damage and healing.
- Tags say who can do what: `"blockedBy": ["status.stunned"]`. `hasTag("status")` is also true with `status.burning`.
- With `assets().setHotReload(true)`, saving the file changes the running game, also the effects that are on.
  `mge validate spells.abilities.json` finds mistakes.
- `examples/spell_arena` is a small game made of them, with cooldowns and charges in its HUD.

**Items** are data, too. This is `game.items.json`:
```json
{
  "format": "mge-items", "version": 1,
  "items": {
    "potion": {"title": "Healing potion", "tags": ["potion"], "maxStack": 10, "weight": 0.5,
               "use": {"effects": ["mending"]}},
    "sword": {"title": "Iron sword", "tags": ["weapon.sword"], "weight": 3,
              "equip": {"modifiers": [{"attribute": "strength", "value": 5}]},
              "data": {"icon": "sword", "price": 120}}
  }
}
```
```cpp
mge::registerItemLoader(assets());
m_items.use(assets().load<mge::ItemLibrary>("game.items.json")); // mge::ItemSystem m_items{&events()};
mge::addItemSystem(world(), m_items);                            // Before addAttributeSystem

mge::Inventory& bag = registry.add<mge::Inventory>(hero);
bag.addSlots(20);
bag.addEquipment("hand", "weapon");              // For what has that tag, or a kind of it
m_items.give(registry, hero, "potion", 3);       // Returns how many there was room for
m_items.equip(registry, hero, slot);             // Its modifiers are on while it is there
m_items.useItem(registry, m_magic, hero, slot);  // The effects are those of the abilities file
m_items.move(registry, chest, 0, hero, 5);       // Puts, joins stacks or swaps
```
- `mge::ui::InventoryUi` draws the slots with drag & drop between bags, equipment and chests. The bag of `examples/spell_arena`
  is made with it (Tab).
- `ItemEvent`s tell what was added, removed, equipped or used: for sounds, messages, quests.

**Quests** say what there is to do, and what comes after it. This is `game.quests.json`:
```json
{
  "format": "mge-quests", "version": 1,
  "quests": {
    "wolves": {
      "title": "Wolves at the gate",
      "objectives": [
        {"name": "hunt", "title": "Kill the wolves",
         "count": {"event": "killed", "of": "wolf", "times": 3},
         "failWhen": [{"variable": "shepherd_dead"}]},
        {"name": "reward", "title": "Talk to the shepherd", "after": ["hunt"]},
        {"name": "revenge", "title": "Find who let them in", "afterFailed": ["hunt"]}
      ],
      "data": {"gold": 50}
    }
  }
}
```
```cpp
mge::registerQuestLoader(assets());
m_quests.use(assets().load<mge::QuestLibrary>("game.quests.json")); // mge::QuestLog m_quests{&events()};
mge::addQuestSystem(world(), m_quests);

m_quests.start("wolves");
m_quests.report("killed", "wolf");        // What happens: after three, "reward" begins
m_quests.set("shepherd_dead", true);      // How things are: "hunt" fails, and "revenge" begins
m_quests.complete("wolves", "revenge");   // What only the game knows
```
- `QuestEvent`s tell what started, counted, was done or failed. `m_quests.quests()` is the list for the screen.
- A dialogue does all of that with commands such as `<<quest start wolves>>`, and asks with `<<if $quest_wolves == "done">>`:
  `mge::runQuestCommand(m_quests, runner)`. The conversation of `examples/dialogue` has a quest.
- `m_quests.save()` is JSON for the save file of the game.

**Finding the way** is part of the core (`<mge/core/nav/…>`). Take what fits the map:

| | |
| :--- | :--- |
| `findGridPath(size, start, goal, costs)` | A path now and then on a grid. Nothing to prepare |
| `GridHierarchy` | Many paths on a large grid, with roads and swamps |
| `FlowField` | Many units to the same place |
| `NavMesh` | Levels made of triangles, with ramps and jumps |
| `NavVolume` | What flies or swims |

```cpp
mge::GridHierarchy map({1024, 1024}, costs, {}, &jobs());
auto cells = map.findPath(start, goal);         // Within 5 % of the shortest one, much sooner
if (!map.connected(start, island)) { /* Take the boat */ }
map.setCost(bridge, 0.0f);                      // Blown up
map.update();

const auto isSolid = [&](const glm::ivec3& cell) { return solid(cell + corner); };  // mge::solidQuery(world)
mge::NavVolumeSettings settings;
settings.origin = glm::vec3(corner);
settings.agentRadius = 0.4f;
mge::NavVolume air({128, 64, 128}, isSolid, settings, &jobs());
mge::NavPath path = air.findPath(dragon, player);
std::size_t next = 1;
if (path.found()) mge::advanceAlongPath(path, next, dragon, speed * dt);  // Each step
```
Where all free cells cost the same, `findGridPath` with `uniformCost` is as fast as the hierarchy, and needs no map.

**Strategy games** are seen from above and played with groups of units:
```cpp
registry.add<mge::NavAgent>(soldier, {});
registry.add<mge::Selectable>(soldier, {0.5f, 0});   // Radius, team
registry.add<mge::FogViewer>(soldier, {8.0f, 0});    // Radius in cells, team

m_orders.setMap(size, costs, mapping);               // mge::GroupOrders: the grid of findGridPath
mge::addGroupOrderSystem(world(), m_orders);
mge::addFogSystem(world(), m_fog, mapping);          // mge::FogOfWar m_fog{size};

const mge::ScreenView view(mge::cameraMatrices(world(), camera, viewport()), viewport());
m_selection.box(registry, view, corner, mouse);      // mge::Selection
if (auto place = view.ground(mouse)) m_orders.move(registry, m_selection.entities(registry), *place);
if (m_fog.visible(glm::ivec2(mapping.toGrid(enemyPosition)), 0)) { /* Draw it */ }
```
`examples/outpost` is a whole small game with it.

More in [src/mge/gameplay/README.md](../src/mge/gameplay/README.md).

## Cutscenes

A cutscene is a JSON file with tracks for the camera, what the actors play and where they are, their faces, lines, sounds
and events. `mge validate` checks it, and with hot reload it changes while it plays:
```json
{"format": "mge-cutscene",
 "shots": {"wide": {"position": [-6, 1.5, 1], "target": [0, 1.2, -1], "fov": 38, "letterbox": 2.2},
           "ana": {"position": [-1.3, 1.6, -0.6], "target": [0.1, 1.5, -1.5], "fov": 27}},
 "sections": {
   "main": {"next": "leave", "tracks": [
     {"type": "camera", "keys": [{"time": 0, "shot": "wide"}, {"time": 4, "shot": "ana", "blend": 1.5}]},
     {"type": "animation", "actor": "Ana", "clips": [{"time": 0, "clip": "sit", "loop": true}, {"time": 3, "clip": "stand_up"}]},
     {"type": "morph", "actor": "Ana", "target": "smile", "keys": [{"time": 3, "value": 0}, {"time": 4, "value": 1}]},
     {"type": "dialogue", "cues": [{"time": 5, "node": "Goodbye"}]}]},
   "leave": {"tracks": [{"type": "transform", "actor": "Ana", "keys": [{"time": 3, "position": [0, 0, 2]}]}]},
   "stay": {"tracks": [{"type": "event", "cues": [{"time": 1, "name": "train_leaves"}]}]}}}
```
```cpp
m_intro = mge::narrative::CutscenePlayer(assets().load<mge::narrative::Cutscene>("cutscenes/goodbye.cutscene.json"));
m_intro.bind("Ana", ana);          // The root of the character: its models are below it
m_intro.setCamera(camera);         // Left as the game had it afterwards; "blendOut" goes back slowly
m_intro.setDialogue(&m_runner);
m_intro.play();

// Each frame, before updateSkinnedModels
m_intro.update(world().registry(), dt);
for (const auto& event : m_intro.takeEvents()) { /* Sound, Line, Event… */ }
```
At a dialogue it waits until the conversation ends; loops go on. In the script, `<<section stay>>` below an option says what
comes then (give the commands of the runner to `handleCommand`). `skip()` goes to the next choice or to the end, and
`seek()` to any moment: everything ends as if it had been played, and events that matter come with `skipped`.

Clips and faces go over what the character's `Animator` plays, through the `AnimationOverlay` component (core), which a game
can also use by itself:
```cpp
registry.add<mge::AnimationOverlay>(ana).play({"wave", m_time, false, 1.0f, "chest"});  // The chest and what is below
```
Mouths move with the `LipSync` component, on the same entity. The actors of a cutscene say its lines by themselves, going by
the letters; a track `{"type": "visemes", "actor": "Ana", "cues": [{"time": 1, "file": "../vo/ana_1.visemes.json"}]}` plays what
`mge lipsync` made from the recording. Lines that the game says are up to it:
```cpp
mge::LipSync& lips = registry.add<mge::LipSync>(ana);
lips.shapes = mge::VisemeSet::forTargets(model.meshes[0].targetNames);  // Oculus or ARKit; or VisemeSet::jawJoint("jaw")
lips.speak(assets().load<mge::VisemeTrack>("vo/ana_1.visemes.json"));   // Or visemesFromText("You came.")

// Each frame, after the cutscene and before updateSkinnedModels
mge::updateLipSync(registry, dt);
```
What a character feels is up to the `Face` component (#543). It also blinks, and its eyes are never quite still:
```cpp
mge::Face& face = registry.add<mge::Face>(ana);
face.rig = mge::FaceRig::arkit();       // Or FaceRig::load("people/ana.face.json"), for faces of your own
face.feel("angry", 0.8f);               // From whatever it felt, in 0.35 s; relax() to stop

// Each frame, next to updateLipSync
mge::updateFaces(registry, dt);
```
```json
{"format": "mge-face",
 "emotions": {"angry": {"targets": {"browDown": 1, "frown": 0.5}, "turns": {"head": [4, 0, 0]}}},
 "visemes": {"jawOpen": {"aa": 0.8, "O": 0.5}}, "blink": ["blink"], "eyes": ["eye_l", "eye_r"]}
```
On each morph target, what comes later wins: the animation, the emotion, the mouth that speaks, the blink. So an angry mouth
says every word, and eyes that squint still close. Cutscenes have a track for it, `{"type": "emotion", "actor": "Ana", "keys":
[{"time": 1, "emotion": "sad", "intensity": 0.7}]}`, and dialogues, tags: `Ana: You are late. #emotion:angry:0.6`, or
`<<emotion Ben sad>>` for who isn't speaking. `narrative::DialogueStage` does what they say, and moves the mouths:
```cpp
m_stage.bind("Ana", ana);
// Each frame, before updateFaces and updateLipSync; give it the commands of the runner, too (handleCommand)
m_stage.update(registry, runner);
```
Short movements over whatever a character is doing are gestures, the component `BodyGestures` (#544). Nods, head shakes and
shrugs come for any skeleton; others are clips of the model, or turns of joints written by hand:
```cpp
mge::BodyGestures& body = registry.add<mge::BodyGestures>(ana);
body.library = mge::GestureLibrary::basic("head", "shoulder_l", "shoulder_r");  // nod, shake, tilt, shrug
body.library.gestures["wave"] = mge::BodyGesture::fromClip("Wave", "chest");    // Added to what it does, from the chest on
body.library.useClips(model.skins[0].clips);                                    // How long the clips take
body.play("nod", 0.6f);

// Each frame, before updateSkinnedModels
mge::updateBodyGestures(registry, dt);
```
```json
{"format": "mge-gestures", "gestures": {
   "wave": {"clip": "Wave", "joint": "chest", "blend": "additive"},
   "bow": {"turns": {"chest": [[0, [0, 0, 0]], [0.5, [35, 0, 0]], [1.2, [0, 0, 0]]]}}}}
```
In a cutscene they are a track, `{"type": "gesture", "actor": "Ana", "cues": [{"time": 1, "name": "nod"}]}`; in a dialogue, a tag,
`Ana: Of course. #gesture:nod`, or `<<gesture Ben shrug>>`. The layers of an `Animator` can be added in the same way, for a
character that breathes or limps whatever it does: `layer.blend = mge::LayerBlend::Additive`.

Where they look says as much as what they say. The component `Attention` (#545) has targets, and looks at the most important one
that it can see without turning around: the eyes first, then the head, and the back a little.
```cpp
mge::Attention& eyes = registry.add<mge::Attention>(ana, mge::Attention::forSkeleton(skeleton));  // Finds the head and the eyes
eyes.look("door", door, mge::attention::kHotspot);                // An entity, also one that moves
eyes.look("noise", glm::vec3(4, 1, 0), mge::attention::kHotspot);  // Or a point
eyes.look("player", player, mge::attention::kIdle);               // When there is nothing better
eyes.forget("door");

// Each frame, before updateFaces and updateSkinnedModels
mge::updateAttention(registry, dt);
```
`mge::skeletonBelow(registry, ana)` is the skeleton of a glTF model. With a `narrative::DialogueStage`, characters look at whoever
speaks without a word from you; `Ben: Did you hear that? #look:door` and `<<look Ana door>>` send them elsewhere, with the names of
`stage.bind`. In a cutscene it is a track:
```json
{"type": "look", "actor": "Ana", "keys": [
  {"time": 0, "target": "Ben"},
  {"time": 2, "target": "Train", "position": [0, 1.5, 0], "in": 0.8},
  {"time": 4, "target": "camera", "weight": 0.5},
  {"time": 5, "target": "none"}]}
```

They also have to get there. The component `Staging` (#546) walks a character to a mark and sits it down on the bench, not beside
it, with the clips that you have:
```cpp
auto stage = std::make_shared<mge::StageSet>();
stage->marks["door"] = {{4, 0, 1}, mge::facing(90)};
stage->marks["bench"] = {{0, 0, -2}, mge::facing(0), "sit"};      // What one does there
stage->floor = navMesh;                                           // Without one they go straight ahead

auto moves = std::make_shared<mge::StageMoves>();                 // What she knows
moves->gaits["walk"].clip = "Walk";
moves->poses["sit"] = {"SitDown", "Sitting", "StandUp"};
moves->useClips(clips, skeleton);                                 // How far each one goes: her feet won't slide
registry.add<mge::Staging>(ana).moves = moves;

mge::stageWalk(registry, ana, *stage, "bench");                   // Goes there, turns and sits down

// Each frame, before updateAttention, updateFaces and updateSkinnedModels
mge::updateStaging(registry, dt);
```
Marks can come from Blender: a node `MARK_bench__posesit` in a glTF file, with `narrative::addConventionMarks`. In a dialogue,
`<<walk Ana bench>>`, `<<turn Ben Ana>>` and `<<wait>>`, with the marks in `DialogueStage::place`. In a cutscene, with
`CutscenePlayer::setStage`, it is a track; going to any moment of it leaves them where they would be:
```json
{"type": "stage", "actor": "Ana", "keys": [
  {"time": 0, "do": "place", "to": "bench"},
  {"time": 3, "do": "walk", "to": "Ben", "distance": 1.2},
  {"time": 8, "do": "turn", "to": "door"}]}
```
They look along +Z, don't avoid each other, and move their `Transform`: disable a `CharacterController` meanwhile.

Hair, tails and skirts need no clips: `SpringBones` (#550) moves their joints as if they were on springs, late and swinging, with
gravity and wind, around the body:
```cpp
mge::SpringBones& springs = registry.add<mge::SpringBones>(ana);
springs.addChains(skeleton, "hair");                              // The joints with that in their names, and those below them
springs.chains[0].stiffness = 1.5f;                               // Swings per second: softer
springs.colliders.push_back(mge::SpringCollider::between(skeleton, "chest", "neck", 0.12f));
```
`updateSkinnedModels` does the rest, at the very end, so they follow walks, gestures and heads that turn. Model them as they hang:
that is where they rest. After a cut, `springs.reset()`. To put something in a hand, `mge::jointPlace(registry, ana, "hand_r")`
says where it is.

The camera tells the story too (#547). A shot of a cutscene, or of a `ShotDirector`, can stay where you put it, or be framed from
where people are, so that it still works when you move them. It can move, be in somebody's hands, and have a focus:
```json
"shots": {
  "platform": {"position": [-6, 1.5, 1], "target": "Ana", "fov": 38, "letterbox": 2.2,
               "move": {"dolly": 1.5, "crane": 0.3, "seconds": 5}, "handheld": 0.4},
  "ana": {"frame": {"size": "close", "of": "Ana", "with": "Ben"}, "focus": "Ana"},
  "both": {"frame": {"size": "two", "of": "Ana", "with": "Ben"}, "move": {"orbit": 12, "seconds": 6}}}
```
The sizes are `wide`, `two`, `medium`, `over` (the shoulder of `with`) and `close`. All the shots of the same two are on the same
side of the line between them, so they always look at each other across a cut; `"left": true` is the other side. A move has
`dolly` (closer), `truck` (to the right), `crane` (up), `orbit` (degrees around), `path` (points, at an even speed), `target` and
`fov`. In a cutscene, tracks change the focus and shake the camera, whatever the shot is, and the shot `"speaker"` leaves the
camera of a dialogue to the engine:
```json
{"type": "camera", "keys": [{"time": 0, "shot": "platform"}, {"time": 5, "shot": "speaker"}]},
{"type": "focus", "keys": [{"time": 0, "on": "Ana", "blur": 9}, {"time": 3, "on": "Ben", "in": 0.8}, {"time": 5, "on": "shot"}]},
{"type": "shake", "cues": [{"time": 4, "strength": 0.5, "seconds": 2}]}
```
That is a `narrative::DialogueCamera`, which any game with a `DialogueStage` can use: over the shoulder to whoever speaks, closer
if they go on, not at every quick answer, and to the player while there is something to choose. A line can ask for its own shot:
`Ana: No. #shot:close`.
```cpp
const mge::narrative::ShotSubjects who = stage.subjects(registry);
if (camera.update(runner, who, view.position, dt)) cutSound();
if (camera.shot()) view = camera.view(who);                       // Position, rotation, fovY, lens

mge::narrative::applyShot(view, settings);                         // ShotLook.h: grade and depth of field of a PostProcess
mge::narrative::drawLetterbox(ui2d, view, screen);
```
Shots don't look for walls, and their distances are for people of a normal size: `"scale"` changes them. Games of any kind have the
pieces in the core: `Spline`, `cameraNoise(CameraNoise::handheld(), seconds)` and `cameraShake(strength, seconds)`.

Now and then the player has to do something in time (#548). The quick time events of a cutscene are in its file, with a track that
says when, and which section comes with each result:
```json
"qtes": {
  "jump":  {"press": "Jump", "seconds": 1.2},
  "push":  {"mash": "Use", "count": 12, "drain": 2, "seconds": 4, "text": "Push the door"},
  "grip":  {"hold": "Use", "for": 1.5, "seconds": 3},
  "fight": {"steps": [{"push": "left"}, {"push": "right"}, {"press": "Use"}], "strict": true, "retries": 1}},
…
{"type": "qte", "cues": [{"time": 4, "qte": "jump", "speed": 0.25, "success": "safe", "fail": "hit"}]}
```
`press`, `hold` and `mash` take an action of your `ActionMap`; `push` is a direction: arrows, WASD, D-pad or stick. `speed` is that
of the cutscene meanwhile (0: it waits), and without `success` and `fail` it just goes on. In a dialogue, `<<qte jump>>` leaves
the result in `$qte`. The game has one `QuickTime`, updates it before the cutscene, and draws it:
```cpp
#include <mge/narrative/QteUi.h>
mge::narrative::QuickTime::bindDirections(platform->actions());
player.setQuickTime(&quick);

quick.update(dt, platform->actions(), platform->input());
if (mge::narrative::runQteCommand(quick, runner)) return;          // In the loop of the commands of a dialogue
player.update(registry, dt);

qteUi.draw(ui, quick, platform->actions(), platform->input(), screen);
```
Not everybody can press a button in a second, or twelve times in four. Put `quick.settings` in the options of the game: `time` (2:
twice, 0: no limit), `mash` (0.5: half the presses), `holdInsteadOfMash`, `pressInsteadOfHold` and `automatic`, with which they do
themselves. `examples/ui_demo` has them all on a screen (`UI_DEMO_SCREEN=qte`).

Choices that matter later go in the manifest of the chapter (`*.chapter.json`), with what the summary at its end says (#549):
```json
"choices": [{"id": "tell_ana", "text": "What did you tell Ana?", "options": [
  {"id": "truth", "text": "The truth", "if": {"ana_knows": true}}, {"id": "lie", "text": "A lie"}]}]
```
and the script says which one was made, and who won't forget it:
```
-> Tell her the truth.
    <<choice tell_ana truth>>
    <<remember Ana>>
    Ana: Thank you.
```
`<<remember Ana>>` shows "Ana will remember that."; `<<remember Ana "She won't forget that.">>`, something else. Later scripts ask with
`<<if $choice_tell_ana == "truth">>`. The game keeps them in the state that `StorySave` writes, and draws them:
```cpp
#include <mge/narrative/ChoiceUi.h>
state.choices.beginChapter(chapter.chapterId);
mge::narrative::shareChoices(state.choices, runner);                   // Those of the chapters before

if (!mge::narrative::runChoiceCommand(state.choices, runner)) …;       // In the loop of the commands of a dialogue
choiceUi.update(dt, state.choices);
choiceUi.draw(ui);
if (choiceUi.drawSummary(ui, "Chapter one", mge::narrative::summarizeChapter(chapter, state.choices, &stats))) nextChapter();
```
`stats` is a `ChoiceStats`, how many players chose what: from your server, from a file, or none (the summary has no percentages
then). `"if"` is for games that are already out: it finds the choice in the flags of saves from before it was recorded. In other
languages, texts may be keys of a `Localization` (`choiceUi.localization`), and `choice.remembers` is "{name} will remember that.".
`mge validate` compares the choices of the scripts with those of the chapters.

### A scene from start to end: the last train

`examples/last_train` puts all of this together: two characters, three choices and three ways to end, without a single model,
texture or sound file. This is how it is made, in the order in which you would do it.

**1. The people and the place.** `People.cpp` builds a `GltfModel` in code: skin, 24 joints, clips (`idle`, `walk`, `sit`,
`stand_up`, `wave`…) and morph targets for the face. A glTF file from Blender gives the same. `Station.cpp` is boxes and rods.

**2. What each one knows.** `Story`'s constructor gives each actor its components, on the entity above its model:
```cpp
registry.add<mge::Face>(ana).rig = face();                              // Emotions, visemes, blinks: which targets they use
registry.add<mge::BodyGestures>(ana).library = mge::GestureLibrary::basic("head", "shoulder_l", "shoulder_r");
registry.add<mge::Attention>(ana);                                      // Eyes, head and back
registry.add<mge::LipSync>(ana).shapes = registry.get<mge::Face>(ana).rig.visemes;
registry.add<mge::Staging>(ana).moves = moves();                        // Her walk, and how she sits down
registry.add<mge::SpringBones>(ana).chains.push_back({"hair1"});        // Her ponytail
```
and binds them to the names that the files use: `player.bind("Ana", ana)`, `dialogueStage.bind("Ana", ana)`. The marks of the
stage (`bench`, `train_door`…) go to both.

**3. The timeline.** `last_train.cutscene.json` has a section for each part of the story, and says which one comes next:
```
arrival ─ talk ┬ leave ┬ saved ───── depart
               │       └ forgotten ─ depart
               └ stay
```
`arrival` is only tracks: Ana sits, looks at the rails, sees Ben, stands up. `talk` is a cue of the dialogue, with the shot
`"speaker"`, and the cameras cut by themselves.

**4. The conversation.** `last_train.yarn` has what they say, and tags for how: `#emotion:sad:0.7 #gesture:tilt`. Whoever speaks
moves the mouth and is looked at, without a word about it. The first choice doesn't wait for ever:
```
-> I did. I didn't know what to say.
    <<choice letter truth>>
    <<remember Ana>>
    Ana: That would have been enough. #emotion:sad:0.4 #gesture:nod:0.6
-> Say nothing. #timeout:7
    <<choice letter silence>>
```
`#timeout:7` gives it seven seconds, and is what happens after them (`DialogueBox::choiceTimeScale` is for the options of the
game: 0, without a limit). Later, `<<if $choice_letter == "truth">>` changes what Ana says; and the last choice, with
`<<section stay>>`, where the cutscene goes.

**5. Something to do.** She forgets her suitcase. A track of `leave` starts the quick time event, in slow motion, and each result
has its section:
```json
{"type": "qte", "cues": [{"time": 9.9, "qte": "suitcase", "speed": 0.2, "success": "saved", "fail": "forgotten"}]}
```
A `value` track says who carries it, and `mge::jointPlace(registry, ben, "hand_r")`, where that hand is.

**6. The end.** `last_train.chapter.json` has the questions of the summary, and `ChoiceUi::drawSummary` shows them.

**7. The loop.** Input, story, bodies, in this order (`Story::update` and `LastTrainApp::onUpdate`):
```cpp
quick.update(dt, platform->actions(), platform->input());
handleCommands();                              // <<choice>>, <<remember>>, <<section>>, <<walk>>…
player.update(registry, dt);                   // The cutscene
dialogueStage.update(registry, runner);        // Tags of the line that is said
mge::updateStaging(registry, dt);
mge::updateAttention(registry, dt);
mge::updateFaces(registry, dt);
mge::updateBodyGestures(registry, dt);
mge::updateLipSync(registry, dt);
mge::TransformSystem::update(registry);
mge::updateSkinnedModels(registry, dt, &jobs());   // Animation, all of the above on top, springs, skinning
```

**8. Without playing it all again.** `LAST_TRAIN_DATA=examples/last_train` reads the files and starts again when one changes.
`LAST_TRAIN_START` goes to a moment, and `LAST_TRAIN_DEMO=1` (or 2) answers by itself:
```bash
LAST_TRAIN_START=saved:5 mge capture --binary build/last_train --frames 5 --out shots/
LAST_TRAIN_DEMO=1 LAST_TRAIN_START=choice:2 mge capture --binary build/last_train --frames 20 --out shots/
mge validate examples/last_train/last_train.cutscene.json
```
The story doesn't need a window: `tests/examples/test_last_train.cpp` plays each way to the end, skips it, and compares. The images
are in `snapshots.json`.
