# Odin Example (`examples/odin`)

A minimal **Odin** program using the miniGameEngine C API (`<mge/c/mge_c.h>`) through the foreign
bindings in [`mge/mge_c.odin`](mge/mge_c.odin).
It renders a spinning procedural cube with a dynamic sky, plays a synthesized coin sound on `Space`,
displays 2D bitmap text, and exits on `Esc`.

The cube's rotation lives in a runtime `Spin { speed, angle }` component whose fields are described with
`mge.component_add_field`, `mge.scene_save` and `mge.scene_load`. `S` saves the world to `odin_scene.json` in the working directory
(headless runs save when they end), and the next start loads it, so the cube resumes where it stopped.

Behind the cube stands a small maze (`GRID` in `main.odin`). At start-up `mge.grid_find_path` (grid A*, #380)
solves it from `S` to `G` without diagonal moves, and the path is drawn as small cubes over the walls.

## Prerequisites

- **Odin** compiler (`odin`)
- `libmge_c` built as a shared library (`-DMGE_BUILD_C_SHARED=ON`)

## 1. Build the `mge_c` shared library

From the repository root:

```bash
cmake --preset dev -DMGE_BUILD_C_SHARED=ON
cmake --build --preset dev --target mge_c_shared
```

This produces `build/src/mge/c/libmge_c.so` (or `libmge_c.dylib` on macOS / `mge_c.dll` on Windows).

## 2. Build and run

From `examples/odin/`:

```bash
# Linux / macOS
MGE_LIB="$(cd ../../build/src/mge/c && pwd)"
odin build . -out:odin_hello -extra-linker-flags:"-L${MGE_LIB} -Wl,-rpath,${MGE_LIB}"
./odin_hello
```

If you built the engine in a different directory (for example `build-release/`), point `MGE_LIB` to
that directory's `src/mge/c` folder.

## Headless & offscreen smoke test

Run 60 frames offscreen (no display or audio device required):

```bash
MGE_MAX_FRAMES=60 SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy ./odin_hello
```

Or run completely headless (no SDL/GPU modules initialized):

```bash
./odin_hello --headless
```
