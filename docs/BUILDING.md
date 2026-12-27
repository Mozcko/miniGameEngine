# Building and running

## Requirements

| Dependency | Used for | Found by CMake? | Fedora package | Debian/Ubuntu package |
|------------|----------|-----------------|----------------|-----------------------|
| CMake ≥ 3.10 | build | – | `cmake` | `cmake` |
| C++17 compiler | build | – | `gcc-c++` | `g++` |
| SDL3 ≥ 3.2 | window, events, input, audio | `FetchContent` with `FIND_PACKAGE_ARGS`: system package if installed, otherwise **built from source** (pinned 3.4.18, SHA‑256) | `SDL3-devel` | not packaged in 24.04 → built from source |
| Vulkan loader + driver | SDL3 GPU backend (`mge_gpu`) | loaded at runtime by SDL | `vulkan-loader` + `mesa-vulkan-drivers` | `libvulkan1` + `mesa-vulkan-drivers` |
| glslang | GLSL → SPIR‑V shader compiler (build time, #29) | `find_program(glslang / glslangValidator)`; if missing, **built from source** (pinned 16.2.0, SHA‑256) | `glslang` | `glslang-tools` |
| Vulkan validation layers (optional) | GPU API error checking in Debug builds | loaded at runtime | `vulkan-validation-layers` | `vulkan-validationlayers` |
| GLM | math (header‑only) | **no** – must be on the default include path | `glm-devel` | `libglm-dev` |
| stb_image | PNG loading (header‑only) | **no** – included as `<stb/stb_image.h>` | `stb_image-devel` (or `stb-devel`) | `libstb-dev` |

`STB_IMAGE_IMPLEMENTATION` is defined in `src/mge/graphics/Texture2D.cpp` with `STB_IMAGE_STATIC`
(private to that file). The render tests have their own copy, plus stb_image_write.

## Build

Use the CMake presets (CMake ≥ 3.21):

```bash
cmake --preset dev && cmake --build --preset dev        # Debug + warnings      → build/
cmake --preset release && cmake --build --preset release # Release              → build-release/
cmake --preset release-lto && cmake --build --preset release-lto # Release + LTO → build-release-lto/
cmake --preset ci && cmake --build --preset ci          # Debug + -Werror (CI)  → build-ci/
cmake --preset asan && cmake --build --preset asan      # Debug + ASan/UBSan    → build-asan/
cmake --preset minsize && cmake --build --preset minsize # MinSizeRel + size flags → build-minsize/
```

A plain `cmake -S . -B build && cmake --build build` also works and defaults to **Release**.

| Option | Default | Effect |
|--------|---------|--------|
| `CMAKE_BUILD_TYPE` | `Release` | Set automatically for single‑config generators when empty |
| `MGE_WARNINGS` | `ON` | `-Wall -Wextra -Wshadow` (`/W4` on MSVC), applied to our code only |
| `MGE_WERROR` | `OFF` | Treat warnings as errors (`ON` in the `ci` preset) |
| `MGE_BUILD_TESTS` | `ON` | Build the test executables and register them with CTest |
| `MGE_SANITIZERS` | `OFF` | AddressSanitizer + UndefinedBehaviorSanitizer for the whole build (`asan` preset). UB aborts (`-fno-sanitize-recover`) |
| `MGE_BUILD_BENCHMARKS` | `ON` | Build `bench/` (e.g. `ecs_bench`; run from a Release build) |
| `MGE_BUILD_MODULES` | `ON` | `OFF` = only `mge_core` (no SDL/GPU dependencies) |
| `MGE_SHADERS_MSL` | `ON` on macOS, `OFF` elsewhere | Cross-compile SPIR-V shaders to MSL via `spirv-cross` for Metal (`SDL_GPU_SHADERFORMAT_MSL`) |
| `MGE_SIZE_OPTIMIZE` | `OFF` | Optimize binaries for minimum size (`-Os`, LTO/IPO, gc-sections, strip). `ON` in the `minsize` preset |
| `MGE_LTO` | `OFF` | Link-time optimization of the engine and the games. `ON` in the `release-lto` preset and in `scripts/pgo.sh` |
| `MGE_PGO` | `OFF` | Profile-guided optimization: `GENERATE` records a profile, `USE` builds with it. See "Faster builds" |
| `MGE_NATIVE` | `OFF` | `-march=native`: for binaries that only run on this machine. See "Faster builds" |
| `MGE_SOURCE_ASSET_FALLBACK` | `ON` | Use the repository's source `assets/` folder as a last-resort fallback in `assetPath()` (`OFF` in CI zero-asset check and distributable packages) |
| `MGE_INSTALL` | `OFF` | Export and generate CMake installation rules (`find_package(mge)`). Requires system SDL3 |

- Every preset's build dir is a sibling of `assets/`, so the game's `../assets/...` paths work
  from any of them. `build/` and `build-*/` are git‑ignored.
- `compile_commands.json` is generated in the build dir (for clangd / clang‑tidy).
- The build must stay **warning‑free** on GCC and Clang.
- Targets:

  | Target | Kind | Defined in | Contents |
  |--------|------|------------|----------|
  | `mge_core` | static lib | `src/mge/core/` | Headless core – **no SDL/GPU** (std + GLM): Application runner, Module, Clock/Time, Input, Random, ECS, Log |
  | `mge_procgen` | static lib | `src/mge/procgen/` | Procedural generation, headless (always built) |
  | `mge_voxel` | static lib | `src/mge/voxel/` | Voxel worlds, headless (always built) |
  | `mge_platform` | static lib | `src/mge/platform/` | `PlatformModule`: window, GL context, input |
  | `mge_gpu` | static lib | `src/mge/gpu/` | SDL3 GPU (Vulkan): `GpuModule`, RAII handles, mesh upload |
  | `mge_graphics` | static lib | `src/mge/graphics/` | Renderer on SDL GPU: `Texture2D`, `MeshRenderer` |
  | `mge_audio` | static lib | `src/mge/audio/` | `AudioModule` |
  | `mge_video` | static lib | `src/mge/video/` | Video files (#532); not with `-DMGE_VIDEO=OFF` |
  | `mge_services` | static lib | `src/mge/services/` | Achievements, leaderboards, cloud files (#538); with Steam: [below](#steam) |
  | `mge_main` | OBJECT lib | `src/mge/app/` | `main()` → `createApplication()` → `run()` (core‑only) |
  | `sandbox_world` | static lib | `game/` | Sandbox blocks + terrain generator (headless, on `mge_voxel`) |
  | `sandbox` | executable | `game/` | The game; output in the build dir root |
  | `mge_core_tests`, `mge_procgen_tests`, `mge_voxel_tests` | executables | `tests/` | Headless tests |
  | `mge_platform_tests`, `mge_gpu_tests`, `game_tests` | executables | `tests/` | Platform, GPU (label `gpu`, offscreen) and sandbox tests |
  | `ecs_bench`, `noise_bench` | executables | `bench/` | ECS and noise benchmarks (run from a Release build) |

  Every target lists its sources explicitly in its own `CMakeLists.txt`: add new files there.
- `-DMGE_BUILD_MODULES=OFF` builds only the headless targets (`mge_core`, `mge_procgen`, `mge_voxel`, their tests and `procgen_gallery`). No SDL or GPU is
  needed; this is how CI proves the core is headless.
- Include roots are `src/` (`#include <mge/core/Time.h>`) and the repo root, for the game (`#include <game/SandboxTerrain.h>`).

## SDL3: system package or built from source

`CMakeLists.txt` declares SDL3 with `FetchContent_Declare(... FIND_PACKAGE_ARGS 3.2 CONFIG)`:

- If an SDL3 ≥ 3.2 CMake package is installed (Fedora: `sudo dnf install SDL3-devel`), it is
  used. This is the fastest option.
- Otherwise SDL **3.4.18** is downloaded (SHA‑256 pinned) and built as a static library inside the
  build dir. That is how CI works on Ubuntu 24.04, which doesn't package SDL3. The configure step
  prints which path was taken (`SDL3: usando la instalación del sistema` / `compilado desde el
  código fuente`).
- Building from source needs SDL's Linux development headers (X11, Wayland, EGL/GL, xkbcommon,
  audio backends). CI installs them in `scripts/ci-install-deps.sh`; the full list is in SDL's
  [README-linux](https://wiki.libsdl.org/SDL3/README-linux#build-dependencies).
  - The XScrnSaver extension is disabled (`SDL_X11_XSCRNSAVER=OFF`), so its package isn't needed.
  - Without libdecor (`libdecor-devel` / `libdecor-0-dev`), SDL still builds, but windows on GNOME
    Wayland have no title bar.
- To force a source build even with SDL3 installed:
  `-DFETCHCONTENT_TRY_FIND_PACKAGE_MODE=NEVER`.

## Sanitizers

```bash
cmake --preset asan && cmake --build --preset asan && ctest --preset asan
cd build-asan && SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy timeout -s INT 10 ./sandbox
```

GCC needs its ASan/UBSan runtimes (Fedora: `sudo dnf install libasan libubsan`). Clang ships them:
`CC=clang CXX=clang++ cmake --preset asan`. The test preset sets `ASAN_OPTIONS=detect_leaks=1` and
makes UBSan halt on the first error.

**ThreadSanitizer** (data races in the `JobSystem` and the work it runs), headless modules only:

```bash
CC=clang CXX=clang++ cmake --preset tsan && cmake --build --preset tsan && ctest --preset tsan
```

`MGE_TSAN` can't be combined with `MGE_SANITIZERS` (ASan).

## Faster builds

Plain `release` is what most games need. These options, all off by default, get some more out of the same code (#504). They
apply to the engine and the games, not to SDL, glslang or Jolt, and don't change any result: the same world, physics and
replays come out.

**LTO and PGO.** Link-time optimization (`MGE_LTO`) lets the compiler inline across files. Profile-guided optimization
(`MGE_PGO`) also tells it which code runs most:

```bash
scripts/pgo.sh                              # GCC → build-pgo/
CC=clang CXX=clang++ scripts/pgo.sh         # Clang
```

The script builds `mge_bench` with counters, runs its benchmarks and whole frames, and builds everything again with that
profile, with LTO. It takes about twice the time of a normal build. The steps by hand are the presets `release-pgo-record`
and `release-pgo` (they share `build-pgo/`, because GCC looks for each profile by the path of its object file) with a run of the
program in between; with Clang also `llvm-profdata merge -output=build-pgo/pgo/merged.profdata build-pgo/pgo/*.profraw`.
A profile is for one compiler version and for the code it was recorded with: record it again after larger changes.

To record your own game, which knows better what matters to it:

```bash
MGE_PGO_TRAIN="env MGE_MAX_FRAMES=2000 ./sandbox" MGE_PGO_TARGET=sandbox scripts/pgo.sh
```

The command runs in the build folder, and the program has to end normally: the profile is written on exit.

**This machine only.** `-DMGE_NATIVE=ON` adds `-march=native`, so the compiler uses all that this CPU has (AVX2, for example, also
in batch noise). The binaries may crash on another CPU: don't distribute them. Fused multiply-add stays off, because it
rounds differently.

Time compared with plain `release` of the same compiler, on a shared 4-core x86-64 VM (the best of 8 runs of each; a few percent
up or down is noise):

| | Whole frames (voxel streaming, 10k bodies) | 12 benchmarks (frames, physics, meshing, skinning, crowds, occlusion) |
|---|---|---|
| Clang 18, LTO | −2 % | +2 % |
| Clang 18, LTO + PGO | **−15 %** | −7 % |
| GCC 13, LTO | −6 to +2 % | 0 % |
| GCC 13, LTO + PGO | 0 to +1 % | −2 to −8 % |
| GCC 13, LTO + native | −4 to −15 % | −2 to −3 % |

So use Clang for PGO. Skinning gets slower in some of these builds (8 % with Clang and PGO, up to 50 % with GCC and native):
measure your own game before you decide. LTO alone makes `mge_bench` 30–40 % smaller.

## Small builds

To compile compact distribution binaries with minimum executable size:

```bash
cmake --preset minsize && cmake --build --preset minsize
scripts/check-size.sh build-minsize
```

### What the size optimization flags do

When `MGE_SIZE_OPTIMIZE=ON` (configured automatically by the `minsize` preset):
- **Compilation flags:**
  - `-Os`: optimizes for small code size instead of speed.
  - `-ffunction-sections -fdata-sections`: places each function and global variable into its own ELF section so unused functions can be removed at link time.
  - `-fvisibility=hidden` on internal static libraries: marks engine library symbols as hidden, allowing the linker and compiler to eliminate unreferenced code across object boundaries.
  - Exceptions and stack unwinding tables are **preserved** (`std::future` in `JobSystem` can rethrow exceptions).
- **Linking flags (`NOT MSVC AND NOT APPLE`):**
  - `-Wl,--gc-sections`: enables garbage collection of unreferenced sections, stripping dead code and data.
  - `-s`: strips symbol tables and debug information from the final ELF binaries.
- **Interprocedural Optimization (IPO / LTO):**
  - Checked via `check_ipo_supported()` and enabled (`CMAKE_INTERPROCEDURAL_OPTIMIZATION=ON`) on our engine and game targets (not on third-party dependencies such as SDL3 or glslang).

### Checking and updating the size budget

Binary sizes are tracked in CI against the budgets in `cmake/size-budget.txt`. The budgets are **soft**:
they keep size growth visible but never block a change.

```bash
scripts/check-size.sh build-minsize            # report only, always exits 0
scripts/check-size.sh --strict build-minsize   # exits 1 if a binary is over budget (or MGE_SIZE_STRICT=1)
```

The script prints a markdown table comparing the size of each binary (`headless_smoke`, `platformer2d`, `sandbox`,
`procgen_gallery`, `audio_gallery`, `sdf_glide`, `guide_game`, `c_hello`) against its budget. In GitHub Actions the
table is appended to `$GITHUB_STEP_SUMMARY` and every over-budget binary gets a warning annotation on the run; the
`size budget` job stays green.

**How to update budgets:**
Updating the budget is optional and does not have to happen in the PR that grows a binary. When the growth is expected,
refresh the numbers so the next unexpected jump stands out:
1. Build locally with `cmake --preset minsize && cmake --build --preset minsize` (or with static SDL3 as in CI).
2. Note the measured size in bytes.
3. Calculate the new budget: `measured size + 10%`, rounded up to the nearest 4 KiB (`4096` bytes).
4. Update the corresponding lines in `cmake/size-budget.txt` (the numbers are in the CI `size budget` job's summary).

## Headless runs

SDL3's offscreen video driver plus Vulkan's `VK_EXT_headless_surface` (Mesa drivers, including
lavapipe) lets any SDL GPU program run without a display (useful in CI and over SSH):

```bash
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy MGE_MAX_FRAMES=300 ./build/sandbox
```

`MGE_MAX_FRAMES=N` makes any engine application exit cleanly after N frames, unless the game set
`ApplicationConfig::maxFrames` itself.

## WebAssembly

The headless part of the engine (core, procedural generation, voxels, physics, synthesis, networking, UI, gameplay, narrative) also
builds for WebAssembly, for Node.js and for browsers. There is no window, graphics or sound there yet: see
[ADR 0016](adr/0016-webassembly.md). Install [Emscripten](https://emscripten.org/docs/getting_started/downloads.html) (CI uses
7.0.5), and then:

```bash
source <emsdk>/emsdk_env.sh
cmake --preset wasm -G Ninja && cmake --build --preset wasm && ctest --preset wasm   # → build-wasm/, tests in Node.js
scripts/wasm.sh                                                                      # that, also with threads, and sizes
node build-wasm/headless_smoke.js
```

**In a browser:** each build folder has a `run.html`, which runs a headless program in a worker and shows its log. Environment
variables go in the address:

```bash
python3 -m http.server -d build-wasm      # http://localhost:8000/run.html?headless_smoke&MGE_PROFILE=0
```

In a page of yours, start the `.js` of the program in a worker, as `cmake/wasm/run.html` does: `Application::run()` returns at the end,
and a page can't wait for it.

**Threads** (`wasm-threads`, or `-DMGE_WASM_THREADS=ON`): the page has to come with the headers `Cross-Origin-Opener-Policy: same-origin`
and `Cross-Origin-Embedder-Policy: require-corp`. Without threads, `JobSystem` has no workers, and each job runs where it is added.
`JobSystem jobs(JobSystem::kNoThreads)` does the same on any platform, which tells you whether a bug comes from the threads.

**Files:** programs for a browser only see files in memory. Put some there with
`target_link_options(<game> PRIVATE "--preload-file=${CMAKE_SOURCE_DIR}/assets@/assets")` and `MGE_ASSET_DIR=/assets`. A tool that only runs in
Node.js sees those of the computer with `mge_wasm_node_files(<target>)`.

## Phones

Android with Gradle and iOS with Xcode: [MOBILE.md](MOBILE.md) (#387).

## Shaders

Shaders are GLSL (Vulkan dialect), compiled to SPIR‑V **at build time** and embedded in the
executable, so no shader file is read at runtime:

```cmake
mge_add_shaders(my_game SHADERS shaders/mesh.vert shaders/mesh.frag)   # cmake/MgeShaders.cmake
```

```cpp
#include <shaders/mesh_vert.h>          // generated: mge::shaders::kMeshVert (a mge::ShaderCode)
mge::ShaderResources resources;
resources.uniformBuffers = 1;
mge::GpuShader vs = device.createShader(mge::shaders::kMeshVert, resources);
```

- **Stage** comes from the extension: `.vert`, `.frag` or `.comp`.
- **Rebuilds:** editing a shader recompiles only that shader and the files that include its
  header. `#include` inside GLSL isn't supported yet.
- **Binding convention** (required by SDL GPU), detailed in `src/mge/gpu/Shader.h`:

  | Stage | Textures and buffers | Uniform buffers |
  |-------|----------------------|-----------------|
  | vertex | `set 0` | `set 1` |
  | fragment | `set 2` | `set 3` |

- **Compiler:** the system `glslang` if installed, otherwise glslang is built from source once
  (~1–2 min).
- **Linting:** `scripts/lint.sh` builds the `mge_generated_shaders` target before clang‑tidy,
  because the analysis needs the generated headers.

## Adding a game

```bash
scripts/new-game.sh space_shooter              # window template  → examples/space_shooter/
scripts/new-game.sh simulation --headless      # headless template
cmake --preset dev                             # pick up the new folder
cmake --build --preset dev --target run-space_shooter
```

Every program is declared with **`mge_add_game()`** (`cmake/MgeGame.cmake`):

```cmake
mge_add_game(<name>
    SOURCES <files...>             # required
    [LIBRARIES <libs...>]          # extra game libraries
    [MODULES platform gpu graphics audio]   # engine modules (this is the default; `render` = legacy GL)
    [HEADLESS]                     # no modules: no window, GPU or SDL
    [SMOKE_FRAMES <n>])            # CTest smoke test running n frames (windowed → offscreen, label gpu)
```

It links `mge_main` and the modules, applies the warnings, puts the executable in the build‑dir
root, and adds a `run-<name>` target. `run` points at `MGE_MAIN_GAME` (default `sandbox`). See
[`templates/README.md`](../templates/README.md).

## Steam
`mge_services` uses Steam only when it is built with the SDK of Steamworks (1.61 or later). The SDK isn't part of the engine:
download it from [Steamworks](https://partner.steamgames.com/), keep it out of your repository and say where it is.

```bash
cmake --preset release -DMGE_STEAMWORKS_SDK=$HOME/steamworks/sdk   # The folder with public/ and redistributable_bin/
```

- `mge_add_game(… MODULES … services)` copies Steam's library (`libsteam_api.so`, `libsteam_api.dylib` or `steam_api64.dll`) next to the
  game. It has to be shipped with it. On Linux and macOS, the program finds it there if it has `$ORIGIN` or `@executable_path` in its
  rpath: `set_target_properties(game PROPERTIES INSTALL_RPATH "$ORIGIN")` before installing.
- While developing, a file `steam_appid.txt` with the number of the app, next to where the game runs, lets it start without Steam's
  launcher. Don't ship it.
- At the start of `main`, `if (mge::restartThroughSteam(appId)) return 0;` makes sure that the game was started by Steam.
- Without the option, or when Steam isn't running, `createPlatformServices` gives the [local ones](../src/mge/services/README.md).

## Tests

Unit tests use [doctest](https://github.com/doctest/doctest) (fetched by CMake, pinned + hash‑checked, never linked into the game) and run through CTest:

```bash
cmake --preset dev && cmake --build --preset dev
ctest --preset dev            # or: ctest --test-dir build --output-on-failure
```

Tests are **headless**: they need no display. Tests labelled `gpu` need a GPU driver: Vulkan for
`mge_gpu_tests`, `render_tests` and the SDL GPU smoke tests, OpenGL for the legacy sandbox smoke test.
They render offscreen and are **skipped** when no GPU is found, unless `MGE_REQUIRE_GPU=1`, as in
CI, where Mesa lavapipe provides software Vulkan. With the validation layers installed, any `Validation Error`
in a GPU test's output fails it (CTest `FAIL_REGULAR_EXPRESSION`). That catches API misuse and leaked GPU
objects. CI also sets `MGE_REQUIRE_VALIDATION=1`, and `gpu_validation_probe` proves the mechanism works. Skip them all with
`ctest -LE gpu`. Disable tests with `-DMGE_BUILD_TESTS=OFF`. See `tests/README.md`.

**Render tests (golden images):** `render_tests` draws scenes offscreen and compares them with PNGs
in `tests/render/golden/`. A comparison passes when at most 1 % of pixels differ by more than 8/255
in any channel; the tolerance covers driver differences at triangle edges.
- After an intended visual change: `MGE_UPDATE_GOLDEN=1 ./build/tests/render_tests`, then **look
  at the new PNGs** before committing them.
- On failure, the rendered image and a red diff image are written to `<build>/tests/render_output/`.

## Continuous integration

`.github/workflows/ci.yml` runs on every push to `main` and on every pull request (Ubuntu 24.04;
superseded runs are cancelled):

| Job | What it proves |
|-----|----------------|
| `gcc`, `clang` | `ci` preset (Debug, `-Werror`) builds; all tests pass headless, including GPU and render tests and the smoke runs on Mesa lavapipe (Vulkan) with validation enforced |
| `macos` | `ci` preset on `macos-15` (Apple Silicon): builds with `-Werror` and MSL shaders (`spirv-cross`), runs the non-GPU test suite. The GPU and render tests run too where there is a Metal device; GitHub's virtual machines have none, so there they skip themselves |
| `sanitizers` | `asan` preset: the same tests and smoke runs under ASan + UBSan, with no display server |
| `tsan` | `tsan` preset (clang): core, procgen and voxel tests under ThreadSanitizer (job system, parallel generation/meshing) |
| `core-only` | `mge_core`, `mge_procgen` and `mge_voxel` build and their tests pass on a machine **without** SDL/GL headers |
| `webassembly` | `scripts/wasm.sh`: the headless tests pass in Node.js, with and without threads; reports sizes. It only warns |
| `lint` | `scripts/lint.sh`: clang-format and naming (22.1.8) |

Dependencies come from `scripts/ci-install-deps.sh` (SDL3 build deps plus Mesa software drivers).

A PR may only be merged when all jobs are green. To reproduce CI locally:
`cmake --preset ci -G Ninja && cmake --build --preset ci && ctest --preset ci`.

## Run

```bash
scripts/run.sh [preset] [-- game args]   # configure if needed + build + run (default preset: dev)
cmake --build --preset dev --target run  # same, as a CMake target
./build/sandbox                          # the binary itself, from any directory
```

The game no longer depends on the working directory. `mge::assetPath("shaders/x.vert")`
(`<mge/core/Assets.h>`) resolves the asset root once, logs it, and searches in this order:
1. the `MGE_ASSET_DIR` environment variable;
2. `<exe dir>/assets`;
3. `<exe dir>/../assets`, the normal case (`build*/sandbox` → `assets/`);
4. the source tree's `assets/`, whose absolute path is baked in at configure time. This means a
   build dir placed anywhere still works.

Useful environment variables: `MGE_MAX_FRAMES=N` (exit after N frames), `MGE_MAX_FPS=N` (frame rate cap, 0 = none), `MGE_CRASH_DIR=<folder>` (crash reports, #539), `MGE_RECORD=<file>` and `MGE_REPLAY=<file>` (replays, #537; `MGE_REPLAY_FAST=1` as fast as it goes), `MGE_MOUSE_TOUCH=1` (the mouse is a finger, two with Ctrl, #536), `MGE_COLOR_VISION=protan|deutan|tritan|achromat` (what the colour-blind see, or with `-correct` colours that they can tell apart, #535), `MGE_VSYNC=0|1` (override
`ApplicationConfig::vsync`), `MGE_GPU_DEBUG=0|1` (GPU validation on/off; default on in Debug), `MGE_GPU_TIMING=1` (GPU times per pass, #530), `MGE_ASSET_DIR`,
`SDL_VIDEODRIVER=offscreen`, `SDL_AUDIODRIVER=dummy`.

Expected console output at startup (engine log on stderr: `[seconds] [LEVEL] [Category] message`):
```
[    0.000] [INFO ] [Audio] Sistema de audio inicializado
[    0.061] [INFO ] [Window] OpenGL <driver string>
```

## Troubleshooting

| Symptom | Cause / fix |
|---------|-------------|
| `[Texture] No se pudo leer …` / `[Sandbox] No se pudo cargar el atlas` | The asset root is wrong: check the `[Assets] Raíz de assets` log line, or set `MGE_ASSET_DIR=/path/to/assets` |
| SDL configure error `Couldn't find dependency package for …` | Building SDL3 from source without one of its dev packages: install it (see above) or `sudo dnf install SDL3-devel` to skip the source build. |
| `[Gpu] No hay una GPU compatible (SDL GPU, SPIR-V)` | No Vulkan driver: install `vulkan-loader` + `mesa-vulkan-drivers` (or the GPU vendor's driver). Software fallback: `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json` (lavapipe) |
| `[Audio] No se pudo abrir el dispositivo de audio` | No audio device; non‑fatal, game continues silently. |
| `fatal error: stb/stb_image.h` / `glm/glm.hpp` not found | Install the header packages above, or add their include dir to `include_directories()` in CMakeLists. |
| Mouse can't escape window | Cursor is locked by design. Press `P` to pause (releases it) or `Esc` to quit. |

## VS Code

Open the folder and install the recommended extensions (**CMake Tools**, **C/C++**, CMake syntax;
VS Code suggests them from `.vscode/extensions.json`). CMake Tools then configures with the `dev`
preset.

| Want to… | Do |
|----------|----|
| Build | **Ctrl+Shift+B** ("Build (dev)", configures first if needed) |
| Run the game | Terminal → Run Task → **Run game** (or "Run game (offscreen, 300 frames)") |
| Debug the game | **F5** → "Debug sandbox" (gdb, builds first). "Debug sandbox (offscreen, 300 frames)" needs no window |
| Debug tests | F5 → "Debug core tests" / "Debug game tests", then enter a doctest filter (e.g. `*chunk*`, or `*` for all) |
| Run tests | Run Task → **Test (dev)** (default test task) or **Test (ASan + UBSan)**; CMake Tools' Testing panel also lists every CTest test |
| Lint / format | Run Task → **Lint (format + naming)** (`scripts/lint.sh --fix`); files are also formatted on save with `.clang-format` |
| New game | Run Task → **New game** (asks for a name and template, then reconfigures) |

IntelliSense takes include paths and flags from CMake Tools. `build*/` folders are hidden from the
explorer and from search.

## The `build/` folder

`build/` is git-ignored (#1). It used to be committed, binary included; it was removed from the index with `git rm -r --cached build`.
