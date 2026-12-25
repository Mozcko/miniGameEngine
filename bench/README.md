# bench/

Microbenchmarks, whole-frame scenes and performance regression tracking for the engine.

No window or audio device is needed. With the SDL/GPU modules in the build, a few benchmarks also use a GPU when there is one
(and are skipped otherwise); without them (`-DMGE_BUILD_MODULES=OFF`) only the headless ones exist.

## Executables

- **`mge_bench`**: Unified benchmark runner covering all engine subsystems, plus the frame scenes (`FrameScenes.cpp`).
- **`ecs_bench`**: Legacy standalone ECS component iteration benchmark.
- **`noise_bench`**: Legacy standalone noise generation benchmark.

## Building and Running Locally

Always run benchmarks in **Release** mode to enable compiler optimizations:

```bash
# Configure and build the release preset
cmake --preset release
cmake --build --preset release --target mge_bench

# Run all benchmarks
./build-release/bench/mge_bench

# Run with custom options
./build-release/bench/mge_bench --quick
./build-release/bench/mge_bench --filter voxel
./build-release/bench/mge_bench --filter "frame: "
./build-release/bench/mge_bench --json results.json
```

### Command Line Options

- `--quick`: Runs fewer iterations per benchmark. Ideal for quick smoke checks during development or CI sanity runs.
- `--filter <substr>`: Filters benchmarks by name substring (e.g., `--filter noise` or `--filter physics`).
- `--json <path>`: Writes the benchmark results in JSON format for automated comparison or baseline archival.
- `--help, -h`: Prints command-line usage information.

## Frame Scenes

A microbenchmark says what one function costs; these say what a frame costs. Each scene is an `Application` without a window, on a
`ManualClock`: every run simulates the same frames. After a warm-up it measures 240 of them, and reports the frame, its phases
(`fixed`, `update`, `render`) and the systems and profiler scopes inside them, in milliseconds.

| Scene | What it does |
| :--- | :--- |
| `frame: voxel streaming` | The sandbox's terrain, view distance and LODs, flying fast enough to load chunks in every frame |
| `frame: 1k characters` | A crowd on a flow field: animators, blend spaces, a waving layer, 30-joint skinning, LOD and culling (needs the modules) |
| `frame: 2D level, 2k sprites` | A 2000×500 tilemap, walkers against its tiles, triggers, sprite animation, the 2D batch and its layers (needs the modules) |
| `frame: 10k bodies` | Boxes and spheres piled in a pit, some thrown up in every step; transforms and the draw list |

- They measure the CPU side only: nothing is sent to a GPU.
- `workers` in the voxel scene is the main thread waiting for the job pool. A game doesn't wait; the scene does, so that every run
  meshes the same chunks in the same frames. `streaming` is what a game would notice.
- Medians don't add up exactly, and rows under 5 µs are left out.
- **Allocations** per frame need `-DMGE_COUNT_ALLOCATIONS=ON` (the `dev` and `ci` presets, and the CI bench job). The frame's count
  every thread; the others only the main thread.
- `ctest -R "bench: frame scenes"` runs them for a few frames, small, to see that they still work.

## Job System

`--filter jobs:` measures a loop on 1 and on 4 threads, and what a loop, a job or a task costs by itself. The same loop with plain
`std::thread`s stands beside it, because it says how much 4 threads can do at most on that machine: those of a virtual one often
share 2 cores.

## Comparing Benchmark Results

Use `scripts/bench-compare.sh` to compare a current JSON run against a baseline:

```bash
# Generate baseline
./build-release/bench/mge_bench --json baseline.json

# ... make code changes ...

# Generate current
./build-release/bench/mge_bench --json current.json

# Compare
./scripts/bench-compare.sh current.json baseline.json
```

## Reading the Report

The benchmark output prints:
- **Median (ns)**: The median execution time per item across runs. Using the median filters out scheduling spikes and intermittent OS interruptions.
- **Min (ns)**: The minimum time observed across runs (the theoretical best without interference).
- **Iterations**: Number of measured items per timed run.
- **Unit**: Unit of the measurement (e.g. `ns/voxel`, `ns/call`, `ns/entity`, `ns/body`).

The frame scenes have a table of their own, in milliseconds: median, 95th percentile and slowest frame, and allocations per frame.
In the JSON they are rows like the others, with `medianMs`, `p95Ms`, `maxMs` and `allocationsPerFrame` added.

In the comparison tables:
- **Baseline**: Median time recorded in the baseline run.
- **Current**: Median time in the current run.
- **Delta %**: Relative difference `((current - baseline) / baseline) * 100`.
- **Status**:
  - `✅ OK`: Within normal tolerance.
  - `🚀 Faster`: Performance improved by more than 10%.
  - `⚠️ Regressed`: Execution time increased by more than 15% (and by more than 0.02 ms, for the rows of a frame).
  - `⚠️ allocates more`: A frame, or a part of it, allocates more than before. Unlike the times, this doesn't vary between runs.

## CI Warning Rationale (> +15%)

The CI workflow executes `mge_bench` in Release mode and compares the results against the latest baseline generated from `main`.

- **Warn-only policy**: When a regression exceeds **+15%**, the check flags the benchmark with a `⚠️` warning in `$GITHUB_STEP_SUMMARY`, but the step still exits with code `0`.
- **Why warn instead of fail?**
  Shared virtual machines in cloud CI environments (such as GitHub Actions runners) run alongside other virtual machines ("noisy neighbors"). CPU core throttling, hyperthreading contention, and hypervisor scheduling introduce unavoidable execution time variance (typically 5–10%). A hard failure would cause non-deterministic, flaky CI builds. The +15% warning threshold alerts reviewers to potential regressions without blocking harmless pull requests.
