# miniGameEngine

[![CI](https://github.com/Mozcko/miniGameEngine/actions/workflows/ci.yml/badge.svg)](https://github.com/Mozcko/miniGameEngine/actions/workflows/ci.yml)

A small, educational C++17 game engine built on **SDL3** and the **SDL3 GPU API** (Vulkan), with a
Minecraft‑style voxel sandbox as its demo game.

The engine owns `main()` and the game loop. A game plugs in by subclassing
`mge::Application` and defining `mge::createApplication()` (the "Hazel‑style" entry‑point
pattern). The current client is `SandboxApp` (`game/SandboxApp.cpp`): it streams in procedurally
generated 16³ block chunks (noise terrain, biomes, caves) around a free‑flying, collision‑aware
camera, and animates water/lava tiles.

> Source code comments are written in **Spanish**. The documentation is in English.

**Where it's heading:** the engine becomes a headless C++ core with optional modules, built on
SDL3 and the SDL3 GPU API (Vulkan/Metal/D3D12). Games can be made purely from code (procedural
geometry, shaders, audio, even as a single executable with no files), **or** use regular assets.
Both paths are supported and can be mixed.
See **[docs/ROADMAP.md](docs/ROADMAP.md)** and the
[milestones](https://github.com/Mozcko/miniGameEngine/milestones).

---

## Quick start

```bash
# Fedora (adjust package names for your distro – see docs/BUILDING.md)
sudo dnf install cmake gcc-c++ SDL3-devel glm-devel stb_image-devel stb_image_write-devel glslang vulkan-loader mesa-vulkan-drivers
# (without SDL3-devel, CMake builds SDL3 from source – see docs/BUILDING.md)

scripts/run.sh                   # configure (first time) + build + run, from any directory
# or step by step:
cmake --preset dev && cmake --build --preset dev
./build/sandbox                  # works from any directory (assets are found automatically)
cmake --build --preset dev --target run   # build + run in one CMake command
```

### Using the `mge` CLI

The engine provides a cargo-like developer CLI tool (`tools/mge`):

```bash
# Check installed tools and system requirements
./build/mge doctor

# Create and run a new game from template
./build/mge new my_game --template 3d
cd my_game
mge run
```

See **[docs/CLI.md](docs/CLI.md)** for complete documentation on all subcommands (`new`, `build`, `run`, `test`, `check`, `clean`, `doctor`).

### Controls (SandboxApp)

| Input                | Action                                              |
|----------------------|-----------------------------------------------------|
| Mouse                | Look around (cursor is locked / relative mode)      |
| `W` `A` `S` `D`      | Move forward / left / back / right (free‑fly)       |
| `Space` / `L‑Shift`  | Move up / down                                      |
| `L‑Ctrl` (hold)      | Sprint (×2.5)                                       |
| `P`                  | Pause / resume (time scale 0, releases the cursor)  |
| `M`                  | Switch between the PNG and the procedural atlas     |
| `N`                  | Music on / off (generated ambient loop)             |
| `F1`                 | Performance overlay (FPS, frame times, counters)    |
| `F3` / `F4`          | Chunk bounds / freeze the culling frustum           |
| `F5`                 | Sun shadows on / off                                |
| `F6` / `F9`          | Quick save / quick load                             |
| Mouse click          | Re‑capture the cursor (when not paused)             |
| `Esc`                | Quit                                                |

---

## Repository layout

```
miniGameEngine/
├── CMakeLists.txt          Root build script (options, dependencies, subdirectories)
├── CMakePresets.json       dev / release / ci presets
├── CONTRIBUTING.md         Workflow, conventions, PR rules
├── CLAUDE.md               Condensed context for AI assistants / new contributors
├── README.md               This file
├── LICENSE                 GNU LGPL v2.1
├── docs/                   Cross‑cutting documentation
│   ├── CLI.md              mge CLI tool guide (new/build/run/test/check/doctor)
│   ├── FIRST_GAME.md       Your first game in 10 minutes
│   ├── GUIDE.md            Comprehensive user guide and engine manual
│   ├── GUIDE_3D_ACTION.md  Walkthrough of the 3D action vertical slice
│   ├── ROADMAP.md          Goals, decisions, milestones → GitHub issues
│   ├── adr/                Architecture decision records
│   ├── ARCHITECTURE.md     Main loop, namespaces, rendering pipeline, ownership
│   ├── BUILDING.md         Dependencies, build/run, troubleshooting
│   └── KNOWN_ISSUES.md     Bugs, quirks and technical debt found while reviewing
├── tools/                  Developer utilities
│   └── mge/                mge CLI executable (C++17, std only + mge_core)
├── src/                    Engine source             → src/README.md
│   └── mge/                One folder per CMake target → src/mge/README.md
│       ├── core/           mge_core: headless, no SDL/GPU (Time)
│       ├── procgen/        mge_procgen: headless procedural generation (meshes, noise, SDF, terrain)
│       ├── voxel/          mge_voxel: headless voxel worlds (blocks, chunks, meshing)
│       ├── platform/       mge_platform: PlatformModule, SDL window, SDL→input
│       ├── gpu/            mge_gpu: GpuModule + RAII wrappers over SDL3 GPU (Vulkan)
│       ├── graphics/       mge_graphics: Texture2D, MeshRenderer (the renderer on SDL GPU)
│       ├── synth/          mge_synth: headless audio (mixer, synthesis)
│       ├── audio/          mge_audio: AudioModule, the mixer on SDL3 audio
│       ├── video/          mge_video (optional): video files as textures, with sound
│       ├── services/       mge_services: achievements, leaderboards, cloud files (local or Steam)
│       └── app/            mge_main: main() (core-only)
├── game/                   The game (voxel sandbox)  → game/README.md
├── bench/                  Benchmarks (ecs_bench)
├── cmake/                  CMake helpers: mge_add_game() (MgeGame.cmake)
├── templates/              Game templates for scripts/new-game.sh → templates/README.md
├── examples/               Small engine programs (headless_smoke) → examples/README.md
├── tests/                  doctest unit tests (headless): core/, platform/, game/ → tests/README.md
├── assets/                 Runtime data              → assets/README.md
│   ├── textures/           512×512 block tileset atlas
│   ├── sounds/             WAV sound effects (used by examples/platformer2d)
│   ├── music/              MP3 music (unused until M5)
│   └── levels/             ASCII 2D levels (examples/platformer2d)
├── build/, build-*/        CMake build dirs (git-ignored)
└── .vscode/                VS Code: build (Ctrl+Shift+B), run, F5 debug, tests, lint, new game
```

Every folder under `src/`, `game/` and `assets/` has its own `README.md` describing each file in detail.

## Documentation index

| Document | What it covers |
|----------|----------------|
| [docs/FIRST_GAME.md](docs/FIRST_GAME.md) | **Start here to make a game**: quick 10-minute tutorial |
| [docs/USING_THE_ENGINE.md](docs/USING_THE_ENGINE.md) | **Using the engine as a dependency**: CMake package (`find_package`), `FetchContent`, and target list |
| [docs/GUIDE.md](docs/GUIDE.md) | **Comprehensive user guide**: subsystems, modules, physics, audio, procgen, step-by-step game |
| [docs/GUIDE_3D_ACTION.md](docs/GUIDE_3D_ACTION.md) | How the 3D action slice (`examples/action3d`) is built: rules, skinned characters, camera, lighting, UI |
| [docs/CSHARP.md](docs/CSHARP.md) | C# bindings (`bindings/csharp`, .NET 8) |
| [docs/RUST.md](docs/RUST.md) | Rust bindings (`bindings/rust`: `mge-sys` + the safe `mge` crate) |
| [docs/ROADMAP.md](docs/ROADMAP.md) | Goals, key decisions, milestones and GitHub issues |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Workflow, branch/commit/PR rules, conventions, labels |
| [docs/adr/](docs/adr/README.md) | Architecture decision records (SDL3 GPU, headless core, procedural‑first/assets optional) |
| [CLAUDE.md](CLAUDE.md) | Short "everything you need to know" summary and conventions |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | How the pieces fit together at runtime |
| [docs/BUILDING.md](docs/BUILDING.md) | Toolchain, dependencies, running, troubleshooting |
| [docs/MOBILE.md](docs/MOBILE.md) | Games on phones: Android and iOS |
| [docs/ASSETS.md](docs/ASSETS.md) | Asset architecture: procedural code paths vs optional file loaders |
| [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) | Bugs and debt, with file references |
| [src/README.md](src/README.md) | Source tree overview, include/namespace conventions |
| [src/mge/README.md](src/mge/README.md) | Engine module map |
| [src/mge/core/README.md](src/mge/core/README.md) | `mge_core`: Application runner + modules, Clock/Time, Input, Random, ECS, Log (headless) |
| [src/mge/procgen/README.md](src/mge/procgen/README.md) | `mge_procgen`: MeshData, primitives, mesh ops, noise, SDF, terrain (headless) |
| [src/mge/voxel/README.md](src/mge/voxel/README.md) | `mge_voxel`: blocks, chunks, VoxelWorld, chunk meshing (headless) |
| [src/mge/gpu/README.md](src/mge/gpu/README.md) | `mge_gpu`: SDL3 GPU device, swapchain, RAII handles, mesh upload |
| [src/mge/graphics/README.md](src/mge/graphics/README.md) | `mge_graphics`: textures and mesh rendering on SDL GPU |
| [src/mge/platform/README.md](src/mge/platform/README.md) | `mge_platform`: PlatformModule, Window, SDL input translation |
| [src/mge/gameplay/README.md](src/mge/gameplay/README.md) | `mge_gameplay`: attributes, modifiers, abilities, effects, items, inventories, quests, fog of war and unit orders (headless) |
| [src/mge/synth/README.md](src/mge/synth/README.md) | `mge_synth`: mixer and procedural audio (headless) |
| [src/mge/audio/README.md](src/mge/audio/README.md) | `mge_audio`: AudioModule (device, WAV loading) |
| [src/mge/video/README.md](src/mge/video/README.md) | `mge_video`: video files (MPEG-1) as textures, in sync with their sound |
| [src/mge/services/README.md](src/mge/services/README.md) | `mge_services`: achievements, leaderboards and cloud files, in a local folder or on Steam |
| [src/mge/app/README.md](src/mge/app/README.md) | `mge_main`: main() |
| [examples/README.md](examples/README.md) | Example programs (headless smoke test) |
| [game/README.md](game/README.md) | SandboxApp, SandboxBlocks, SandboxTerrain (voxel world) |
| [assets/README.md](assets/README.md) | Asset overview and path rules |

## License

GNU Lesser General Public License v2.1 – see [LICENSE](LICENSE).
