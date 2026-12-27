# 0016. WebAssembly: the headless engine now, graphics when SDL brings them

- Status: Accepted
- Date: 2026-12-26
- Issues: #386, #341

## Context

In a browser, a game or a demo is one click away. The engine draws with the GPU API of SDL3 (ADR 0001) and never with OpenGL,
so WebGL isn't an option, and what is left is WebGPU. On the day of this decision:

- **SDL 3.4, the version of the engine, has no web backend** for its GPU API: Vulkan, Metal and Direct3D 12 only.
- **SDL 3.6 will have one.** Its main branch has a `webgpu` driver and shaders in WGSL (`SDL_GPU_SHADERFORMAT_WGSL`), and there is a
  beta, 3.5.2, since December 2026. There is no date for the final version, and the source of the driver lists what it
  still does wrong, such as the pace of frames in Firefox.
- **Most of the engine doesn't draw.** The core and the modules for procedural generation, voxels, physics, sound synthesis,
  networking, navigation, gameplay and narrative are headless (ADR 0003).

The owner of the project has decided that the web isn't a priority: simulation and tests are enough for now.

## Decision

**The headless libraries build for WebAssembly with Emscripten, and their tests run in Node.js, in CI.** Graphics wait for a
stable SDL 3.6.

- Presets `wasm` and `wasm-threads`, and `scripts/wasm.sh`, which builds, tests and reports sizes. The compiler flags are in
  `cmake/MgeWasm.cmake`. `MGE_BUILD_MODULES` is always off.
- **Threads are optional** (`MGE_WASM_THREADS`, off). In a browser they need `SharedArrayBuffer`, and with it two HTTP headers
  (COOP and COEP) that many hosts of games don't send. So `JobSystem` also works without workers: a background job runs where it is
  added, and the rest on the thread that waits for it, with the same results. Any platform can ask for that with
  `JobSystem::kNoThreads`.
- **C++ exceptions stay on**, with those of WebAssembly itself (`-fwasm-exceptions`), which all current browsers have.
- **The CI job only warns**, like the one for binary sizes. The web doesn't hold up a change to the engine.
- Emscripten isn't a dependency: whoever wants this build installs it.

## Results of the spike

The 1290 tests of the headless build pass in Node.js with threads. Without them, so do 1265: the other 25 are about what
several threads do at once, and are skipped. `examples/headless_smoke`, which generates and meshes 1000 columns of voxel
chunks, also runs in Chromium, in both builds.

| Program | .wasm | gzip |
|---------|------:|-----:|
| `headless_smoke` | 520 KiB | 178 KiB |
| `procgen_gallery` | 562 KiB | 191 KiB |
| `audio_gallery` | 497 KiB | 175 KiB |

The sources needed three corrections, none of them about the web: a missing `#include <iterator>`, a test that hid `raise()`, and
a result that has to be used. The standard library of Emscripten is the one of macOS (libc++), so this build also finds those
mistakes on Linux.

There is no UDP in a browser, so `UdpTransport::open` returns null. `NetSimulator` works. Crash reports need signals, and there are none.

## What graphics would need

In order, once SDL 3.6 is stable. The estimates are for somebody who knows the engine.

| Change | Why | Days |
|--------|-----|-----:|
| SDL 3.6 in every platform | The other backends change too: goldens, validation layers, Metal in CI | 2–3 |
| WGSL for the 77 shaders of the engine and its examples | Today, GLSL becomes SPIR-V, and MSL with SPIRV-Cross. WGSL takes another tool in the build (Naga or Tint) and one more format in `ShaderCode` | 3–5 |
| A main loop that returns | A page can't wait. `Application::run()` has to give each frame to the browser, or the build has to use Asyncify, which SDL's backend asks for already and which makes programs larger and slower | 2–3 |
| No waiting for the GPU in the middle of a frame | Captures, readbacks and `waitIdle` | 1–2 |
| Limits of WebGPU | 16 textures and 8 storage buffers per stage are enough for the meshes (15 and 4). Missing: several indirect draws in one (SDL's backend makes them one by one: GPU-driven scenes gain less), writing to storage from the vertex stage, and formats that depend on the device | 2–4 |
| Assets | `--preload-file` or downloads for `readAssetFile`, ASTC and BC7 according to the device | 1–2 |
| Sound and input | The SDL modules have a web version. Sound only starts after a click, and the mouse is locked only from one | 1–2 |
| Render tests in a browser | Chromium with software WebGPU, with its own tolerance | 2–3 |

About three to five weeks for everything, and one or two for `Renderer2D` alone.

## Alternatives considered

- **A WebGPU backend of our own behind `mge_gpu`, for 2D first.** SDL is about to give the same for nothing. It would be a second path
  to maintain for 3,000 lines of `mge_gpu`, and thrown away in months.
- **SDL's main branch, or the beta, now.** For the whole engine it risks the platforms that people use for one that isn't a priority.
- **Only waiting.** The headless build costs little, and is useful by itself: simulations, servers and tools in Node.js, worlds and
  music made in a page, and a second compiler and standard library that check the sources.
- **WebGL.** Against ADR 0001, and without compute shaders and storage buffers, which most of the renderer uses by now.

## Consequences

- The logic of a game can be tried in a page or in Node.js. A game with a window can't yet.
- New headless code has to work without threads: never wait for a job without `waitIdle`, a future, or a `JobGroup`. Tests that need two
  threads at once say so with `mge::test::needsThreads()`.
- The next step is to look at SDL 3.6 when it is stable, and to decide again with a new ADR.
