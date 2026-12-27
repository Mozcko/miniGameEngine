# Asset Architecture & Systems

miniGameEngine follows [ADR 0004: Procedural-first, assets optional](adr/0004-procedural-first-assets-optional.md). The engine is **procedural-first**: every subsystem offers a code- or math-driven path so that an entire game can run as a self-contained binary with zero external asset files. At the same time, asset loading is a supported, optional path behind clean APIs. Games can freely choose either path or mix them.

---

## System Overview: Code Path vs File Path

| System | Code Path (Procedural / In-Memory) | File Path (Optional Asset Loading) | Module | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **Textures** | `Texture2D::fromPixels(...)`, procedural texture generators (`mge::texgen`, `sandbox::buildProceduralAtlas`) | `Texture2D::fromFile(device, "textures/...")` | `mge_graphics` | Loads RGBA8 PNGs via `stb_image`. Relative paths resolve via `mge::assetPath`. Returns `{}` on failure. |
| **Fonts** | `Font::builtin()` (embedded 8×8 bitmap font atlas), `loadTtfFont(bytes, height)` | `loadFontAtlas("fonts/x.json")` (made by `mge font`, sharp at any size, #533), `loadTtfFontFile("fonts/...", height)` | `mge_procgen`, `mge_graphics` | TTF rasterization via `stb_truetype`. Relative paths resolve via `mge::assetPath`. Returns invalid `Font` on failure. |
| **Environment lighting** | `EnvironmentMap::bake/update(cmd, sky)` (the procedural sky baked into cubemaps, #364) | `EnvironmentMap::loadHdr(cmd, "sky/studio.hdr")` (equirectangular Radiance `.hdr`), `bakeEquirect(cmd, rgb, w, h)` | `mge_graphics` | `.hdr` decoded with `stb_image` (HDR only) through `readAssetFile`, then converted to cubemaps on the GPU. Returns false (logged) on failure. |
| **Meshes** | `Primitives::*` (cubes, spheres, cylinders, quads), `MeshOps::*`, `Sdf::*`, `buildChunkMesh(...)` | *N/A* (procedural-only; export to `.obj` via `writeObj` for Blender/tools) | `mge_procgen`, `mge_voxel` | Meshes are constructed directly in memory as `MeshData`. |
| **Audio (Samples)** | `mge::sfx::*` (synthesizer presets + variations), `AudioModule::addSfx(...)` | `AudioModule::loadWav("sounds/...")`, `loadOgg("sounds/...ogg")`, `loadSound(path)` (by extension) | `mge_synth`, `mge_audio` | WAV via `SDL_LoadWAV`; Ogg Vorbis via the vendored stb_vorbis (`third_party/`, decoded whole: sound effects, #235). Both are converted to float32 at the mixer rate. Relative paths resolve via `mge::assetPath`. Returns `kInvalidSample` on failure. |
| **Audio (Music)** | `mge::songs::*`, procedural synthesizer sequencer (`mge::Song`), `AudioModule::addSong(...)` | *N/A* (music is synthesized in code via instruments and note sequences) | `mge_synth`, `mge_audio` | Synthesized in real time on the audio callback; zero runtime audio files needed. |
| **Video** | *N/A* (scenes of the engine itself) | `VideoPlayer::open("videos/x.mpg")` | `mge_video` | MPEG-1 with MP2 sound, [see below](#video-532) (#532). |
| **2D characters** | `Rig2D` built in code | `loadRig2D("rigs/x_ske.json")` | `mge_core` | DragonBones JSON (`x_ske.json`, `x_tex.json`, `x_tex.png`) (#534). |
| **Levels** | In-code procedural generation (`SandboxTerrain`), `platformer::parseLevel(text)` | `platformer::loadLevel("levels/...")` | Game layer (e.g. `examples/platformer2d`) | ASCII level maps parsed into tile grids and entity spawn lists. Relative paths resolve via `mge::assetPath`. Returns `nullopt` on failure. |
| **Shaders** | `mge_add_shaders(...)` compiles GLSL to embedded SPIR-V headers at build time | *N/A* (always embedded as bytecode, never read from disk at runtime) | CMake / `mge_gpu` | Zero runtime shader files or compilation overhead. |

---

## Path Resolution: `mge::assetPath()`

Asset paths should always be resolved using `mge::assetPath(...)` declared in `<mge/core/Assets.h>`. Do not use hardcoded relative path literals such as `"../assets"` in code.

When `mge::assetPath(relative)` is called, the asset root is resolved **lazily** on the first invocation. Resolution checks the following locations in order:

1. **`MGE_ASSET_DIR` environment variable**: If set and points to an existing directory, it takes precedence.
2. **Adjacent assets**: `<executable_dir>/assets` (used in packaged distribution builds).
3. **Parent assets**: `<executable_dir>/../assets` (standard development layout: `build/sandbox` &rarr; `assets/`).
4. **Source tree fallback**: The compile-time `${PROJECT_SOURCE_DIR}/assets` directory when `MGE_SOURCE_ASSET_FALLBACK=ON` (the default for development).
5. **Relative fallback**: `"assets"` relative to the current working directory. If no assets directory exists, no warnings are emitted; missing files are reported by individual loaders when a file is actually requested.

### Lazy Resolution & Zero-Asset Guarantee

- **Code-only binaries**: A program or game that does not load external assets never calls `mge::assetPath()`. As a result, the asset root is never resolved, and no asset discovery logs or warnings are produced.
- **`MGE_SOURCE_ASSET_FALLBACK` option**: Configured via CMake (`-DMGE_SOURCE_ASSET_FALLBACK=ON|OFF`, default `ON`). When disabled, the source repository path is not compiled into the binary, ensuring that tests and CI checks run against an honest isolated environment without hidden access to the repo's assets.

---

## Loader Rules & Error Handling

All loaders adhere to the following principles:

1. **Module placement**: Loaders live in their respective modules (`mge_graphics`, `mge_audio`, or game logic), never in `mge_core` (ADR 0003). `mge_core` provides only path resolution in `Assets.h`.
2. **Clean error reporting**: Loaders report failures via `MGE_LOG_ERROR` (or structured error output) and return an invalid or empty object (`{}` for `Texture2D`/`Font`, `kInvalidSample` for audio, `std::nullopt` for `Level`). Loaders never throw exceptions, call `std::exit`, or crash.
3. **Path convention (relative to asset root)**: High-level loaders (`Texture2D::fromFile`, `AudioModule::loadWav`, `loadTtfFontFile`, `platformer::loadLevel`) accept a path **relative to the asset root** (e.g. `"textures/Minecraft-like_3d_tileset.png"`, `"sounds/jump.wav"`) or an **absolute path**. Loaders automatically resolve relative paths through `mge::assetPath(path)` internally. Callers must pass the relative path directly rather than wrapping it in `assetPath(...)`, avoiding double-prefixing when the asset root itself is relative (e.g. via `setAssetRoot("relative_root")`).
4. **One read path**: loaders read bytes with `mge::readAssetFile(path)` (never `std::ifstream`/`fopen` on asset paths), so mounted [asset packs](#asset-packs) work everywhere.

---

## 3D Models (glTF 2.0)

`mge_gltf` (headless) parses glTF 2.0 with cgltf; `mge_graphics` uploads the result (#200, #201).

```cpp
#include <mge/gltf/GltfLoader.h>
#include <mge/graphics/GpuModel.h>

std::optional<mge::GltfModel> source = mge::loadGltfFile("models/knight.glb"); // Relative to the asset root
if (!source) return false;                                                    // Already logged
m_model = mge::uploadModel(device, *source);           // Meshes, textures, skins and clips on the GPU
mge::instantiateModel(world, m_model);                 // One entity per node (Transform/Parent)
// Per frame: mge::enqueueModelEntities(world, queue); skinned nodes: see "Skeletal animation" in CLAUDE.md
// onShutdown: m_model.clear(); before GpuModule destroys the device
```

Models that share texture files (outfit pieces, a prop pack) should go through one `mge::TextureCache`:
`mge::uploadModel(device, *source, {}, &m_textures)` decodes and uploads each image once. Clear the cache with the
models in `onShutdown`.

- **Formats**: `.glb` and `.gltf` with external `.bin` buffers, data URIs and PNG/JPG images (stb_image). External files are
  looked up next to the `.gltf`. `loadGltfFromMemory` takes bytes plus an optional base directory.
- **Data kept**: one `MeshData` per primitive (UV V flipped to the engine convention), node hierarchy (TRS or matrix), materials
  (base colour factor and texture, alpha mode → opaque/cutout/transparent pass, alpha cutoff, double-sided, and the PBR data
  drawn since #363: metallic/roughness factors and map, normal map + scale, occlusion map + strength, emissive factor and map),
  skins and animations.
- **Errors**: missing files, truncated or malformed files, and bad accessors are logged and
  return `std::nullopt` (fuzz-style tests under ASan in `tests/gltf/`).
- **Mesh optimization and LODs**: `mge mesh optimize` (vertex cache, overdraw, vertex fetch, optional
  `KHR_mesh_quantization`) and `mge mesh lod` (an `MSFT_lod` chain) prepare models offline; the loader reads both
  (normalized integer attributes through cgltf, `MSFT_lod` + `MSFT_screencoverage` into `GltfNode::lodNodes`). See
  `docs/CLI.md`.
- **Free asset packs**: [KayKit](https://kaylousberg.itch.io/), [Kenney](https://kenney.nl/assets) and
  [Quaternius](https://quaternius.com/) publish CC0 models as glTF/GLB that load directly. Keep their licence file next to the
  models in your game's asset folder; the engine repository itself ships none.

---

## Asset Manager (`AssetManager`, #219)

Direct loaders (`Texture2D::fromFile`, `loadGltfFile`, …) load synchronously every time. Games with many assets use
`app.assets()` instead: typed handles, one copy per path and type, loading on the job pool, and hot reload.

```cpp
bool onInit() override {
    mge::registerGraphicsAssetLoaders(assets(), m_gpu->device()); // Texture2D, GpuModel
    mge::registerTextAssetLoader(assets());                        // TextAsset (JSON, CSV, level data…)
    m_crate = assets().load<mge::Texture2D>("textures/crate.png"); // Returns at once
    m_knight = assets().load<mge::GpuModel>("models/knight.glb");
#ifndef NDEBUG
    assets().setHotReload(true); // Edit a file on disk: the running game picks it up
#endif
    return true;
}
void onRender() override {
    if (!assets().progress().done()) { drawLoadingBar(assets().progress().fraction()); return; }
    if (m_crate) renderer.draw(mesh, model, &*m_crate);
}
void onShutdown() override { m_crate = {}; m_knight = {}; } // GPU assets go before the device
```

- **Handles** (`Handle<T>`) are cheap to copy; the asset is freed when the last one goes away. `ready()` / `failed()` /
  `state()`, `*handle`, `version()` (bumped by every reload).
- **Loading**: a loader's `read` (file IO + decode) runs on a worker; its `create` (e.g. the GPU upload) runs in
  `assets().update()`, which `Application::run` calls every frame before the update phase. Results are applied **in
  request order** within a per-frame budget (`setFrameBudget(ms)`, default 2 ms, at least one per frame), so a level
  with hundreds of assets streams in without hitches. `loadNow` and `finishAll` block.
- **Hot reload**: with `setHotReload(true, interval)` the manager polls file modification times; a changed file is read
  again and swapped in behind the same handle (pointers to the asset stay valid). A reload that fails keeps the
  previous version and logs a warning.
- **Scenes and dialogue** (#362): `registerSceneAssetLoader` (`SceneAsset`, parsed JSON) + `LiveScene level(assets().load<
  SceneAsset>(path))`; call `level.update(registry, reflection)` every frame. Each (re)load goes through `SceneInstance`,
  which keeps the entity of every file id: edited entries update in place, new ids are created, removed ids destroyed,
  and entities the game created are untouched. `registerDialogueAssetLoader` (`DialogueAsset`, a parsed Yarn program):
  when the handle's `version()` changes, call `runner.reload(handle->program)` (variables and visits kept, the current
  node restarts at its first line). A script with a syntax error keeps the previous program.
- **Your own types**: `assets().registerLoader(mge::AssetLoader<MyLevel, std::string>{read, create})`. `read` must be
  thread-safe; leave `create` empty when `read` already returns the final type.

## Checking data files

`mge validate <files…>` (#359, `docs/CLI.md`) checks scenes and prefabs (against `docs/schemas/scene.schema.json` and the
engine's reflection), Yarn scripts, localization CSVs and packs, and reports errors as JSON lines with the file, line,
column and JSON pointer, before the game runs.

## Asset Packs

A shipped game can carry one archive instead of a loose `assets/` folder (#219):

```bash
mge pack                      # <project>/assets → ./assets.pak; copy it next to the executable
```

- On the first asset read, the engine mounts `MGE_ASSET_PACK` (a file) or `<executable directory>/assets.pak` if it
  exists. `mountAssetPack(file)` mounts more (the last mounted wins); `unmountAssetPacks()` removes them.
- On Android, `assets/` goes inside of the app, and the loaders read it from there by the same paths ([MOBILE.md](MOBILE.md)). A game
  with its files elsewhere (inside of the program, on a server) can do the same with `setAssetSource({read, exists})`: it is asked
  for what is neither in a pack nor on disk.
- `mge::readAssetFile(path)` is the one read path: relative paths (and absolute ones under the asset root) are looked
  up in the mounted packs first, then on disk through `assetPath`. Every engine loader uses it – textures, glTF
  (including external `.bin` buffers and images), WAV/OGG sounds and music streams, TTF fonts, localization CSVs,
  `TextAsset` – so game code keeps the same paths. Use it in your own loaders too (`assetExists(path)` checks).
- Format: uncompressed, a sorted table of `{path, offset, size}` and the data (`AssetPack`, `writeAssetPack` in
  `<mge/core/AssetPack.h>`). Hot reload only watches loose files.

## Compressed Textures (KTX2, #385)

Big asset-based games can ship GPU-compressed textures instead of PNGs: 4× less memory than RGBA8 and a
ready mip chain.

```bash
mge texture compress albedo.png --srgb          # → albedo.ktx2, BC7 + mipmaps (desktop GPUs)
mge texture compress albedo.png --format astc   # ASTC 4x4 (mobile GPUs)
mge pack --compress-textures --texture-dir textures/   # PNGs under textures/ become KTX2 inside the pack
```

- `Texture2D::fromFile` / `fromMemory` (and so `TextureCache`, glTF models and the `AssetManager` loaders) detect
  KTX2 by its bytes, whatever the file is called, so `mge pack --compress-textures` keeps the `.png` names and no
  game code changes. `Texture2D::fromKtx2(device, image)` takes a parsed file (`parseKtx2` in
  `<mge/procgen/Ktx2.h>`, headless).
- Formats: BC7, ASTC 4×4 and RGBA8 (each also sRGB), with mip levels, no supercompression (BasisLZ / zstd files are
  refused with a clear error). Blocks upload as is when the GPU samples the format
  (`GpuDevice::supportsSampledFormat`, i.e. `SDL_GPUTextureSupportsFormat`) and the file is stored bottom-up
  (`KTXorientation` "ru", as `mge texture` writes it). Otherwise BC7 is decoded to RGBA8 on the CPU (bundled
  bc7decomp) and flipped; ASTC has no CPU fallback, so the load fails on GPUs without it (use BC7 on desktop).
- `--srgb` is for colour (albedo) maps; leave it off for normal / roughness / data maps. Without it the texture
  samples exactly like the PNG did (UNORM).
- The encoders (bc7enc, astcenc) live only in the `mge` CLI. The runtime loader adds about 20 KiB to a game that
  uses `Texture2D` (KTX2 parser ~8 KiB, BC7 decoder ~7.5 KiB at `-Os`).

## Video (#532)

`mge::VideoPlayer` (`mge_video`, optional) plays MPEG-1 video with MP2 sound in an MPEG program stream, and nothing else. Convert
other files with ffmpeg:

```bash
ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 -b:a 128k -f mpeg assets/videos/intro.mpg
```

- `-q:v`: 2 is the best and largest, 8 the worst. 720p at `-q:v 4` takes about 1 MB per second.
- `-r 30`: the frame rate must be 23.976, 24, 25, 29.97, 30, 50, 59.94 or 60.
- `-vf scale=1280:-2`: a smaller size. Multiples of 16 waste nothing.
- Subtitles aren't in the file: load a `.vtt` or `.srt` with `ui::SubtitleTrack` and follow `video.time()`.

Packs hold videos as they are (`mge pack`). More in [`src/mge/video/README.md`](../src/mge/video/README.md).

---

## Zero-Asset Verification in CI

The CI pipeline includes a dedicated **`zero-asset`** job (`.github/workflows/ci.yml`) to enforce that the engine's procedural promise is never broken by regressions:

1. Compiles executables in `Release` mode with `MGE_SOURCE_ASSET_FALLBACK=OFF`.
2. Copies only the procedural binaries (`headless_smoke`, `sandbox`, `procgen_gallery`) into an empty temporary directory completely outside the repository.
3. Unsets `MGE_ASSET_DIR` and runs each binary with `SANDBOX_ATLAS=procedural`, `SDL_VIDEODRIVER=offscreen`, and `SDL_AUDIODRIVER=dummy`.
4. Executes under `strace -f -e trace=openat` to verify that:
   - The process exits cleanly (exit code `0`).
   - No log messages contain `Assets` warnings or errors.
   - No `openat` system call attempts to access files under the repository's `assets/` directory.
