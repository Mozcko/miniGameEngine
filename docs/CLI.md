# `mge` CLI

`mge` is a cargo-like developer command-line tool for `miniGameEngine`. It provides unified commands to initialize, build, run, test, format, and diagnose projects created with the engine.

## Installation and Availability

When the engine is compiled as a top-level project (`MGE_BUILD_CLI=ON`), the `mge` executable is built directly into the root of the build directory (`build/mge` on Linux/macOS, `build/mge.exe` or `build/<Config>/mge.exe` on Windows).

When the engine is installed (`MGE_INSTALL=ON`), the tool is installed to `bin/mge` (`bin/mge.exe` on Windows) and its project templates are placed in `share/mge/templates/`.

```bash
# Check version
mge --version

# Verify development environment tools
mge doctor
```

## Subcommands

### `mge new`

Scaffolds a new standalone or in-tree game project from an official engine template.

```bash
mge new [name] [options]
```

When run with **no arguments** on an interactive terminal (`stdin` and `stdout` are TTYs), `mge new` starts the **interactive project wizard (TUI)**.

In non-interactive environments (CI, pipes, scripts, SSH without TTY allocation), `mge new` requires the project name and executes without prompting. Missing arguments report command usage and exit with code 1.

#### Options

- `[name]`: Project identifier. Must match `^[a-z][a-z0-9_]*$` and cannot use engine reserved names (`sandbox`, `run`, `mge_core`, etc.).
- `--lang <cpp|c|python>`: Project language (defaults to `cpp`):
  - `cpp`: Standard C++17 engine project (`Application`, ECS, full module set).
  - `c`: Pure C99 game using the `mge::c` C API and `mge_add_c_game()`.
  - `python`: Python game using `import mge` bindings, `pyproject.toml`, and `pytest`.
- `--template <3d|2d|headless>`: Template type (validated against the chosen language):
  - `3d`: 3D procedural world with camera controller, lighting, sky, character controller, and sound (supported by `cpp`, `c`, `python`).
  - `2d`: Pixel-space 2D game with `Renderer2D`, procedural shapes, bitmap font, collision, and sound (supported by `cpp`, `python`).
  - `headless`: Offscreen deterministic simulation without SDL or GPU dependencies (supported by `cpp`, `c`).
- `--audio` / `--no-audio`: Enables or disables the procedural audio synthesis module (`mge::AudioModule`). Always disabled for `headless`.
- `--license <mit|apache|none>`: Open source license to generate (defaults to `mit`). Automatically sets copyright year and user name from `git config user.name`.
- `--git` / `--no-git`: Initializes a Git repository in the created project (defaults to `--git`).
- `--vscode` / `--no-vscode`: Generates `.vscode/tasks.json` and `.vscode/settings.json` with build, run, test, and lint tasks (defaults to `--vscode`).
- `--dir <path>`: Target directory for project files (defaults to `./<name>`).
- `-y, --yes`: Accepts default choices for all omitted options without prompting.
- `-h, --help`: Displays command help.

#### Interactive Wizard (TUI) Walkthrough

When invoked as `mge new` without arguments, the TUI guides you through each configuration choice with live validation and keyboard navigation:

```text
$ mge new
mge new - Asistente interactivo de proyecto

? Lenguaje del proyecto:
  ❯ C++ (motor completo, máximo rendimiento y control)
    C (API C99 estable, interoperabilidad y simplicidad)
    Python (desarrollo rápido con bindings nanobind y pytest)
? Nombre del proyecto: space_shooter [✓]
? Seleccione plantilla:
  ❯ 3D (mundo 3D procedimental con iluminación, cámara y física)
    2D (juego pixel-space con Renderer2D, figuras y fuentes)
    Headless (simulación determinista sin ventana ni GPU)
? ¿Activar módulo de audio sintetizado? [Sí] No
? Licencia de código abierto:
  ❯ MIT (permisiva, estándar)
    Apache-2.0 (permisiva con concesión de patentes)
    Ninguna / Propietaria
? ¿Inicializar repositorio Git? [Sí] No
? ¿Generar configuración de VS Code (.vscode/)? [Sí] No

Resumen del proyecto:
  Nombre:      space_shooter
  Lenguaje:    cpp
  Plantilla:   3d
  Audio:       Sí
  Licencia:    mit
  Git init:    Sí
  VS Code:     Sí
  Destino:     /home/user/space_shooter

¿Crear proyecto? [Sí] No

Creado '/home/user/space_shooter' (plantilla 3d, clase SpaceShooter).

Siguientes pasos:
  cd space_shooter
  mge run
```

Passing `--lang <lang>` skips the initial language question in the wizard while pre-filtering the available templates.

Pressing `Ctrl+C` at any point cleanly restores terminal attributes and aborts immediately without creating any files.

`mge new` generates an `mge.project` metadata file in the project root:

```ini
name=space_shooter
language=cpp
template=3d
audio=yes
license=mit
```

### `mge build`

Configures and builds the current project or engine target.

```bash
mge build [--release] [--preset <preset>]
```

- **C / C++**: Uses CMake presets (`--preset <p>`, defaults to `dev`).
- **Python**: Runs `python -m pip install -e .` if `pyproject.toml` or `setup.py` exists (or reports nothing to compile). Uses `.venv/bin/python` if a local virtual environment is present.

### `mge run`

Builds the target if necessary, and immediately executes the game.

```bash
mge run [--release] [--preset <preset>] [-- <game_args...>]
```

- **C / C++**: Builds and executes the compiled binary.
- **Python**: Executes `main.py` using `.venv/bin/python` if present (otherwise system `python3`).
- Runtime options after `--` are passed directly to the game.
- Example:
  ```bash
  mge run -- --headless
  ```

### `mge test`

Executes the project's test suite.

```bash
mge test [--release] [--preset <preset>]
```

- **C / C++**: Runs unit tests and offscreen smoke tests via `ctest --preset <preset>`.
- **Python**: Executes `pytest` tests using `.venv/bin/python` or system `python3`.

### `mge check`

Validates code format and guidelines (checks by default, exits 1 on errors; pass `--fix` to apply corrections).

```bash
mge check [--fix]
```

- Inside the engine repository, delegates to `scripts/lint.sh`.
- Inside generated game projects, runs `clang-format` (`--dry-run --Werror` or `-i` with `--fix`) across `src/` and `tests/` on `.cpp`, `.h`, and `.c` files.

### `mge clean`

Removes generated build directories (`build`, `build-*`) in the detected project root.

```bash
mge clean
```

### `mge pack`
Packs a game's assets into one archive (#219), so a shipped game doesn't need a loose `assets/` folder.

```bash
mge pack                          # <project>/assets → ./assets.pak
mge pack path/to/assets -o dist/assets.pak
mge pack --list dist/assets.pak   # Lists the packed paths
```

Every regular file is packed (uncompressed), with paths relative to the folder; hidden files and folders (`.git`,
`.DS_Store`) are skipped. At run time the engine mounts `<executable directory>/assets.pak` (or the file named by
`MGE_ASSET_PACK`) automatically, and every loader reads through it with the same paths as before (see
[ASSETS.md](ASSETS.md#asset-packs)). Don't put the pack next to a development build: it takes priority over the loose
files (and hot reload).

`--compress-textures` stores the PNGs as KTX2 (BC7 with mipmaps; `--texture-format astc|rgba`, `--srgb`) under the
same paths, so the game loads them unchanged (#385). `--texture-dir <prefix>` (repeatable) limits it to PNGs whose
path starts with the prefix, for packs that also hold PNGs read as plain images (e.g. with `readPng`). Atlases of `mge font`
are left as they are.

### `mge android`
Writes the Gradle project that makes an Android app of the game, in `<project>/android` (#387).

```bash
mge android                                              # Of the project in this folder
mge android --id dev.studio.game --title "My game"       # Default: com.example.<name>, and the name with capitals
mge android --target last_train                          # Another program of mge_add_game()
cd android && ./gradlew installDebug                     # On the phone connected by USB
```

It needs the Android SDK and Java 17: [MOBILE.md](MOBILE.md). It doesn't write over a project that is already there: change
its `gradle.properties` instead.

### `mge font`
Turns a TrueType or OpenType font into one that is sharp at any size (#533): an atlas with the distances to the edges of the
letters. Games load it with `loadFontAtlas("fonts/title.json")` (in the C API and the bindings, `mge_font_load` and `Font.load`).

```bash
mge font Title.ttf -o assets/fonts/title.json               # and title.png, with ASCII, Latin-1 and punctuation
mge font Title.ttf --chars latin1,cyrillic                  # also latin-ext, greek, vietnamese, punctuation, none
mge font Title.ttf --chars none --text assets/strings.csv   # the characters that the game's texts have
mge font Title.ttf --size 64 --range 12                     # finer details, wider outlines and shadows
```

`--size` is that of the letters in the atlas (default 40): raise it if thin or curly letters lose details. `--range` is how far
the distances reach (default 6): outlines can be `range / 2 - 1` pixels of the atlas wide. Kerning is included. What the font
doesn't have is left out. Check that the font's licence allows it. The distances are made by
[msdfgen](https://github.com/Chlumsky/msdfgen) (MIT), linked into the CLI only.

### `mge lipsync`
Writes what a mouth does during a recorded voice (#542), `<name>.visemes.json`, for the `LipSync` component
(`lips.speak(assets.load<VisemeTrack>("vo/ana_1.visemes.json"))`) and the `visemes` track of cutscenes.

```bash
mge lipsync vo/ana_1.ogg                                          # From the sound alone
mge lipsync vo/ana_1.ogg --text "You came."                       # More exact
mge lipsync vo/es/*.ogg --strings text/strings.csv --language es  # The text is the one whose key is the file's name
```

It reads WAV (PCM or float) and Ogg Vorbis. With the text (`--text`, `--text-file`, `--strings`), the shapes are those of its
letters, in English (`en`) or Spanish (`es`), and the sound says when; without it they are guessed: how open, wide or round,
closed lips, hisses. The file is short, and can be edited by hand: `[seconds, viseme, weight]`, with the visemes `sil PP FF TH DD
kk CH SS nn RR aa E I O U`. `mge validate` checks it. Tracks of Rhubarb Lip Sync and Amazon Polly load as they are.

### `mge texture`
Compresses textures to KTX2 for the GPU (#385, see [ASSETS.md](ASSETS.md#compressed-textures-ktx2-385)).

```bash
mge texture compress albedo.png --srgb                  # → albedo.ktx2 (BC7, mip chain)
mge texture compress normal.png -o n.ktx2 --format astc # ASTC 4x4 for mobile GPUs
mge texture compress ui.png --format rgba --no-mips     # uncompressed, single level
mge texture info albedo.ktx2                            # {"format": "bc7-srgb", "width": …, "levels": …}
```

`--format` is `bc7` (default; `auto` picks it), `astc` or `rgba`; `--fast` trades quality for speed. Mips are
box-filtered down to 1×1. Files are written bottom-up (`KTXorientation` "ru") so the engine uploads the blocks
without touching them. The encoders are bc7enc (vendored, MIT/public domain) and Arm's astcenc 5.7.1 (Apache-2.0),
linked into the CLI only.

### `mge capture`

Builds the game, runs it offscreen (`SDL_VIDEODRIVER=offscreen` unless set) with deterministic 1/60 s frames, and saves
the requested frames (#357):

```bash
mge capture --frames 60,120 --out shots
```
```json
{"exitCode": 0, "files": [{"frame": 60, "json": "/abs/shots/frame_60.json", "png": "/abs/shots/frame_60.png"}, ...]}
```

Options: `--frames <list>` (default 90), `--out <dir>` (default `<build dir>/capture`), `--realtime` (no
`MGE_DETERMINISTIC`), `--preset <p>`, `--binary <exe>`, `-- <game arguments>`. Exit code 1 when a frame is missing.
Without the CLI: `MGE_CAPTURE=<frame>[,<frame>…]:<dir>` (handled by `GpuModule`), `MGE_CAPTURE_EXIT=1` (stop after the
last frame) and `MGE_DETERMINISTIC=1` (`ManualClock(1/60)`). `frame_<n>.json`:

```json
{"frame": 60, "image": "frame_60.png", "width": 960, "height": 540, "time": 1.0, "fixedDelta": 0.0167,
 "deterministic": true, "seed": null, "engineVersion": "2.0.0", "driver": "vulkan", "sections": {"gpu": {...}}}
```

`seed` is `MGE_SEED` when set (for games that read it). See `docs/GUIDE.md`, "Seeing what your game renders", for what
is deterministic.

### `mge snapshot`

Visual tests (#358): runs the game with frame capture and compares every frame listed in `snapshots.json` (in the project
root, or `--spec <file>`) with the golden image `snapshots/<name>.png` next to it.

```json
[
  {"name": "title", "frame": 30, "tolerance": 3, "maxDifferentFraction": 0.002},
  {"name": "playing", "frame": 90, "env": {"ACTION2D_START": "play"}}
]
```

`tolerance` (default 2) is the per-channel difference (0–255) that still counts as equal; `maxDifferentFraction`
(default 0.001) the share of pixels allowed to differ. Entries with the same `env` share one run of the game. The
captured frame is written to `<out>/<name>.png` and a diff image to `<out>/<name>.diff.png` (changed pixels in red,
the rest a dim grey copy of the golden); `--out` defaults to `snapshots/out`. The report:

```json
{"passed": false, "updated": false, "exitCode": 0, "snapshots": [{"name": "title", "frame": 30, "status": "failed",
  "differentPixels": 24842, "differentFraction": 0.048, "maxChannelDelta": 153, "meanAbsoluteError": 1.9,
  "golden": "…/snapshots/title.png", "actual": "…/out/title.png", "diff": "…/out/title.diff.png", …}]}
```

`status` is `passed`, `failed`, `missing-golden`, `missing-capture`, `size-mismatch` or `updated`. Exit code 1 if any
snapshot is not `passed`/`updated`, 2 on a bad spec. `--update` (or `MGE_UPDATE_GOLDEN=1`) writes the captures as the
new goldens; look at them before committing. Other options: `--preset <p>`, `--binary <exe>`, `-- <game arguments>`.
Frames always use `MGE_DETERMINISTIC=1`. Goldens are compressed PNGs written by the engine's own encoder.

### `mge crash`
Prints a crash report (#539, [how games write them](../src/mge/core/README.md#crash-reports--mgecorecrashreporth-539)) with the
functions and lines of its stack:
```bash
mge crash crash-20261226-054220-10704-00.txt
mge crash ~/.local/share/Studio/MyGame/crashes            # of a folder, the newest one
mge crash report.txt --binary build-release/my_game       # the build before it was stripped
```
It needs `addr2line` (binutils, Linux) and the program that crashed with debug information (`-g`; the `dev` preset has it).
Without them the stack stays as addresses.

### `mge replay`
Plays a recorded run of the game again (#537, [what a game needs for it](../src/mge/core/README.md#replays--mgecorereplayh-537)):
```bash
mge replay bug.replay --record    # Play the game now, and record it. The same as MGE_RECORD=bug.replay
mge replay bug.replay             # Offscreen, as fast as it goes. Exit code 1: a frame had another state
mge replay bug.replay --show      # In a window and in real time
mge replay bug.replay --info      # What the file says: game, frames, seconds, seeds
```
`--preset <p>` and `--binary <exe>` choose the game, as in `mge capture`; arguments after `--` go to it.

### `mge inspect`
Runs the game and reports its state as an agent or a script can read it (#360): the ECS (entities and their
components), the profiler, and the sections the game and modules add. Nothing needs a window to be looked at.
mge inspect                      # build, run 120 frames, print a summary
mge inspect --frame 600 --json   # the whole file on stdout
mge inspect --binary build/headless_smoke --frame 10 --out /tmp/state.json
Options: `--frame <n>` (default 120; `0` = when the run ends), `--out <file>` (default `<build dir>/inspect.json`),
`--gpu` (how long the GPU takes for each pass, as `gpu.` lines of the profiler; the game runs slower, [details](../src/mge/gpu/README.md#gpu-times-530)),
`--json`, `--preset <p>`, `--binary <exe>` (skip the build), `-- <game arguments>`. It sets `MGE_INSPECT` and, unless
already set, `MGE_MAX_FRAMES` to the frame, so the game stops right after it (a game whose config sets `maxFrames` runs
to its own end). The exit code is the game's.
Any game can write the file without the CLI: `MGE_INSPECT=<frame>:<file.json> ./game`. If the run ends before that
frame, the last state is written (with a warning). Format, version 1:
{
  "format": "mge-inspect", "version": 1, "frame": 120,
  "time": {"elapsed": 2.0, "delta": 0.016, "fixedDelta": 0.016, "timeScale": 1},
  "world": {"entityCount": 2, "truncated": false, "componentCounts": {"Transform": 2},
            "entities": [{"id": 0, "generation": 0, "components": {"Transform": {"position": [0, 1, 0], "...": "..."}}}]},
  "profiler": [{"name": "frame", "depth": 0, "lastMs": 2.1, "meanMs": 2.3, "maxMs": 4.0, "calls": 1}],
  "modules": ["Platform", "Gpu", "Audio"],
  "sections": {
    "gpu": {"driver": "vulkan", "vsync": true, "timing": false, "width": 1280, "height": 720,
            "trackedResources": {"mesh": 3}, "trackedTotal": 3},
    "render": {"drawCalls": 40, "triangles": 81234, "instances": 0, "gpuObjects": 0, "localLights": 7, "localLightUploads": 1,
               "decals": 12, "passes": {"opaque": {"drawCalls": 30, "triangles": 80000}, "cutout": {}, "transparent": {}}}
  }
}
- `world` is `dumpWorld` (#343) with the game's reflection (`setReflection(&reflection)` in the game) or, without one,
  the core components.
- `profiler`: every scope and World system; `meanMs` is the moving average, `maxMs` the maximum over the last ~2 s.
- `sections`: `app.addInspectSection(name, [] { return json::Value(...); })`. `GpuModule` adds `gpu` (resources tracked
  through the C API and bindings); a game adds `render` with `renderStatsJson(renderer.stats())` (the sandbox does).
  SDL GPU exposes no memory counters, so there are none.
- Builds that count heap allocations (`MGE_COUNT_ALLOCATIONS`, on in the `dev` and `ci` presets) add `"allocations"` to
  every profiler scope (main thread, last frame, scopes inside included) and
  `"frameAllocations": {"count": 0, "bytes": 0}` for the whole frame and every thread (#494).
### `mge validate`

Checks engine data files before anything runs (#359) and prints one JSON object per problem, so an agent can fix
files without reading logs:

```bash
mge validate levels/*.scene.json dialogue/*.yarn text/strings.csv build/assets.pak
mge validate --human level.scene.json            # file:line:column: error: message [code] (at /json/pointer)
mge validate --component Health --component Inventory level.scene.json
mge validate --print-schema scene > docs/schemas/scene.schema.json
mge validate --print-schema shots > docs/schemas/shots.schema.json
mge validate --print-schema cutscene > docs/schemas/cutscene.schema.json
mge validate --print-schema abilities > docs/schemas/abilities.schema.json
mge validate --print-schema items > docs/schemas/items.schema.json
mge validate --print-schema quests > docs/schemas/quests.schema.json
```

```json
{"code":"scene.unknown-component","column":30,"file":"level.scene.json","line":5,"message":"unknown component \"Transfrom\" (did you mean \"Transform\"?)","path":"/entities/0/components/Transfrom","severity":"error"}
```

Exit code 1 if there is any error, 0 with warnings only, 2 for bad arguments. The type comes from the name
(`.scene.json`, `.prefab.json`, `.shots.json`, `.cutscene.json`, `.visemes.json`, `.face.json`, `.gestures.json`, `.chapter.json`, `.vo.json`, `.abilities.json`, `.items.json`, `.quests.json`, `.yarn`, `.csv`, `.pak`)
or, for other `.json` files, from their `"format"`: `"mge-scene"`, `"mge-shots"`, `"mge-cutscene"`, `"mge-visemes"`, `"mge-face"`, `"mge-gestures"`, `"mge-chapter"`, `"mge-choice-stats"`, `"mge-vo"`, `"mge-abilities"`, `"mge-items"`, `"mge-quests"`.

| Kind | Checks (codes) |
|------|----------------|
| Scene / prefab | JSON syntax (`json.syntax`); the JSON Schema `docs/schemas/scene.schema.json` (`schema.*`: shapes of core and physics components, unknown fields); component names against the engine's reflection (`scene.unknown-component`: an error when it looks like a typo of a known or `--component` name, otherwise a warning, or an error with `--strict`); field types (`scene.field-type`); duplicate ids (`scene.duplicate-id`); entity references to ids not in the file (`scene.dangling-reference`) |
| Yarn dialogue | `DialogueProgram::parse` errors with their line (`dialogue.syntax`), no nodes (`dialogue.empty`) |
| Localization CSV | header `key,<lang>,…` (`localization.header`), duplicate keys, empty keys, missing translations (warning), more cells than languages, unbalanced `{ }`, placeholders that differ between languages (`localization.placeholder-mismatch`) |
| Shot manifest | JSON syntax; the JSON Schema `docs/schemas/shots.schema.json` (`schema.*`); references between sections – grades of shots, shots and grades of timeline steps, nested timelines (`shots.reference`) (#413) |
| Cutscene | JSON syntax; the JSON Schema `docs/schemas/cutscene.schema.json` (`schema.*`); what each track needs, and the names of shots, grades and sections, also in the `.shots.json` that it uses (`cutscene.invalid`) (#541) |
| Visemes | JSON syntax, the names of the visemes and their times (`visemes.invalid`) (#542) |
| Face | JSON syntax, unknown members, what is missing in emotions, visemes, jaw, blink and eyes (`face.invalid`) (#543) |
| Gestures | JSON syntax, unknown members, gestures without a clip or turns, keys out of order (`gestures.invalid`) (#544) |
| Chapter manifest | `narrative::parseChapterManifest` errors (`chapter.invalid`); across the chapters given: every `entryRequires` flag provided by an earlier chapter's `exitProvides`, unique ids and orders (`chapter.continuity`) (#415); every `<<choice id option>>` of the scripts given is one of their `choices` (`choices.unknown`, with the line) (#549) |
| Choices of the players | `"format": "mge-choice-stats"`: the shape, and counts that are numbers (`choices.invalid`) (#549) |
| Abilities and effects | JSON syntax; the JSON Schema `docs/schemas/abilities.schema.json` (`schema.*`); what a schema can't say: effects that don't exist, modifiers or tags on an instant effect… (`abilities.invalid`) (#514) |
| Items | JSON syntax; the JSON Schema `docs/schemas/items.schema.json` (`schema.*`); what a schema can't say: equipment that stacks (`items.invalid`) (#515) |
| Quests | JSON syntax; the JSON Schema `docs/schemas/quests.schema.json` (`schema.*`); what a schema can't say: names that don't exist or are there twice, objectives and quests that can never start, a quest where everything is optional (`quests.invalid`) (#516) |
| Voice-over manifest | `{"lines": {"line:id": "path"}}` shape (`vo.invalid`) |
| Across files | every Yarn `#line:id` is a key of each localization CSV and voice-over manifest given (`lines.missing-key`, with the Yarn line) (#415) |
| Asset pack | opens with `AssetPack` (`pack.invalid`) and reads every entry (`pack.entry`) |

The scene schema is generated from the reflection (`--print-schema scene`); a test fails when the checked-in file is
out of date (regenerate with `MGE_UPDATE_GOLDEN=1`). The validator implements the subset of draft 2020-12 it uses
(type, const, enum, properties, required, additionalProperties, items, prefixItems, min/maxItems, minimum, maximum,
minLength, anyOf, `$ref` to `$defs`), with no extra dependency.

### `mge mesh`

glTF mesh processing with [meshoptimizer](https://github.com/zeux/meshoptimizer) (MIT, linked into the CLI only, never
into the runtime libraries; #384). It edits the glTF JSON and binary data directly, so materials, images, skins,
animations and extensions it doesn't touch are kept as authored.

```bash
mge mesh optimize models/rock.glb -o build/rock.glb            # vertex cache, overdraw, vertex fetch
mge mesh optimize models/rock.glb -o build/rock.glb --quantize # + KHR_mesh_quantization
mge mesh lod build/rock.glb -o build/rock_lod.glb --ratios 0.5,0.25,0.1 --json
```

- **`optimize`**: reorders every triangle primitive for the GPU vertex cache (`meshopt_optimizeVertexCache`), overdraw
  (`meshopt_optimizeOverdraw`) and vertex fetch (`meshopt_optimizeVertexFetchRemap`, applied to every attribute and morph
  target). Primitives whose vertex accessors other primitives share only get their indices reordered. `--quantize` stores
  normals and tangents as normalized bytes and UVs in [0, 1] as normalized 16-bit (`KHR_mesh_quantization`, marked
  required), and colours as bytes; positions stay float.
- **`lod`**: simplifies every mesh with a node (`meshopt_simplify`, `--ratios` = index-count ratios, `--error` = the largest
  relative error, default 0.02, which may stop a level above its ratio on curved surfaces) and attaches the levels to the node
  as `MSFT_lod` with `MSFT_screencoverage` in its extras (`--coverage`, one value per level including LOD 0; default 0.4,
  halving; the last one culls). The engine's loader turns them into a `LodGroup` (#367). Levels share the original
  vertices: only index buffers are added.
- The output is a `.glb`, or a `.gltf` with the buffer embedded as a data URI for any other extension. Unused accessors and
  buffer views are dropped (kept when the file uses extensions the tool doesn't know). External image URIs are rewritten
  relative to the output.
- The summary goes to stdout; `--json` prints the report instead: vertices, triangles, ACMR, ATVR and overdraw before and
  after per primitive (`optimize`), or triangles and error per level (`lod`). Exit code 0 on success, 1 on a read/write
  error, 2 for bad arguments.

### `mge doctor`

Audits your system environment and dependencies required to build and run games with `miniGameEngine`:

```bash
mge doctor [--lang <cpp|c|python>] [--json]
```

- **C / C++ Environment** (default):
  1. **C++ Compiler**: Verifies GCC >= 11 or Clang >= 14 with full C++17 support.
  2. **CMake**: Checks for CMake >= 3.24.
  3. **Ninja**: Optional build tool check.
  4. **SDL3**: Checks system installation via `pkg-config` or standard headers.
  5. **glslang**: Verifies `glslang` or `glslangValidator` GLSL-to-SPIRV compiler.
  6. **Vulkan Loader & ICD**: Tests `vulkaninfo --summary`, loader libraries, and driver ICD manifests (`/usr/share/vulkan/icd.d`).
  7. **GLM Headers**: Checks for `<glm/glm.hpp>` header files.
- **Python Environment** (triggered by `--lang python` or automatically inside a Python game project):
  1. **Python 3**: Verifies Python >= 3.10.
  2. **pip**: Verifies pip package installer.
  3. **venv**: Verifies standard library `venv` module.
  4. **mge (Python bindings)**: Verifies `import mge` and reports the installed engine version.

Outputs clear `[✓]`, `[✗]`, or `[!]` indicators with installation suggestions on failure. Exits with return code `0` on success or `1` if any required dependency is missing.

With `--json`, it prints one JSON object on a single line and nothing else on stdout, for scripts, CI and agents. The exit code is the same as in text mode, and `ok` is `true` exactly when it is `0`:

```json
{"ok": false, "checks": [{"name": "CMake", "ok": true, "required": true, "detail": "cmake version 3.30.2", "hint": ""},
                         {"name": "SDL3", "ok": false, "required": true, "detail": "Not found", "hint": "Install libsdl3-dev ..."}]}
```

## Project Detection

Commands such as `build`, `run`, `test`, `check`, and `clean` automatically detect the project root by searching upwards from the current working directory for:
1. An `mge.project` file (identifies a game project).
2. A `CMakeLists.txt` file containing `project(miniGameEngine` (identifies the engine repository root).

## Template Lookup Resolution

`mge` locates project templates using the following priority order:
1. Environment variable `$MGE_TEMPLATES_DIR` (if set).
2. Relative share directory `<exe_dir>/../share/mge/templates` (standard installation layout).
3. Compile-time development tree `MGE_SOURCE_TEMPLATES_DIR`.
4. Working directory fallback `./templates` or `../templates`.
